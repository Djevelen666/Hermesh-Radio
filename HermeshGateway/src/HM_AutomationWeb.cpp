#include "HM_Web.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

namespace {
bool number(const String& s,uint32_t maxValue,uint32_t& out) {
  if(!s.length()) return false;
  for(size_t i=0;i<s.length();++i) if(s[i]<'0' || s[i]>'9') return false;
  char* end=nullptr; errno=0; unsigned long n=strtoul(s.c_str(),&end,10);
  if(errno==ERANGE || *end || n>maxValue) return false;
  out=(uint32_t)n; return true;
}
bool decimal(const String& s,float& out) {
  if(!s.length() || s.length()>16) return false;
  char* end=nullptr; double n=strtod(s.c_str(),&end);
  if(*end || !isfinite(n)) return false;
  out=(float)n; return isfinite(out);
}
String escapeName(const char* s) {
  String out;
  for(;*s;++s) { if(*s=='"' || *s=='\\') out+='\\'; if((uint8_t)*s>=32) out+=*s; }
  return out;
}
bool copyName(String s,char (&out)[25]) {
  s.trim(); if(!s.length() || s.length()>24) return false;
  for(size_t i=0;i<s.length();++i) if((uint8_t)s[i]<32) return false;
  s.toCharArray(out,25); return true;
}
const char* jsonBool(bool b) { return b?"true":"false"; }
}

void HMWeb::sendAutomation() {
  if(!_gateway) { _server.send(503,"application/json","{}"); return; }
  HMAutomation& a=_gateway->automation();
  String json; json.reserve(10000);
  json="{\"storageOk\":"; json+=jsonBool(a.storageOk()); json+=",\"groups\":[";
  bool comma=false;
  for(uint8_t i=0;i<HMAutomation::MAX_GROUPS;++i) {
    const auto& g=a.group(i); if(!g.id) continue;
    if(comma) json+=','; comma=true;
    json+="{\"id\":"+String(g.id)+",\"name\":\""+escapeName(g.name)+"\",\"members\":[";
    for(uint8_t j=0;j<g.count;++j) {
      if(j) json+=',';
      json+="{\"node\":"+String(g.members[j].node)+",\"slot\":"+String(g.members[j].slot)+"}";
    }
    json+="]}";
  }
  json+="],\"rules\":["; comma=false;
  for(uint8_t i=0;i<HMAutomation::MAX_RULES;++i) {
    const auto& r=a.rule(i); if(!r.id) continue;
    const auto& s=a.runtime(i);
    if(comma) json+=','; comma=true;
    json+="{\"id\":"+String(r.id)+",\"name\":\""+escapeName(r.name)+"\",\"enabled\":"+jsonBool(r.enabled);
    json+=",\"trigger\":"+String(r.trigger)+",\"source\":"+String(r.source)+",\"slot\":"+String(r.slot);
    json+=",\"above\":"; json+=jsonBool(r.above);
    json+=",\"threshold\":"+String(r.threshold,2)+",\"hysteresis\":"+String(r.hysteresis,2);
    json+=",\"hold\":"+String(r.holdSeconds)+",\"minute\":"+String(r.minute)+",\"days\":"+String(r.days);
    json+=",\"groupTarget\":"; json+=jsonBool(r.groupTarget);
    json+=",\"target\":"+String(r.target)+",\"output\":"+String(r.output)+",\"on\":"; json+=jsonBool(r.on);
    json+=",\"lastRun\":"+String(s.lastRun)+",\"runs\":"+String(s.runs)+",\"sent\":"+String(s.sent);
    json+=",\"failed\":"+String(s.failed)+",\"pending\":"+String(s.pending)+",\"queueFull\":"; json+=jsonBool(s.queueFull);
    json+='}';
  }
  json+="]}"; _server.send(200,"application/json",json);
}

void HMWeb::saveAutomationGroup() {
  HMAutomation::Group g{}; uint32_t id;
  if(!_gateway || !number(_server.arg("id"),65535,id) || !copyName(_server.arg("name"),g.name)) {
    _server.send(400,"application/json","{\"ok\":false}"); return;
  }
  g.id=(uint16_t)id;
  String members=_server.arg("members");
  int start=0;
  while(start<(int)members.length() && g.count<HMAutomation::MAX_MEMBERS) {
    int end=members.indexOf(',',start); if(end<0) end=members.length();
    String part=members.substring(start,end); int colon=part.indexOf(':'); uint32_t node,slot;
    if(colon<1 || !number(part.substring(0,colon),UINT32_MAX,node) || !node ||
       !number(part.substring(colon+1),7,slot)) break;
    g.members[g.count++]={node,(uint8_t)slot};
    start=end+1;
    if(end==(int)members.length()) { start=members.length()+1; break; }
  }
  bool complete=start==(int)members.length()+1 && g.count;
  bool ok=complete && _gateway->automation().saveGroup(g);
  _server.send(ok?200:409,"application/json",ok?"{\"ok\":true}":"{\"ok\":false,\"error\":\"Controleer leden, limiet en actieve regels voor deze groep.\"}");
}
void HMWeb::deleteAutomationGroup() {
  uint32_t id; bool ok=_gateway && number(_server.arg("id"),65535,id) && _gateway->automation().deleteGroup((uint16_t)id);
  _server.send(ok?200:409,"application/json",ok?"{\"ok\":true}":"{\"ok\":false,\"error\":\"Groep wordt mogelijk door een automatisering gebruikt.\"}");
}
void HMWeb::runAutomationGroup() {
  uint32_t id,on; int count=-1;
  if(_gateway && number(_server.arg("id"),65535,id) && number(_server.arg("on"),1,on))
    count=_gateway->automation().runGroup((uint16_t)id,on!=0);
  if(count<0) _server.send(409,"application/json","{\"ok\":false,\"error\":\"Geen outputs of wachtrij vol.\"}");
  else _server.send(200,"application/json","{\"ok\":true,\"queued\":"+String(count)+"}");
}
void HMWeb::saveAutomationRule() {
  HMAutomation::Rule r{}; uint32_t id,trigger,source,slot,above,hold,minute,days,group,target,output,on;
  bool ok=_gateway && number(_server.arg("id"),65535,id) && copyName(_server.arg("name"),r.name) &&
    number(_server.arg("trigger"),3,trigger) && number(_server.arg("source"),UINT32_MAX,source) &&
    number(_server.arg("slot"),3,slot) && number(_server.arg("above"),1,above) &&
    decimal(_server.arg("threshold"),r.threshold) && decimal(_server.arg("hysteresis"),r.hysteresis) &&
    number(_server.arg("hold"),3600,hold) && number(_server.arg("minute"),1439,minute) &&
    number(_server.arg("days"),127,days) && number(_server.arg("groupTarget"),1,group) &&
    number(_server.arg("target"),UINT32_MAX,target) && number(_server.arg("output"),3,output) &&
    number(_server.arg("on"),1,on);
  if(ok) {
    r.id=id; r.trigger=trigger; r.source=source; r.slot=slot; r.above=above;
    r.holdSeconds=hold; r.minute=minute; r.days=days; r.groupTarget=group;
    r.target=target; r.output=output; r.on=on;
    ok=_gateway->automation().saveRule(r);
  }
  _server.send(ok?200:409,"application/json",ok?"{\"ok\":true}":"{\"ok\":false,\"error\":\"Controleer de bron, actie en limieten.\"}");
}
void HMWeb::deleteAutomationRule() {
  uint32_t id; bool ok=_gateway && number(_server.arg("id"),65535,id) && _gateway->automation().deleteRule((uint16_t)id);
  _server.send(ok?200:409,"application/json",ok?"{\"ok\":true}":"{\"ok\":false}");
}
void HMWeb::enableAutomationRule() {
  uint32_t id,en; bool ok=_gateway && number(_server.arg("id"),65535,id) &&
    number(_server.arg("enabled"),1,en) && _gateway->automation().enableRule((uint16_t)id,en!=0);
  _server.send(ok?200:409,"application/json",ok?"{\"ok\":true}":"{\"ok\":false,\"error\":\"Controleer de automatisering en de gekoppelde apparaten.\"}");
}
