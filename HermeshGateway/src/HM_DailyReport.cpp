#include "HM_DailyReport.h"
#include <WiFi.h>
#include <time.h>

namespace {
constexpr uint32_t daySeconds=86400;
constexpr const char* eventPrefix="hr_event_";
constexpr const char* reportPrefix="hr_daily_";
constexpr const char* draft="/hr_daily.tmp";
enum Kind : uint32_t { Heartbeat, LinkDown, LinkUp, SensorDown, SensorUp, WifiDown, WifiUp };
struct Event { uint32_t time, node; Kind kind; };
struct Totals {
  uint32_t id=0;
  unsigned linkDown=0, linkUp=0, sensorDown=0, sensorUp=0;
};

String filename(const char* prefix,uint32_t key,const char* extension) {
  return String('/')+prefix+String(key)+extension;
}

uint32_t keyFor(const char* path,const char* prefix,const char* extension) {
  const char* name=strrchr(path,'/');
  name=name?name+1:path;
  const size_t size=strlen(prefix);
  if(strncmp(name,prefix,size)!=0 || name[size]<'0' || name[size]>'9') return 0;
  char* end=nullptr;
  const unsigned long key=strtoul(name+size,&end,10);
  return strcmp(end,extension)==0?key:0;
}

uint32_t reportBoundary(uint32_t now) {
  time_t instant=now;
  tm local{};
  if(!localtime_r(&instant,&local)) return 0;
  if(local.tm_hour<5) --local.tm_mday;
  local.tm_hour=5;
  local.tm_min=0;
  local.tm_sec=0;
  local.tm_isdst=-1;
  const time_t end=mktime(&local);
  return end>0 && end<=instant?(uint32_t)end:0;
}

String quoted(const char* name) {
  String output="\"";
  for(;*name;name++) {
    if((uint8_t)*name<32) continue;
    if(*name=='"' || *name=='\\') output+='\\';
    output+=*name;
  }
  return output+'"';
}
}

void HMDailyReport::begin(fs::FS& fs) {
  _fs=&fs;
  File root=fs.open("/");
  for(File file=root.openNextFile();file;file=root.openNextFile()) {
    const uint32_t end=keyFor(file.name(),reportPrefix,".json");
    if(end>_latest) _latest=end;
  }
}

bool HMDailyReport::poll(const HMGateway& gateway) {
  if(!_fs) return false;
  const uint32_t ms=millis();
  if(_checkAt && ms-_checkAt<5000) return false;
  _checkAt=ms;
  const uint32_t now=HMClimateHistory::currentTime();
  if(!now) return false;

  const bool beat=!_heartbeatAt || now<_heartbeatAt || now-_heartbeatAt>=60;
  File journal;
  auto append=[&](uint32_t id,Kind kind) {
    if(!journal) {
      const String path=filename(eventPrefix,now/daySeconds,".bin");
      journal=_fs->open(path.c_str(),_fs->exists(path.c_str())?"r+":"w");
      if(!journal) return false;
      const size_t end=journal.size()/sizeof(Event)*sizeof(Event);
      if(!journal.seek(end)) { journal.close(); return false; }
    }
    const Event event{now,id,kind};
    return journal.position()<192*1024 && journal.write((const uint8_t*)&event,sizeof(event))==sizeof(event);
  };
  if(beat && append(0,Heartbeat)) _heartbeatAt=now;
  const bool wifi=WiFi.status()==WL_CONNECTED;
  if(!_wifiKnown || wifi==_wifiUp || append(0,wifi?WifiUp:WifiDown)) {
    _wifiUp=wifi;
    _wifiKnown=true;
  }

  for(auto& state:_nodes) state.seen=false;
  for(uint8_t i=0;i<64;i++) {
    HMGateway::NodeRecord node;
    if(!gateway.getNode(i,node)) break;
    if(!node.paired || node.revoked) continue;
    Observed* state=nullptr;
    for(auto& candidate:_nodes) {
      if(candidate.id==node.nodeId) { state=&candidate; break; }
      if(!candidate.id && !state) state=&candidate;
    }
    if(!state) continue;
    state->id=node.nodeId;
    state->seen=true;
    const bool link=node.lastSeen && ms-node.lastSeen<HMGateway::NODE_OFFLINE_MS;
    // Na herstart begint volgen zodra de eerste radiomelding binnenkomt.
    if(link || state->linkKnown) {
      if(!state->linkKnown || state->linkUp==link || append(node.nodeId,link?LinkUp:LinkDown)) {
        state->linkKnown=true;
        state->linkUp=link;
      }
    }
    if(!node.i2cEnabled) { state->sensorKnown=false; continue; }
    if(!link) continue;
    bool hasSensor=node.ahtValid || state->sensorKnown;
    for(uint8_t a=0;a<node.i2cCount;a++) if(node.i2cAddresses[a]==0x38) hasSensor=true;
    if(!hasSensor) continue;
    const bool sensor=node.ahtValid && ms-node.sensorSeen<(uint32_t)(node.ahtInterval+45UL)*1000UL;
    if(!state->sensorKnown || state->sensorUp==sensor || append(node.nodeId,sensor?SensorUp:SensorDown)) {
      state->sensorKnown=true;
      state->sensorUp=sensor;
    }
  }
  for(auto& state:_nodes) if(!state.seen) state={};
  if(journal) journal.close();

  const uint32_t end=reportBoundary(now);
  if(!end || end<=_latest || end==_checkedEnd) return false;
  // Probeer bij opslagproblemen later opnieuw, zonder iedere poll bestanden te lezen.
  if(_attemptAt && ms-_attemptAt<60000) return false;
  _attemptAt=ms;
  if(!build(gateway,end)) return false;
  _checkedEnd=end;
  cleanup(now);
  return _latest==end;
}

bool HMDailyReport::build(const HMGateway& gateway,uint32_t end) {
  const uint32_t start=end-daySeconds;
  Totals nodes[64]{};
  unsigned wifiDown=0,wifiUp=0, covered=0;
  bool observed=false;
  uint32_t previousBeat=0;
  for(uint32_t day=start/daySeconds;day<=end/daySeconds;day++) {
    File file=_fs->open(filename(eventPrefix,day,".bin").c_str());
    if(!file) continue;
    Event event{};
    while(file.read((uint8_t*)&event,sizeof(event))==sizeof(event)) {
      if(event.time<start || event.time>=end) continue;
      if(event.kind==Heartbeat) {
        if(previousBeat && event.time>previousBeat && event.time-previousBeat<=90) covered+=event.time-previousBeat;
        if(event.time>previousBeat) previousBeat=event.time;
        observed=true;
        continue;
      }
      if(event.kind==WifiDown) { ++wifiDown; continue; }
      if(event.kind==WifiUp) { ++wifiUp; continue; }
      if(!event.node) continue;
      for(auto& node:nodes) if(!node.id || node.id==event.node) {
        node.id=event.node;
        switch(event.kind) {
          case LinkDown: ++node.linkDown; break;
          case LinkUp: ++node.linkUp; break;
          case SensorDown: ++node.sensorDown; break;
          case SensorUp: ++node.sensorUp; break;
          default: break;
        }
        break;
      }
    }
  }
  // Een nieuwe installatie maakt bij de eerste boot geen leeg rapport over gisteren.
  if(!observed) return true;
  String json;
  if(!json.reserve(12000)) return false;
  json="{\"start\":"+String(start)+",\"end\":"+String(end)+",\"coveredSeconds\":"+String(covered);
  json+=",\"wifiDown\":"+String(wifiDown)+",\"wifiUp\":"+String(wifiUp)+",\"nodes\":[";
  bool first=true;
  auto add=[&](uint32_t id,const char* name,const Totals& counts,bool linkDown,bool sensorDown) {
    if(!first) json+=',';
    first=false;
    json+="{\"id\":"+String(id)+",\"name\":"+quoted(name);
    json+=",\"linkDown\":"+String(counts.linkDown)+",\"linkUp\":"+String(counts.linkUp);
    json+=",\"sensorDown\":"+String(counts.sensorDown)+",\"sensorUp\":"+String(counts.sensorUp);
    json+=",\"linkUnavailable\":"; json+=linkDown?"true":"false";
    json+=",\"sensorUnavailable\":"; json+=sensorDown?"true":"false";
    json+='}';
  };
  for(uint8_t i=0;i<64;i++) {
    HMGateway::NodeRecord node;
    if(!gateway.getNode(i,node)) break;
    if(!node.paired || node.revoked) continue;
    Totals counts{};
    for(auto& total:nodes) if(total.id==node.nodeId) { counts=total; total.id=0; break; }
    bool linkDown=!node.lastSeen || millis()-node.lastSeen>=HMGateway::NODE_OFFLINE_MS;
    bool sensorDown=false;
    for(const auto& observedNode:_nodes) if(observedNode.id==node.nodeId) {
      sensorDown=!linkDown && observedNode.sensorKnown && !observedNode.sensorUp;
      break;
    }
    add(node.nodeId,node.name,counts,linkDown,sensorDown);
  }
  for(const auto& node:nodes) if(node.id) add(node.id,"",node,false,false);
  json+="]}";
  File file=_fs->open(draft,"w");
  if(!file) return false;
  const bool written=file.print(json)==json.length();
  file.close();
  if(!written || !_fs->rename(draft,filename(reportPrefix,end,".json").c_str())) {
    _fs->remove(draft);
    return false;
  }
  _latest=end;
  return true;
}

File HMDailyReport::open(uint32_t end) const {
  return _fs->open(filename(reportPrefix,end,".json").c_str());
}

String HMDailyReport::available() const {
  String json="[";
  File root=_fs->open("/");
  for(File file=root.openNextFile();file;file=root.openNextFile()) {
    const uint32_t end=keyFor(file.name(),reportPrefix,".json");
    if(!end) continue;
    if(json.length()>1) json+=',';
    json+=String(end);
  }
  return json+']';
}

void HMDailyReport::cleanup(uint32_t now) {
  // De directory na iedere verwijdering opnieuw openen.
  for(;;) {
    String expired;
    File root=_fs->open("/");
    for(File file=root.openNextFile();file;file=root.openNextFile()) {
      const uint32_t day=keyFor(file.name(),eventPrefix,".bin");
      const uint32_t end=keyFor(file.name(),reportPrefix,".json");
      if((day && day+2<now/daySeconds) || (end && end+14*daySeconds<now)) {
        expired=String('/')+(day?eventPrefix:reportPrefix)+String(day?day:end)+(day?".bin":".json");
        break;
      }
    }
    root.close();
    if(!expired.length() || !_fs->remove(expired.c_str())) return;
  }
}
