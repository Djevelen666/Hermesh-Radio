#include "HM_Automation.h"
#include "HM_Gateway.h"
#include <HM_Protocol.h>
#include <math.h>
#include <time.h>
#include <string.h>

namespace {
const uint32_t MAGIC=0x484D4155UL;
const uint16_t VERSION=1;
const char* PATH="/hm_automation.bin";
const char* TEMP="/hm_automation.tmp";
const char* BACKUP="/hm_automation.bak";
struct Header { uint32_t magic; uint16_t version,crc; };
bool validName(const char* name) {
  if(!name[0] || !memchr(name,0,25)) return false;
  for(size_t i=0;name[i];++i) if((uint8_t)name[i]<32) return false;
  return true;
}
}

void HMAutomation::begin(fs::FS& fs,HMGateway& gateway) {
  _fs=&fs; _gateway=&gateway;
  if(!_fs->exists(PATH) && !_fs->exists(BACKUP)) { _storageOk=true; return; }
  if(readConfig(PATH)) { _storageOk=true; return; }
  if(readConfig(BACKUP)) {
    if(_fs->exists(PATH) && !_fs->remove(PATH)) return;
    _storageOk=_fs->rename(BACKUP,PATH);
  }
}
bool HMAutomation::readConfig(const char* path) {
  File f=_fs->open(path,"r"); if(!f) return false;
  Header h; Config candidate{};
  bool ok=f.size()==sizeof(h)+sizeof(candidate) &&
    f.read((uint8_t*)&h,sizeof(h))==sizeof(h) &&
    h.magic==MAGIC && h.version==VERSION &&
    f.read((uint8_t*)&candidate,sizeof(candidate))==sizeof(candidate) &&
    h.crc==Hermesh::crc16((const uint8_t*)&candidate,sizeof(candidate));
  f.close();
  if(!ok) return false;
  for(const Group& g:candidate.groups)
    if(g.id && (!validName(g.name) || !g.count || g.count>MAX_MEMBERS)) return false;
  for(const Rule& r:candidate.rules)
    if(r.id && (!validName(r.name) || r.trigger>3 || r.minute>=1440 || r.holdSeconds>3600)) return false;
  _config=candidate; return true;
}
bool HMAutomation::persist() {
  if(!_fs || !_storageOk) return false;
  File f=_fs->open(TEMP,"w"); if(!f) return false;
  Header h{MAGIC,VERSION,Hermesh::crc16((const uint8_t*)&_config,sizeof(_config))};
  bool ok=f.write((const uint8_t*)&h,sizeof(h))==sizeof(h) &&
    f.write((const uint8_t*)&_config,sizeof(_config))==sizeof(_config);
  f.flush(); f.close();
  if(!ok) { _fs->remove(TEMP); return false; }
  if(_fs->exists(BACKUP)) _fs->remove(BACKUP);
  bool had=_fs->exists(PATH);
  if(had && !_fs->rename(PATH,BACKUP)) { _fs->remove(TEMP); return false; }
  if(!_fs->rename(TEMP,PATH)) {
    if(had) _fs->rename(BACKUP,PATH);
    return false;
  }
  return true;
}
int HMAutomation::groupIndex(uint16_t id) const {
  if(!id) return -1;
  for(uint8_t i=0;i<MAX_GROUPS;++i) if(_config.groups[i].id==id) return i;
  return -1;
}
int HMAutomation::ruleIndex(uint16_t id) const {
  if(!id) return -1;
  for(uint8_t i=0;i<MAX_RULES;++i) if(_config.rules[i].id==id) return i;
  return -1;
}
bool HMAutomation::validMember(const Member& m) const {
  HMGateway::NodeRecord n;
  return m.slot<8 && _gateway->getNodeById(m.node,n) && n.paired && !n.revoked;
}
bool HMAutomation::validOutput(uint32_t node,uint8_t output) const {
  return output<4 && validMember(Member{node,(uint8_t)(output+4)});
}
bool HMAutomation::controlsOutput(uint32_t node,uint8_t output) const {
  for(const Rule& r:_config.rules) if(r.id && r.enabled) {
    if(!r.groupTarget && r.target==node && r.output==output) return true;
    if(r.groupTarget && r.target<=65535) {
      int i=groupIndex((uint16_t)r.target); if(i<0) continue;
      const Group& g=_config.groups[i];
      for(uint8_t j=0;j<g.count;j++) if(g.members[j].node==node && g.members[j].slot==output+4) return true;
    }
  }
  return false;
}
void HMAutomation::clearJobs() {
  _jobCount=0;
  for(Runtime& r:_runtime) r.pending=0;
}
bool HMAutomation::saveGroup(Group g) {
  if(!_storageOk || !validName(g.name) || !g.count || g.count>MAX_MEMBERS) return false;
  for(uint8_t i=0;i<g.count;++i) {
    if(!validMember(g.members[i])) return false;
    for(uint8_t j=0;j<i;++j)
      if(g.members[i].node==g.members[j].node && g.members[i].slot==g.members[j].slot) return false;
  }
  int index=groupIndex(g.id);
  if(g.id && index<0) return false;
  if(index>=0) {
    for(const Rule& r:_config.rules)
      if(r.id && r.enabled && r.groupTarget && r.target==g.id) return false;
  } else {
    for(uint8_t i=0;i<MAX_GROUPS;++i) if(!_config.groups[i].id) { index=i; break; }
    if(index<0) return false;
    g.id=1; while(groupIndex(g.id)>=0) ++g.id;
  }
  // Een bestaande uitgeschakelde regel mag geen lege outputgroep krijgen.
  for(const Rule& r:_config.rules) if(r.id && r.groupTarget && r.target==g.id) {
    bool output=false; for(uint8_t i=0;i<g.count;++i) if(g.members[i].slot>=4) output=true;
    if(!output) return false;
  }
  Group old=_config.groups[index]; _config.groups[index]=g;
  if(!persist()) { _config.groups[index]=old; return false; }
  clearJobs(); return true;
}
bool HMAutomation::deleteGroup(uint16_t id) {
  int i=groupIndex(id); if(i<0) return false;
  for(const Rule& r:_config.rules) if(r.id && r.groupTarget && r.target==id) return false;
  Group old=_config.groups[i]; memset(&_config.groups[i],0,sizeof(Group));
  if(!persist()) { _config.groups[i]=old; return false; }
  clearJobs(); return true;
}
bool HMAutomation::validRule(const Rule& r) const {
  if(!validName(r.name) || r.trigger>3 || r.holdSeconds>3600 ||
     !isfinite(r.threshold) || !isfinite(r.hysteresis) || r.hysteresis<0) return false;
  if(r.trigger==3) {
    if(r.minute>=1440 || !r.days || (r.days&0x80)) return false;
  } else {
    HMGateway::NodeRecord n;
    if(!_gateway->getNodeById(r.source,n) || !n.paired || n.revoked) return false;
    if(r.trigger==0 && r.slot>=4) return false;
    if(r.trigger==0 && (r.threshold<0 || r.threshold>1023 || r.hysteresis>1023)) return false;
    if(r.trigger==1 && (r.threshold< -40 || r.threshold>85 || r.hysteresis>125)) return false;
    if(r.trigger==2 && (r.threshold<0 || r.threshold>100 || r.hysteresis>100)) return false;
  }
  if(!r.groupTarget) return validOutput(r.target,r.output) && !_gateway->thermostats().owns(r.target,r.output);
  int gi=r.target<=65535?groupIndex((uint16_t)r.target):-1;
  if(gi<0) return false;
  bool found=false;
  for(uint8_t i=0;i<_config.groups[gi].count;++i) {
    const Member& m=_config.groups[gi].members[i];
    if(m.slot<4) continue;
    if(_gateway->thermostats().owns(m.node,m.slot-4)) return false;
    if(validOutput(m.node,m.slot-4)) found=true;
  }
  return found;
}
bool HMAutomation::saveRule(Rule r) {
  if(!_storageOk || !validRule(r)) return false;
  int i=ruleIndex(r.id); if(r.id && i<0) return false;
  if(i<0) {
    for(uint8_t j=0;j<MAX_RULES;++j) if(!_config.rules[j].id) { i=j; break; }
    if(i<0) return false;
    r.id=1; while(ruleIndex(r.id)>=0) ++r.id;
  }
  // Wijzigingen worden pas actief na expliciet inschakelen.
  r.enabled=false; Rule old=_config.rules[i]; _config.rules[i]=r;
  if(!persist()) { _config.rules[i]=old; return false; }
  _runtime[i]=Runtime{}; clearJobs(); return true;
}
bool HMAutomation::deleteRule(uint16_t id) {
  int i=ruleIndex(id); if(i<0) return false;
  Rule old=_config.rules[i]; memset(&_config.rules[i],0,sizeof(Rule));
  if(!persist()) { _config.rules[i]=old; return false; }
  _runtime[i]=Runtime{}; clearJobs(); return true;
}
bool HMAutomation::enableRule(uint16_t id,bool enabled) {
  int i=ruleIndex(id); if(i<0 || (enabled && !validRule(_config.rules[i]))) return false;
  bool old=_config.rules[i].enabled; _config.rules[i].enabled=enabled;
  if(!persist()) { _config.rules[i].enabled=old; return false; }
  _runtime[i]=Runtime{}; clearJobs(); return true;
}
bool HMAutomation::enqueue(uint16_t rule,bool groupTarget,uint32_t target,uint8_t output,bool on) {
  Job staged[MAX_MEMBERS]; uint8_t count=0;
  if(groupTarget) {
    int gi=target<=65535?groupIndex((uint16_t)target):-1; if(gi<0) return false;
    const Group& g=_config.groups[gi];
    for(uint8_t i=0;i<g.count;++i) if(g.members[i].slot>=4) {
      if(_gateway->thermostats().owns(g.members[i].node,g.members[i].slot-4)) return false;
      staged[count++]=Job{g.members[i].node,rule,(uint8_t)(g.members[i].slot-4),on};
    }
  } else if(validOutput(target,output) && !_gateway->thermostats().owns(target,output)) staged[count++]=Job{target,rule,output,on};
  if(!count || count+_jobCount>32) return false;
  for(uint8_t i=0;i<count;++i) _jobs[_jobCount++]=staged[i];
  if(rule) { int i=ruleIndex(rule); if(i>=0) _runtime[i].pending=count; }
  return true;
}
int HMAutomation::runGroup(uint16_t id,bool on) {
  if(!_storageOk) return -1;
  int i=groupIndex(id); if(i<0) return -1;
  uint8_t before=_jobCount;
  if(!enqueue(0,true,id,0,on)) return -1;
  return _jobCount-before;
}
bool HMAutomation::readValue(const Rule& r,float& value) const {
  HMGateway::NodeRecord n;
  if(!_gateway->getNodeById(r.source,n) || !n.paired || n.revoked || !n.lastSeen ||
     (uint32_t)(millis()-n.lastSeen)>=HMGateway::NODE_OFFLINE_MS) return false;
  if(r.trigger==0) {
    if(r.slot>=4 || !(n.ioEnabledMask&(1U<<r.slot)) || n.analogValues[r.slot]==0xffff) return false;
    value=n.analogValues[r.slot]; return true;
  }
  if(!n.i2cEnabled || !n.ahtValid ||
     (uint32_t)(millis()-n.sensorSeen)>=(uint32_t)(n.ahtInterval+45UL)*1000UL) return false;
  value=r.trigger==1?n.temperature10/10.0f:n.humidity10/10.0f;
  return true;
}
void HMAutomation::fire(uint8_t i) {
  const Rule& r=_config.rules[i]; Runtime& s=_runtime[i];
  s.sent=0; s.failed=0; s.pending=0;
  s.queueFull=!enqueue(r.id,r.groupTarget,r.target,r.output,r.on);
  s.lastRun=(uint32_t)time(nullptr); if(s.lastRun<1700000000UL) s.lastRun=0;
  ++s.runs;
}
void HMAutomation::poll() {
  if(!_storageOk || !_gateway) return;
  uint32_t now=millis();
  if(_jobCount && (uint32_t)(now-_lastSend)>=800UL) {
    Job job=_jobs[0];
    for(uint8_t j=1;j<_jobCount;++j) _jobs[j-1]=_jobs[j];
    --_jobCount; _lastSend=now;
    HMGateway::NodeRecord n;
    bool ok=_gateway->getNodeById(job.node,n) &&
      !(n.outputPendingMask&(1U<<job.output)) &&
      _gateway->setNodeOutput(job.node,job.output,job.on);
    if(job.rule) {
      int i=ruleIndex(job.rule);
      if(i>=0) { Runtime& s=_runtime[i]; if(s.pending) --s.pending; if(ok) ++s.sent; else ++s.failed; }
    }
  }
  if((uint32_t)(now-_lastPoll)<1000UL) return;
  _lastPoll=now;
  for(uint8_t i=0;i<MAX_RULES;++i) {
    const Rule& r=_config.rules[i]; Runtime& s=_runtime[i];
    if(!r.id || !r.enabled) continue;
    if(r.trigger==3) {
      time_t t=time(nullptr); struct tm local;
      if(t<1700000000 || !localtime_r(&t,&local)) continue;
      uint32_t day=(uint32_t)(local.tm_year*400+local.tm_yday+1);
      if(!s.initialized) {
        s.initialized=true;
        if(local.tm_hour*60+local.tm_min==r.minute) s.lastDay=day;
      }
      if((r.days&(1U<<((local.tm_wday+6)%7))) &&
         local.tm_hour*60+local.tm_min==r.minute && s.lastDay!=day) {
        s.lastDay=day; fire(i);
      }
      continue;
    }
    float value=0;
    if(!readValue(r,value)) { s.initialized=false; s.timing=false; continue; }
    bool active=r.above?value>=r.threshold:value<=r.threshold;
    bool reset=r.above?value<=r.threshold-r.hysteresis:value>=r.threshold+r.hysteresis;
    // Na herstart of verbindingsverlies eerst een geldige rusttoestand zien.
    if(!s.initialized) { s.initialized=true; s.latched=!reset || active; s.timing=false; continue; }
    if(s.latched) { if(reset && !active) s.latched=false; s.timing=false; continue; }
    if(!active) { s.timing=false; continue; }
    if(!s.timing) { s.timing=true; s.since=now; }
    if((uint32_t)(now-s.since)>=(uint32_t)r.holdSeconds*1000UL) {
      s.latched=true; s.timing=false; fire(i);
    }
  }
}
