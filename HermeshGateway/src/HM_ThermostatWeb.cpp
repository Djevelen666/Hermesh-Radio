#include "HM_Web.h"
#include <stdlib.h>
#include <errno.h>
#include <string.h>

namespace {
bool value(const String& s,int64_t low,int64_t high,int64_t& n) {
  if(!s.length() || s.length()>12) return false;
  size_t start=s[0]=='-'?1:0; if(start==s.length()) return false;
  for(size_t i=start;i<s.length();i++) if(s[i]<'0'||s[i]>'9') return false;
  errno=0; char* end=nullptr; long long v=strtoll(s.c_str(),&end,10);
  if(errno || *end || v<low || v>high) return false;
  n=v; return true;
}
String quote(const char* s) {
  String out="\"";
  for(;*s;s++) { if(*s=='\"'||*s=='\\') out+='\\'; if((uint8_t)*s>=32) out+=*s; }
  return out+'\"';
}
}
void HMWeb::sendThermostats() {
  if(!_gateway) { _server.send(503,"application/json","{}"); return; }
  auto& t=_gateway->thermostats();
  String json="{\"storageOk\":"; json+=t.storageOk()?"true":"false";
  json+=",\"installationId\":\""+_installationId+"\",\"now\":"+String(HMClimateHistory::currentTime())+",\"items\":[";
  bool first=true;
  for(uint8_t i=0;i<HMThermostats::MAX_COUNT;i++) {
    const auto& c=t.get(i); if(!c.sensor) continue;
    if(!first) json+=','; first=false;
    json+="{\"id\":"+String(i+1)+",\"name\":"+quote(c.name)+",\"sensor\":"+String(c.sensor);
    json+=",\"outputNode\":"+String(c.outputNode)+",\"output\":"+String(c.output)+",\"mode\":"+String(c.mode);
    json+=",\"target10\":"+String(c.target10)+",\"band10\":"+String(c.band10)+",\"minOff\":"+String(c.minOffSeconds);
    json+=",\"minOn\":"+String(c.minOnSeconds);
    json+=",\"woodSensor\":"+String(c.woodSensor)+",\"woodTarget10\":"+String(c.woodTarget10);
    json+=",\"woodOn10\":"+String(c.woodOn10)+",\"woodOff10\":"+String(c.woodOff10);
    json+=",\"woodSelection\":"+String(c.woodSelection)+",\"woodActive\":";
    json+=t.woodActive(i)?"true":"false";
    json+=",\"enabled\":"; json+=c.enabled?"true":"false";
    json+=",\"status\":"+String((unsigned)t.status(i))+"}";
  }
  json+="]}"; _server.sendHeader("Cache-Control","no-store"); _server.send(200,"application/json",json);
}
void HMWeb::sendThermostatHistory() {
  int64_t id;
  if(!_gateway || !_server.hasArg("id") || !value(_server.arg("id"),1,HMThermostats::MAX_COUNT,id)) {
    _server.send(400,"application/json","{\"error\":\"Ongeldige thermostaat\"}"); return;
  }
  HMThermostats::SwitchEvent events[HMThermostats::HISTORY_CAPACITY]{};
  size_t count=_gateway->thermostats().history((uint8_t)id,events,HMThermostats::HISTORY_CAPACITY);
  const uint32_t now=HMClimateHistory::currentTime();
  String json="{\"timeReady\":";
  json+=now?"true":"false"; json+=",\"now\":"+String(now)+",\"events\":[";
  for(size_t i=0;i<count;i++) {
    if(i) json+=',';
    json+="{\"timestamp\":"+String((unsigned long)events[i].timestamp)+",\"on\":";
    json+=events[i].on?"true":"false"; json+='}';
  }
  json+="]}"; _server.sendHeader("Cache-Control","no-store"); _server.send(200,"application/json",json);
}
void HMWeb::sendThermostatModeHistory() {
  int64_t id;
  if(!_gateway || !_server.hasArg("id") || !value(_server.arg("id"),1,HMThermostats::MAX_COUNT,id)) {
    _server.send(400,"application/json","{\"error\":\"Ongeldige thermostaat\"}"); return;
  }
  HMThermostats::ModeEvent events[HMThermostats::HISTORY_CAPACITY]{};
  size_t count=_gateway->thermostats().modeHistory((uint8_t)id,events,HMThermostats::HISTORY_CAPACITY);
  String json="{\"events\":[";
  for(size_t i=0;i<count;i++) {
    if(i) json+=',';
    json+="{\"timestamp\":"+String((unsigned long)events[i].timestamp)+",\"active\":";
    json+=events[i].active?"true":"false";
    json+=",\"automatic\":";json+=events[i].automatic?"true":"false";json+='}';
  }
  json+="]}"; _server.sendHeader("Cache-Control","no-store"); _server.send(200,"application/json",json);
}
void HMWeb::saveThermostat() {
  int64_t id,sensor,outNode,out,mode,target,band,delay,minOn=0;
  int64_t woodSensor=0,woodTarget=170,woodOn=250,woodOff=230,woodSelection=0;
  HMThermostats::Config c{}; String name=_server.arg("name"); name.trim();
  bool ok=_gateway && name.length()>0 && name.length()<=24 &&
    value(_server.arg("id"),0,HMThermostats::MAX_COUNT,id) &&
    value(_server.arg("sensor"),1,UINT32_MAX,sensor) && value(_server.arg("outputNode"),1,UINT32_MAX,outNode) &&
    value(_server.arg("output"),0,3,out) && value(_server.arg("mode"),0,1,mode) &&
    value(_server.arg("target10"),50,350,target) && value(_server.arg("band10"),1,50,band) &&
    value(_server.arg("minOff"),0,900,delay) &&
    (!_server.hasArg("minOn") || value(_server.arg("minOn"),0,900,minOn));
  if(ok && _server.hasArg("woodSensor")) ok=value(_server.arg("woodSensor"),0,UINT32_MAX,woodSensor);
  if(ok && woodSensor) ok=value(_server.arg("woodTarget10"),50,350,woodTarget) &&
    value(_server.arg("woodOn10"),50,350,woodOn) &&
    value(_server.arg("woodOff10"),50,350,woodOff) &&
    value(_server.arg("woodSelection"),0,2,woodSelection);
  for(size_t i=0;i<name.length();i++) if((uint8_t)name[i]<32) ok=false;
  if(ok) {
    name.toCharArray(c.name,sizeof(c.name)); c.sensor=(uint32_t)sensor; c.outputNode=(uint32_t)outNode;
    c.output=out; c.mode=mode; c.target10=target; c.band10=band;
    c.minOffSeconds=delay; c.minOnSeconds=minOn;
    c.woodSensor=woodSensor; c.woodTarget10=woodTarget; c.woodOn10=woodOn;
    c.woodOff10=woodOff; c.woodSelection=woodSelection;
    ok=_gateway->thermostats().save(id,c);
  }
  _server.send(ok?200:409,"application/json",ok?"{\"ok\":true}":
    "{\"error\":\"Controleer sensor, vrije vergrendelende uitgang en of de thermostaat uit staat. Bij verplaatsen moeten beide uitgangen online en bevestigd uit zijn.\"}");
}
void HMWeb::setThermostatWoodSelection() {
  int64_t id,selection;
  bool ok=_gateway && value(_server.arg("id"),1,HMThermostats::MAX_COUNT,id) &&
    value(_server.arg("selection"),0,2,selection) &&
    _gateway->thermostats().setWoodSelection((uint8_t)id,(uint8_t)selection);
  _server.send(ok?200:409,"application/json",ok?"{\"ok\":true}":
    "{\"error\":\"Houtkachelstand wijzigen mislukt.\"}");
}
void HMWeb::setThermostatTarget() {
  int64_t id,target; bool ok=_gateway && value(_server.arg("id"),1,HMThermostats::MAX_COUNT,id) &&
    value(_server.arg("target10"),50,350,target) && _gateway->thermostats().setTarget(id,target);
  _server.send(ok?200:409,"application/json",ok?"{\"ok\":true}":"{\"error\":\"Temperatuur opslaan mislukt.\"}");
}
void HMWeb::enableThermostat() {
  int64_t id,on; bool ok=_gateway && value(_server.arg("id"),1,HMThermostats::MAX_COUNT,id) &&
    value(_server.arg("enabled"),0,1,on) && _gateway->thermostats().setEnabled(id,on!=0);
  _server.send(ok?200:409,"application/json",ok?"{\"ok\":true}":
    "{\"error\":\"Inschakelen mislukt. Controleer sensor, uitgang en andere automatiseringen.\"}");
}
void HMWeb::deleteThermostat() {
  int64_t id; bool ok=_gateway && value(_server.arg("id"),1,HMThermostats::MAX_COUNT,id) && _gateway->thermostats().remove(id);
  _server.send(ok?200:409,"application/json",ok?"{\"ok\":true}":
    "{\"error\":\"Schakel de thermostaat uit en wacht op bevestiging dat de uitgang uit staat.\"}");
}
