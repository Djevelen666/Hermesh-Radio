#include "HM_Thermostats.h"
#include "HM_Gateway.h"
#include <HM_Protocol.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <vector>

namespace {
const char* path="/hm_thermostats.bin";
const char* backup="/hm_thermostats.bak";
const char* temp="/hm_thermostats.tmp";
struct Header { uint32_t magic; uint16_t version,crc; };
struct LegacyConfigV1 {
  uint32_t sensor, outputNode;
  uint16_t minOffSeconds;
  int16_t target10;
  uint8_t band10, output, mode, enabled;
  char name[25];
};
struct LegacyConfigV2 {
  uint32_t sensor, outputNode;
  uint16_t minOffSeconds, minOnSeconds;
  int16_t target10;
  uint8_t band10, output, mode, enabled;
  char name[25];
};
static_assert(sizeof(LegacyConfigV1)==sizeof(LegacyConfigV2), "Thermostat v1/v2 layout changed");
static_assert(sizeof(HMThermostats::SwitchEvent)==8, "Thermostat history event layout changed");
static_assert(sizeof(HMThermostats::ModeEvent)==8, "Thermostat mode event layout changed");
const uint32_t magic=0x48544831UL;
const uint32_t historyRetentionDays=30;
const size_t maxHistoryEventsPerDay=512;
void historyPath(char* path,size_t capacity,uint8_t id,uint32_t day) {
  snprintf(path,capacity,"/th_%u_%lu.bin",id,(unsigned long)day);
}
void modePath(char* path,size_t capacity,uint8_t id,uint32_t day) {
  snprintf(path,capacity,"/tw_%u_%lu.bin",id,(unsigned long)day);
}
bool shape(const HMThermostats::Config& c) {
  const bool woodOk=!c.woodSensor ? c.woodSelection==0 :
    c.woodSensor!=c.sensor && c.mode==0 && c.woodSelection<=2 &&
    c.woodTarget10>=50 && c.woodTarget10<=350 &&
    c.woodOn10>=50 && c.woodOn10<=350 &&
    c.woodOff10>=50 && c.woodOff10<c.woodOn10;
  return woodOk && c.sensor && c.outputNode && c.output<4 && c.mode<=1 && c.enabled<=1 &&
    c.target10>=50 && c.target10<=350 && c.band10>=1 && c.band10<=50 &&
    c.minOffSeconds<=900 && c.minOnSeconds<=900 && c.name[0] && memchr(c.name,0,sizeof(c.name));
}
}

void HMThermostats::begin(fs::FS& fs,HMGateway& gateway) {
  _fs=&fs; _gateway=&gateway;
  for(auto& t:_offSince) t=millis();
  for(auto& t:_onSince) t=0;
  if(!fs.exists(path) && !fs.exists(backup)) { _storageOk=true; return; }
  if(read(path)) { _storageOk=true; return; }
  if(read(backup)) {
    if(fs.exists(path) && !fs.remove(path)) return;
    _storageOk=fs.rename(backup,path);
  }
}
bool HMThermostats::read(const char* file) {
  File f=_fs->open(file,"r"); if(!f) return false;
  Header h{}; Config candidate[MAX_COUNT]{};
  const size_t size=f.size();
  bool ok=size>=sizeof(h) && f.read((uint8_t*)&h,sizeof(h))==sizeof(h) && h.magic==magic;
  if(ok && h.version==3) {
    ok=size==sizeof(h)+sizeof(candidate) &&
      f.read((uint8_t*)candidate,sizeof(candidate))==sizeof(candidate) &&
      h.crc==Hermesh::crc16((const uint8_t*)candidate,sizeof(candidate));
  } else if(ok && h.version==2) {
    LegacyConfigV2 legacy[MAX_COUNT]{};
    ok=size==sizeof(h)+sizeof(legacy) &&
      f.read((uint8_t*)legacy,sizeof(legacy))==sizeof(legacy) &&
      h.crc==Hermesh::crc16((const uint8_t*)legacy,sizeof(legacy));
    if(ok) for(uint8_t i=0;i<MAX_COUNT;i++) {
      candidate[i].sensor=legacy[i].sensor; candidate[i].outputNode=legacy[i].outputNode;
      candidate[i].minOffSeconds=legacy[i].minOffSeconds; candidate[i].minOnSeconds=legacy[i].minOnSeconds;
      candidate[i].target10=legacy[i].target10; candidate[i].band10=legacy[i].band10;
      candidate[i].output=legacy[i].output; candidate[i].mode=legacy[i].mode;
      candidate[i].enabled=legacy[i].enabled; memcpy(candidate[i].name,legacy[i].name,sizeof(candidate[i].name));
    }
  } else if(ok && h.version==1) {
    LegacyConfigV1 legacy[MAX_COUNT]{};
    ok=size==sizeof(h)+sizeof(legacy) &&
      f.read((uint8_t*)legacy,sizeof(legacy))==sizeof(legacy) &&
      h.crc==Hermesh::crc16((const uint8_t*)legacy,sizeof(legacy));
    if(ok) for(uint8_t i=0;i<MAX_COUNT;i++) {
      candidate[i].sensor=legacy[i].sensor; candidate[i].outputNode=legacy[i].outputNode;
      candidate[i].minOffSeconds=legacy[i].minOffSeconds; candidate[i].minOnSeconds=0;
      candidate[i].target10=legacy[i].target10; candidate[i].band10=legacy[i].band10;
      candidate[i].output=legacy[i].output; candidate[i].mode=legacy[i].mode;
      candidate[i].enabled=legacy[i].enabled; memcpy(candidate[i].name,legacy[i].name,sizeof(candidate[i].name));
    }
  } else ok=false;
  f.close();
  if(!ok) return false;
  for(uint8_t i=0;i<MAX_COUNT;i++) if(candidate[i].sensor) {
    if(!shape(candidate[i])) return false;
    for(uint8_t j=0;j<i;j++) if(candidate[j].sensor && candidate[j].outputNode==candidate[i].outputNode &&
       candidate[j].output==candidate[i].output) return false;
  }
  memcpy(_config,candidate,sizeof(candidate)); return true;
}
bool HMThermostats::persist() {
  if(!_fs || !_storageOk) return false;
  File f=_fs->open(temp,"w"); if(!f) return false;
  Header h{magic,3,Hermesh::crc16((const uint8_t*)_config,sizeof(_config))};
  bool ok=f.write((const uint8_t*)&h,sizeof(h))==sizeof(h) &&
    f.write((const uint8_t*)_config,sizeof(_config))==sizeof(_config);
  f.flush(); f.close();
  if(!ok) { _fs->remove(temp); return false; }
  if(_fs->exists(backup)) _fs->remove(backup);
  bool had=_fs->exists(path);
  if(had && !_fs->rename(path,backup)) { _fs->remove(temp); return false; }
  if(!_fs->rename(temp,path)) { if(had) _fs->rename(backup,path); return false; }
  return true;
}
bool HMThermostats::owns(uint32_t node,uint8_t output) const {
  for(const Config& c:_config) if(c.sensor && c.outputNode==node && c.output==output) return true;
  return false;
}
bool HMThermostats::valid(const Config& c,uint8_t id) const {
  if(!shape(c) || !_gateway) return false;
  HMGateway::NodeRecord sensor,out;
  if(!_gateway->getNodeById(c.sensor,sensor) || !sensor.paired || sensor.revoked || !sensor.i2cEnabled ||
     !(sensor.ahtSupported || sensor.ahtValid)) return false;
  if(c.woodSensor) {
    HMGateway::NodeRecord second;
    if(!_gateway->getNodeById(c.woodSensor,second) || !second.paired || second.revoked ||
       !second.i2cEnabled || !(second.ahtSupported || second.ahtValid)) return false;
  }
  if(!_gateway->getNodeById(c.outputNode,out) || !out.paired || out.revoked ||
     !(out.ioEnabledMask&(1U<<(c.output+4))) || (out.momentaryMask&(1U<<c.output))) return false;
  for(uint8_t i=0;i<MAX_COUNT;i++) if(i+1!=id && _config[i].sensor &&
     _config[i].outputNode==c.outputNode && _config[i].output==c.output) return false;
  return !_gateway->automation().controlsOutput(c.outputNode,c.output);
}
bool HMThermostats::confirmedOff(uint32_t node,uint8_t output) const {
  HMGateway::NodeRecord n;
  if(!_gateway || output>=4 || !_gateway->getNodeById(node,n) || !n.paired || n.revoked ||
     !n.lastSeen || millis()-n.lastSeen>=HMGateway::NODE_OFFLINE_MS ||
     !(n.ioEnabledMask&(1U<<(output+4))) || (n.momentaryMask&(1U<<output))) return false;
  uint8_t bit=1U<<output;
  return (n.outputKnownMask&bit) && !(n.outputStateMask&bit) && !(n.outputPendingMask&bit);
}
bool HMThermostats::save(uint8_t id,const Config& value) {
  if(!_storageOk) return false;
  int index=id?(int)id-1:-1;
  if(id && (index>=MAX_COUNT || !_config[index].sensor || _config[index].enabled)) return false;
  if(!id) { for(uint8_t i=0;i<MAX_COUNT;i++) if(!_config[i].sensor) { index=i; break; } }
  if(index<0 || !valid(value,index+1)) return false;
  // Geef de oude uitgang pas vrij als beide uitgangen bevestigd uit staan.
  if(id && (_config[index].outputNode!=value.outputNode || _config[index].output!=value.output)) {
    const Config& old=_config[index];
    if(!confirmedOff(old.outputNode,old.output) || !confirmedOff(value.outputNode,value.output)) return false;
  }
  bool outputChanged=id && (_config[index].outputNode!=value.outputNode || _config[index].output!=value.output);
  Config old=_config[index]; _config[index]=value; _config[index].enabled=0;
  if(!persist()) { _config[index]=old; return false; }
  if(outputChanged) _outputSeen[index]=false;
  _offSince[index]=millis(); _onSince[index]=0; _lastTry[index]=0;
  _woodActive[index]=false; _woodAbove[index]=false; _woodBelow[index]=false;
  _woodSampleSeen[index]=false; _woodEventPending[index]=false;
  _woodHistoryPending[index]=false; return true;
}
bool HMThermostats::setTarget(uint8_t id,int16_t target) {
  if(!_storageOk || !id || id>MAX_COUNT || !_config[id-1].sensor || target<50 || target>350) return false;
  Config& c=_config[id-1]; int16_t old=c.target10; c.target10=target;
  if(persist()) return true; c.target10=old; return false;
}
bool HMThermostats::setWoodSelection(uint8_t id,uint8_t selection) {
  if(!_storageOk || !id || id>MAX_COUNT || selection>2) return false;
  Config& c=_config[id-1]; if(!c.sensor || !c.woodSensor) return false;
  if(c.woodSelection==selection) return true;
  uint8_t old=c.woodSelection; c.woodSelection=selection;
  if(!persist()) { c.woodSelection=old; return false; }
  _woodAbove[id-1]=false; _woodBelow[id-1]=false; _woodSampleSeen[id-1]=false;
  return true;
}
bool HMThermostats::setEnabled(uint8_t id,bool enabled) {
  if(!_storageOk || !id || id>MAX_COUNT || !_config[id-1].sensor) return false;
  Config& c=_config[id-1]; if(enabled && !valid(c,id)) return false;
  uint8_t old=c.enabled; c.enabled=enabled;
  if(!persist()) { c.enabled=old; return false; }
  _offSince[id-1]=millis(); _onSince[id-1]=0; _lastTry[id-1]=0;
  _woodAbove[id-1]=false; _woodBelow[id-1]=false; _woodSampleSeen[id-1]=false;
  return true;
}
bool HMThermostats::remove(uint8_t id) {
  if(!_storageOk || !id || id>MAX_COUNT) return false;
  Config& c=_config[id-1]; HMGateway::NodeRecord out;
  if(!c.sensor || c.enabled || !_gateway->getNodeById(c.outputNode,out) || !out.lastSeen ||
     millis()-out.lastSeen>=HMGateway::NODE_OFFLINE_MS || !(out.outputKnownMask&(1U<<c.output)) ||
     (out.outputStateMask&(1U<<c.output)) || (out.outputPendingMask&(1U<<c.output))) return false;
  Config old=c; c=Config{};
  if(persist()) {
    removeHistory(id); _outputSeen[id-1]=false; _historyPending[id-1]=false;
    _woodActive[id-1]=false; _woodEventPending[id-1]=false;
    _woodHistoryPending[id-1]=false; return true;
  }
  c=old; return false;
}
void HMThermostats::cleanupHistory(uint32_t today) {
  if(!_fs || _historyCleanupDay==today) return;
  File root=_fs->open("/","r"); if(!root || !root.isDirectory()) return;
  std::vector<String> expired;
  for(File f=root.openNextFile();f;f=root.openNextFile()) {
    String name=f.name(); f.close();
    const char* base=strrchr(name.c_str(),'/'); base=base?base+1:name.c_str();
    if(strncmp(base,"th_",3)!=0 && strncmp(base,"tw_",3)!=0) continue;
    char* end=nullptr; unsigned long id=strtoul(base+3,&end,10);
    if(end==base+3 || *end!='_') continue;
    unsigned long day=strtoul(end+1,&end,10);
    if(strcmp(end,".bin")!=0 || id<1 || id>MAX_COUNT || day+historyRetentionDays>=today) continue;
    expired.push_back(String("/")+base);
  }
  root.close();
  for(const String& expiredPath:expired) _fs->remove(expiredPath.c_str());
  _historyCleanupDay=today;
}
void HMThermostats::removeHistory(uint8_t id) {
  if(!_fs || !id || id>MAX_COUNT) return;
  File root=_fs->open("/","r"); if(!root || !root.isDirectory()) return;
  String prefix=String("th_")+String(id)+"_";
  String modePrefix=String("tw_")+String(id)+"_";
  std::vector<String> matches;
  for(File f=root.openNextFile();f;f=root.openNextFile()) {
    String name=f.name(); f.close();
    const char* base=strrchr(name.c_str(),'/'); base=base?base+1:name.c_str();
    if(String(base).startsWith(prefix) || String(base).startsWith(modePrefix)) matches.push_back(String("/")+base);
  }
  root.close();
  for(const String& path:matches) _fs->remove(path.c_str());
}
bool HMThermostats::recordSwitchEvent(uint8_t id,bool on) {
  if(!_fs || !id || id>MAX_COUNT) return false;
  uint32_t now=HMClimateHistory::currentTime(); if(!now) return false;
  SwitchEvent previous{};
  if(history(id,&previous,1) && previous.on==(uint8_t)on) return true;
  uint32_t day=now/86400UL; cleanupHistory(day);
  char path[32]; historyPath(path,sizeof(path),id,day);
  bool exists=_fs->exists(path); File f=_fs->open(path,exists?"r+":"w"); if(!f) return false;
  size_t size=f.size();
  if(size%sizeof(SwitchEvent) || size/sizeof(SwitchEvent)>maxHistoryEventsPerDay) {
    f.close(); _fs->remove(path); f=_fs->open(path,"w");
    if(!f) return false; size=0;
  }
  if(size/sizeof(SwitchEvent)>=maxHistoryEventsPerDay) { f.close(); return false; }
  SwitchEvent event{now,(uint8_t)on,{0,0,0}};
  bool ok=f.seek(size) && f.write((const uint8_t*)&event,sizeof(event))==sizeof(event);
  f.flush(); f.close(); return ok;
}
size_t HMThermostats::history(uint8_t id,SwitchEvent* events,size_t capacity) const {
  if(!_fs || !id || id>MAX_COUNT || !events || !capacity) return 0;
  uint32_t now=HMClimateHistory::currentTime(); if(!now) return 0;
  uint32_t today=now/86400UL; size_t count=0;
  for(uint32_t age=0;age<historyRetentionDays && age<=today && count<capacity;age++) {
    char path[32]; historyPath(path,sizeof(path),id,today-age);
    File f=_fs->open(path,"r"); if(!f) continue;
    size_t size=f.size();
    if(size%sizeof(SwitchEvent) || size/sizeof(SwitchEvent)>maxHistoryEventsPerDay) { f.close(); continue; }
    size_t offset=size;
    while(offset>=sizeof(SwitchEvent) && count<capacity) {
      offset-=sizeof(SwitchEvent); SwitchEvent event{};
      if(!f.seek(offset) || f.read((uint8_t*)&event,sizeof(event))!=sizeof(event)) break;
      if(event.timestamp>=1700000000UL && event.on<=1) events[count++]=event;
    }
    f.close();
  }
  return count;
}
bool HMThermostats::recordModeEvent(uint8_t id,bool active,bool automatic) {
  if(!_fs || !id || id>MAX_COUNT) return false;
  uint32_t now=HMClimateHistory::currentTime(); if(!now) return false;
  uint32_t day=now/86400UL; cleanupHistory(day);
  char path[32]; modePath(path,sizeof(path),id,day);
  bool exists=_fs->exists(path); File f=_fs->open(path,exists?"r+":"w"); if(!f) return false;
  size_t size=f.size();
  if(size%sizeof(ModeEvent) || size/sizeof(ModeEvent)>maxHistoryEventsPerDay) {
    f.close(); _fs->remove(path); f=_fs->open(path,"w");
    if(!f) return false; size=0;
  }
  if(size/sizeof(ModeEvent)>=maxHistoryEventsPerDay) { f.close(); return false; }
  ModeEvent event{now,(uint8_t)active,(uint8_t)automatic,{0,0}};
  bool ok=f.seek(size) && f.write((const uint8_t*)&event,sizeof(event))==sizeof(event);
  f.flush(); f.close(); return ok;
}
size_t HMThermostats::modeHistory(uint8_t id,ModeEvent* events,size_t capacity) const {
  if(!_fs || !id || id>MAX_COUNT || !events || !capacity) return 0;
  uint32_t now=HMClimateHistory::currentTime(); if(!now) return 0;
  uint32_t today=now/86400UL; size_t count=0;
  for(uint32_t age=0;age<historyRetentionDays && age<=today && count<capacity;age++) {
    char path[32]; modePath(path,sizeof(path),id,today-age);
    File f=_fs->open(path,"r"); if(!f) continue;
    size_t size=f.size();
    if(size%sizeof(ModeEvent) || size/sizeof(ModeEvent)>maxHistoryEventsPerDay) { f.close(); continue; }
    size_t offset=size;
    while(offset>=sizeof(ModeEvent) && count<capacity) {
      offset-=sizeof(ModeEvent); ModeEvent event{};
      if(!f.seek(offset) || f.read((uint8_t*)&event,sizeof(event))!=sizeof(event)) break;
      if(event.timestamp>=1700000000UL && event.active<=1 && event.automatic<=1) events[count++]=event;
    }
    f.close();
  }
  return count;
}
bool HMThermostats::takeModeEvent(uint8_t& id,bool& active) {
  for(uint8_t i=0;i<MAX_COUNT;i++) if(_woodEventPending[i]) {
    id=i+1; active=_woodEventActive[i]; _woodEventPending[i]=false; return true;
  }
  return false;
}
void HMThermostats::poll() {
  if(!_storageOk || !_gateway) return;
  uint32_t now=millis(); if(now-_lastPoll<2000UL) return; _lastPoll=now;
  for(uint8_t i=0;i<MAX_COUNT;i++) {
    const Config& c=_config[i]; if(!c.sensor) continue;
    HMGateway::NodeRecord sensor,wood,out;
    bool primaryOk=_gateway->getNodeById(c.sensor,sensor) && sensor.paired && !sensor.revoked &&
      sensor.lastSeen && now-sensor.lastSeen<HMGateway::NODE_OFFLINE_MS && sensor.i2cEnabled &&
      sensor.ahtValid && now-sensor.sensorSeen<(uint32_t)(sensor.ahtInterval+45UL)*1000UL;
    bool woodOk=c.woodSensor && _gateway->getNodeById(c.woodSensor,wood) && wood.paired && !wood.revoked &&
      wood.lastSeen && now-wood.lastSeen<HMGateway::NODE_OFFLINE_MS && wood.i2cEnabled &&
      wood.ahtValid && now-wood.sensorSeen<(uint32_t)(wood.ahtInterval+45UL)*1000UL;
    if(_woodHistoryPending[i] && HMClimateHistory::currentTime())
      _woodHistoryPending[i]=!recordModeEvent(i+1,_woodHistoryActive[i],_woodHistoryAutomatic[i]);
    bool active=_woodActive[i];
    if(!c.enabled || !c.woodSensor || c.woodSelection==0) active=false;
    else if(c.woodSelection==2) active=true;
    else if(primaryOk) {
      uint32_t sample=sensor.ahtSampleSeen ? (0x80000000UL | sensor.ahtSample) : sensor.sensorSeen;
      if(!_woodSampleSeen[i] || sample!=_woodLastSample[i]) {
        _woodSampleSeen[i]=true; _woodLastSample[i]=sample;
        if(!active) {
          _woodBelow[i]=false;
          if(sensor.temperature10>=c.woodOn10) {
            if(_woodAbove[i]) active=true;
            else _woodAbove[i]=true;
          } else _woodAbove[i]=false;
        } else {
          _woodAbove[i]=false;
          if(sensor.temperature10<=c.woodOff10) {
            if(_woodBelow[i]) active=false;
            else _woodBelow[i]=true;
          } else _woodBelow[i]=false;
        }
      }
    }
    if(active!=_woodActive[i]) {
      _woodActive[i]=active; _woodAbove[i]=false; _woodBelow[i]=false;
      bool automatic=c.enabled && c.woodSensor && c.woodSelection==1;
      if(!recordModeEvent(i+1,active,automatic)) {
        _woodHistoryPending[i]=true; _woodHistoryActive[i]=active; _woodHistoryAutomatic[i]=automatic;
      }
      _woodEventPending[i]=true; _woodEventActive[i]=active;
    }
    // Automatisch bedrijf vereist beide recente sensoren; bij uitval gaat de CV veilig uit.
    bool sensorOk=active?woodOk:primaryOk;
    if(c.woodSelection==1 && c.woodSensor && !primaryOk) sensorOk=false;
    bool outOk=_gateway->getNodeById(c.outputNode,out) && out.paired && !out.revoked && out.lastSeen &&
      now-out.lastSeen<HMGateway::NODE_OFFLINE_MS && (out.ioEnabledMask&(1U<<(c.output+4))) &&
      !(out.momentaryMask&(1U<<c.output));
    if(!outOk) { _status[i]=NoOutput; continue; }
    uint8_t bit=1U<<c.output;
    bool known=out.outputKnownMask&bit, actual=out.outputStateMask&bit, pending=out.outputPendingMask&bit;
    if(_historyPending[i] && HMClimateHistory::currentTime())
      _historyPending[i]=!recordSwitchEvent(i+1,_historyPendingOn[i]);
    if(known && !pending) {
      if(!_outputSeen[i]) {
        _outputSeen[i]=true; _lastOutputOn[i]=actual;
        if(!recordSwitchEvent(i+1,actual)) { _historyPending[i]=true; _historyPendingOn[i]=actual; }
      } else if(actual!=_lastOutputOn[i]) {
        _lastOutputOn[i]=actual;
        if(!recordSwitchEvent(i+1,actual)) { _historyPending[i]=true; _historyPendingOn[i]=actual; }
      }
    }
    if(known && actual) { if(!_onSince[i]) _onSince[i]=now; }
    else _onSince[i]=0;
    bool desired=false;
    if(!c.enabled) _status[i]=Disabled;
    else if(!sensorOk) _status[i]=NoSensor;
    else if(!known) _status[i]=Waiting;
    else {
      int t=active?wood.temperature10:sensor.temperature10;
      int16_t target=active?c.woodTarget10:c.target10;
      desired=actual;
      if(c.mode==0) {
        if(t<=target-c.band10) desired=true;
        if(t>=target+c.band10) desired=false;
      } else {
        if(t>=target+c.band10) desired=true;
        if(t<=target-c.band10) desired=false;
      }
      if(!actual && desired && now-_offSince[i]<(uint32_t)c.minOffSeconds*1000UL) { desired=false; _status[i]=Waiting; }
      else if(actual && !desired && c.minOnSeconds && _onSince[i] &&
              now-_onSince[i]<(uint32_t)c.minOnSeconds*1000UL) { desired=true; _status[i]=Waiting; }
      else _status[i]=desired?(c.mode?Cooling:Heating):Idle;
    }
    // Een bevestigde uitstand start de wachttijd na een actieve uitgang.
    if(known && actual) _offSince[i]=now;
    if(!pending && ((!known && !desired) || (known && actual!=desired)) &&
       (!_lastTry[i] || now-_lastTry[i]>=5000UL)) {
      _lastTry[i]=now;
      if(_gateway->setNodeOutput(c.outputNode,c.output,desired,true) && desired && _status[i]!=NoSensor) _status[i]=Switching;
    }
  }
}
