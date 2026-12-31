#include "HM_Gateway.h"
#include <LoRa.h>
#include <HM_RadioConfig.h>
#include <stdio.h>
#include <string.h>
#include <esp_random.h>

bool HMGateway::begin(fs::FS& filesystem,const char* path) {
  _fs=&filesystem; _path=path; _climateHistory.begin(filesystem);
  _pairSearchActive=false; _pairSearchFound=false; _pairSearchUntil=0; _pendingCount=0;
  bool ok=loadRegistry(); _automation.begin(filesystem,*this); _thermostats.begin(filesystem,*this); return ok;
}
bool HMGateway::startPairSearch() {
  uint8_t kept=0;
  for(uint8_t i=0;i<_pendingCount;++i) if(_pending[i].approved) _pending[kept++]=_pending[i];
  _pendingCount=kept;
  _pairSearchFound=false; _pairSearchUntil=millis()+60000UL; _pairSearchActive=true;
  Serial.println(F("Pair zoeken gestart (maximaal 60 seconden)"));
  return true;
}
bool HMGateway::cancelPairSearch() {
  if(!pairSearchActive()) return false;
  _pairSearchActive=false;
  _pairSearchUntil=0;
  Serial.println(F("Pair zoeken geannuleerd"));
  return true;
}
bool HMGateway::pairSearchActive() const {
  return _pairSearchActive && (int32_t)(_pairSearchUntil-millis())>0;
}
uint8_t HMGateway::pairSearchRemainingSeconds() const {
  if(!pairSearchActive()) return 0;
  uint32_t remaining=_pairSearchUntil-millis();
  uint32_t seconds=(remaining+999UL)/1000UL;
  return seconds>60?60:(uint8_t)seconds;
}
size_t HMGateway::readClimateHistory(uint32_t id,uint32_t since,uint32_t until,HMClimateHistory::Point* out,size_t capacity) {
  int ri=findRecord(id);
  if(ri<0 || !_records[ri].paired || _records[ri].revoked) return 0;
  return _climateHistory.read(id,since,until,out,capacity);
}
int HMGateway::findRecord(uint32_t id) const { for(uint8_t i=0;i<_recordCount;++i) if(_records[i].nodeId==id) return i; return -1; }
int HMGateway::findPending(uint32_t id) const { for(uint8_t i=0;i<_pendingCount;++i) if(_pending[i].nodeId==id) return i; return -1; }
int HMGateway::freeAddress() const { for(int a=1;a<=254;++a) { bool used=false; for(uint8_t i=0;i<_recordCount;++i) if(_records[i].paired && !_records[i].revoked && _records[i].address==a) {used=true;break;} if(!used)return a; } return -1; }

bool HMGateway::loadRegistry() {
  _recordCount=0; if(!_fs)return false; if(!_fs->exists(_path))return saveRegistry();
  File f=_fs->open(_path,"r"); if(!f)return false;
  while(f.available()&&_recordCount<MAX_RECORDS) { String line=f.readStringUntil('\n'); line.trim(); if(!line.length())continue;
    unsigned long id=0,last=0; int addr=0,paired=0,revoked=0,rssi=0;
    if(sscanf(line.c_str(),"%lu,%d,%d,%d,%lu,%d",&id,&addr,&paired,&revoked,&last,&rssi)==6) {
      NodeRecord &r=_records[_recordCount++]; r.nodeId=id; r.address=addr; r.paired=paired!=0; r.revoked=revoked!=0; r.lastSeen=0; r.lastRssi=rssi;
      loadMeta(r);
      if(loadNodeConfig(r) && r.paired && !r.revoked)
        for(uint8_t slot=0;slot<9;++slot) queueConfig(r,slot);
    }
  }
  f.close(); return true;
}
bool HMGateway::saveRegistry() {
  if(!_fs)return false; File f=_fs->open(_path,"w"); if(!f)return false;
  for(uint8_t i=0;i<_recordCount;++i) { const NodeRecord&r=_records[i]; f.printf("%lu,%u,%u,%u,%lu,%d\n",(unsigned long)r.nodeId,r.address,r.paired?1:0,r.revoked?1:0,(unsigned long)r.lastSeen,r.lastRssi); }
  f.close(); return true;
}
static void configPath(char* out,size_t cap,uint32_t id) { snprintf(out,cap,"/hm_%08lX.cfg",(unsigned long)id); }
static void metaPath(char* out,size_t cap,uint32_t id) { snprintf(out,cap,"/hm_%08lX.meta",(unsigned long)id); }
bool HMGateway::loadMeta(NodeRecord& r) {
  if(!_fs)return false; char path[24]; metaPath(path,sizeof(path),r.nodeId);
  File f=_fs->open(path,"r"); if(!f)return false;
  String name=f.readStringUntil('\n'); name.trim(); name.toCharArray(r.name,sizeof(r.name));
  for(uint8_t i=0;i<4;++i) {
    String line=f.readStringUntil('\n'); int mode=0,ms=1000;
    if(sscanf(line.c_str(),"%d,%d",&mode,&ms)==2 && ms>=100 && ms<=60000) {
      if(mode)r.momentaryMask|=1U<<i; r.pulseMs[i]=(uint16_t)ms;
    }
  }
  if(f.available()) {
    String line=f.readStringUntil('\n'); unsigned int seconds=0;
    if(sscanf(line.c_str(),"aht,%u",&seconds)==1 && seconds<=Hermesh::AHT_INTERVAL_MAX &&
       Hermesh::validAhtInterval((uint16_t)seconds)) r.ahtInterval=(uint16_t)seconds;
  }
  while(f.available() && r.sensorNameCount<10) {
    String line=f.readStringUntil('\n'); line.trim();
    if(!line.startsWith("sensor,")) continue;
    int separator=line.indexOf(',',7);
    if(separator<0) continue;
    String rawAddress=line.substring(7,separator);
    char* end=nullptr; unsigned long address=strtoul(rawAddress.c_str(),&end,10);
    String name=line.substring(separator+1);
    if(!rawAddress.length() || *end || address<0x08 || address>0x77 || !name.length() || name.length()>24) continue;
    bool duplicate=false;
    for(uint8_t i=0;i<r.sensorNameCount;++i) if(r.sensorNames[i].address==address) duplicate=true;
    if(duplicate) continue;
    auto& sensor=r.sensorNames[r.sensorNameCount++];
    sensor.address=(uint8_t)address; name.toCharArray(sensor.name,sizeof(sensor.name));
  }
  f.close(); return true;
}
bool HMGateway::saveMeta(const NodeRecord& r) {
  if(!_fs)return false; char path[24]; metaPath(path,sizeof(path),r.nodeId);
  File f=_fs->open(path,"w"); if(!f)return false;
  f.println(r.name);
  for(uint8_t i=0;i<4;++i)f.printf("%u,%u\n",(r.momentaryMask>>i)&1U,r.pulseMs[i]);
  f.printf("aht,%u\n",r.ahtInterval);
  for(uint8_t i=0;i<r.sensorNameCount;++i)
    f.printf("sensor,%u,%s\n",r.sensorNames[i].address,r.sensorNames[i].name);
  f.close(); return true;
}
bool HMGateway::setName(uint32_t id,const String& name) {
  int ri=findRecord(id); if(ri<0||!_records[ri].paired||_records[ri].revoked)return false;
  String clean=name; clean.trim(); clean.replace("\n"," "); clean.replace("\r"," ");
  if(clean.length()>24)return false;
  NodeRecord& r=_records[ri]; char old[25]; memcpy(old,r.name,sizeof(old));
  clean.toCharArray(r.name,sizeof(r.name)); if(saveMeta(r))return true;
  memcpy(r.name,old,sizeof(old)); return false;
}
bool HMGateway::setOutputMode(uint32_t id,uint8_t index,bool momentary,uint16_t duration) {
  if(momentary && _thermostats.owns(id,index)) return false;
  int ri=findRecord(id); if(ri<0||index>=4||duration<100||duration>60000||!_records[ri].paired||_records[ri].revoked)return false;
  if(_records[ri].outputPendingMask&(1U<<index))return false;
  if(momentary&&!_records[ri].supportsPulse)return false;
  NodeRecord& r=_records[ri]; uint8_t old=r.momentaryMask; uint16_t oldMs=r.pulseMs[index];
  if(momentary)r.momentaryMask|=1U<<index; else r.momentaryMask&=(uint8_t)~(1U<<index);
  r.pulseMs[index]=duration; if(saveMeta(r))return true;
  r.momentaryMask=old; r.pulseMs[index]=oldMs; return false;
}
bool HMGateway::setAhtInterval(uint32_t id,uint16_t seconds) {
  int ri=findRecord(id);
  if(ri<0 || !_records[ri].paired || _records[ri].revoked || !_records[ri].supportsAhtInterval ||
     !Hermesh::validAhtInterval(seconds)) return false;
  NodeRecord& r=_records[ri]; uint16_t old=r.ahtInterval;
  r.ahtInterval=seconds;
  if(!saveMeta(r)) { r.ahtInterval=old; return false; }
  if(old!=seconds) r.lastClimateBucket=0;
  queueConfig(r,Hermesh::AHT_INTERVAL_SLOT); return true;
}
bool HMGateway::setSensorName(uint32_t id,uint8_t address,const String& name) {
  int ri=findRecord(id);
  if(ri<0 || !_records[ri].paired || _records[ri].revoked || address<0x08 || address>0x77) return false;
  NodeRecord& r=_records[ri];
  String clean=name; clean.trim(); clean.replace(","," "); clean.replace("\n"," "); clean.replace("\r"," ");
  if(clean.length()>24) return false;
  int existing=-1;
  for(uint8_t i=0;i<r.sensorNameCount;++i)
    if(r.sensorNames[i].address==address) {existing=i;break;}
  if(existing<0 && !clean.length()) return true;
  if(existing<0) {
    bool detected=false;
    for(uint8_t i=0;i<r.i2cCount;++i) if(r.i2cAddresses[i]==address) detected=true;
    if(!detected || r.sensorNameCount>=10) return false;
  }
  NodeRecord::SensorName previous[10];
  memcpy(previous,r.sensorNames,sizeof(previous)); uint8_t previousCount=r.sensorNameCount;
  if(!clean.length()) {
    for(uint8_t i=(uint8_t)existing;i+1<r.sensorNameCount;++i) r.sensorNames[i]=r.sensorNames[i+1];
    r.sensorNames[--r.sensorNameCount]=NodeRecord::SensorName();
  } else {
    if(existing<0) existing=r.sensorNameCount++;
    r.sensorNames[existing].address=address;
    clean.toCharArray(r.sensorNames[existing].name,sizeof(r.sensorNames[existing].name));
  }
  if(saveMeta(r)) return true;
  memcpy(r.sensorNames,previous,sizeof(previous)); r.sensorNameCount=previousCount;
  return false;
}
bool HMGateway::loadNodeConfig(NodeRecord& r) {
  if(!_fs)return false; char path[24]; configPath(path,sizeof(path),r.nodeId); File f=_fs->open(path,"r");
  if(!f) { r.configKnown=false; const char* defaults[8]={"A0","A1","A2","A3","D4","D7","D5","D6"}; for(uint8_t i=0;i<8;++i)strncpy(r.ioNames[i],defaults[i],12); return false; }
  String line=f.readStringUntil('\n'); f.close(); int mask=0,i2c=0; if(sscanf(line.c_str(),"%d,%d",&mask,&i2c)<2)return false; r.ioEnabledMask=(uint8_t)mask; r.i2cEnabled=i2c!=0; r.configKnown=true;
  int pos=line.indexOf(','); pos=line.indexOf(',',pos+1);
  for(uint8_t i=0;i<8;++i) { int end=line.indexOf(',',pos+1); if(end<0)end=line.length(); String name=line.substring(pos+1,end); name.trim(); strncpy(r.ioNames[i],name.c_str(),12); r.ioNames[i][12]=0; pos=end; }
  if(pos<(int)line.length()) r.favoriteMask=(uint8_t)line.substring(pos+1).toInt();
  return true;
}
bool HMGateway::saveNodeConfig(const NodeRecord& r) {
  if(!_fs)return false; char path[24]; configPath(path,sizeof(path),r.nodeId); File f=_fs->open(path,"w"); if(!f)return false;
  f.printf("%u,%u",r.ioEnabledMask,r.i2cEnabled?1:0); for(uint8_t i=0;i<8;++i) { f.print(','); f.print(r.ioNames[i]); } f.printf(",%u\n",r.favoriteMask); f.close(); return true;
}
bool HMGateway::sendFrame(const Hermesh::Frame& frame) {
  int ri=findRecord(frame.nodeId);if(ri<0)return false;
  uint8_t raw[HMSecure::WIRE_MAX];size_t n=0;
  return HMSecure::seal(_sessions[ri],frame,raw,sizeof(raw),n) && HMRadio::sendPacket(raw,n);
}
bool HMGateway::sendPlain(const Hermesh::Frame& frame) {
  uint8_t raw[Hermesh::MAX_PACKET_SIZE]; size_t n=0;
  if(!Hermesh::encode(frame,raw,sizeof(raw),n))return false;
  return HMRadio::sendPacket(raw,n);
}
static void keyPath(char* path,size_t size,uint32_t id) {
  snprintf(path,size,"/hm_sec_%08lX.key",(unsigned long)id);
}
bool HMGateway::loadKey(uint32_t id,uint8_t key[32]) {
  if(!_fs)return false;char path[28];keyPath(path,sizeof(path),id);
  File f=_fs->open(path,"r");if(!f)return false;
  bool ok=f.size()==32 && f.read(key,32)==32;f.close();return ok;
}
bool HMGateway::provisionKey(uint32_t id,const uint8_t key[32]) {
  if(!_fs || !id)return false;
  char path[28],tmp[28];keyPath(path,sizeof(path),id);
  snprintf(tmp,sizeof(tmp),"/hm_key.tmp");
  File f=_fs->open(tmp,"w");if(!f)return false;
  bool ok=f.write(key,32)==32;f.flush();f.close();
  if(!ok)return false;
  // Vervang alleen nadat het volledige tijdelijke bestand is geschreven.
  if(_fs->exists(path) && !_fs->remove(path))return false;
  if(!_fs->rename(tmp,path))return false;
  int ri=findRecord(id);if(ri>=0){_sessions[ri].clear();_challengePending[ri]=false;}
  return true;
}
void HMGateway::receiveHello(const Hermesh::Frame& f,int rssi) {
  if(f.type!=Hermesh::MessageType::PAIR_REQUEST || !f.nodeId)return;
  if(f.length==0) { receivePlainPairRequest(f,rssi); return; }
  uint8_t key[32];if(!loadKey(f.nodeId,key)){Serial.print(F("Secure HELLO: sleutel ontbreekt voor "));Serial.println(f.nodeId,HEX);return;}
  if(!HMSecure::verifyHello(f,key,8)){Serial.println(F("Secure HELLO: MAC ongeldig"));memset(key,0,sizeof(key));return;}
  Serial.println(F("Secure HELLO geverifieerd"));
  int ri=findRecord(f.nodeId);
  if(ri<0 || (!_records[ri].paired && !_records[ri].revoked)) {
    if(!pairSearchActive()) { memset(key,0,sizeof(key)); return; }
    int pi=findPending(f.nodeId);
    if(pi>=0 && _pending[pi].rejected) { memset(key,0,sizeof(key)); return; }
    if(pi<0 && _pendingCount<MAX_PENDING){pi=_pendingCount++;_pending[pi]=Pending();_pending[pi].nodeId=f.nodeId;}
    if(pi>=0){_pending[pi].rssi=rssi;_pending[pi].keyless=false;_pairSearchFound=true;}
    if(_pairCb)_pairCb(f.nodeId,rssi);
    memset(key,0,sizeof(key));return;
  }
  NodeRecord& r=_records[ri];
  if(!_challengePending[ri] || memcmp(_challenges[ri],f.payload,8)) {
    memcpy(_challenges[ri],f.payload,8);esp_fill_random(_challenges[ri]+8,8);
    _challengePending[ri]=true;
  }
  Hermesh::Frame reply;reply.type=Hermesh::MessageType::PAIR_ACCEPT;
  reply.nodeId=f.nodeId;reply.address=r.address;memcpy(reply.payload,_challenges[ri],16);
  HMSecure::signHello(reply,key,16);
  // Geef de node tijd om na zijn zendpakket naar ontvangst terug te schakelen.
  delay(100);
  Serial.println(sendPlain(reply)?F("Secure challenge verzonden"):F("Secure challenge verzenden mislukt"));
  memset(key,0,sizeof(key));
}
void HMGateway::receivePlainPairRequest(const Hermesh::Frame& f,int rssi) {
  if(f.length || !f.nodeId) return;
  int pi=findPending(f.nodeId);
  if(pi>=0) {
    Pending& p=_pending[pi];
    if(p.rejected) return;
    p.rssi=rssi; _pairSearchFound=true;
    if(p.approved && (pairSearchActive() || (int32_t)(p.bootstrapUntil-millis())>0)) sendProvisioningKey(f.nodeId);
    return;
  }
  if(!pairSearchActive()) return;
  int ri=findRecord(f.nodeId);
  if(ri>=0) {
    if(_records[ri].paired && !_records[ri].revoked && _pendingCount<MAX_PENDING) {
      pi=_pendingCount++; _pending[pi]=Pending(); _pending[pi].nodeId=f.nodeId;
      _pending[pi].rssi=rssi; _pending[pi].keyless=true; _pending[pi].approved=true;
      _pending[pi].bootstrapUntil=millis()+15000UL; _pairSearchFound=true; sendProvisioningKey(f.nodeId);
    }
    return;
  }
  if(_pendingCount>=MAX_PENDING) return;
  pi=_pendingCount++; _pending[pi]=Pending(); _pending[pi].nodeId=f.nodeId;
  _pending[pi].rssi=rssi; _pending[pi].keyless=true; _pairSearchFound=true;
  Serial.print(F("Pairverzoek zonder vooraf ingestelde sleutel: "));Serial.println(f.nodeId,HEX);
  if(_pairCb) _pairCb(f.nodeId,rssi);
}
bool HMGateway::sendProvisioningKey(uint32_t id) {
  int ri=findRecord(id); if(ri<0 || !_records[ri].paired || _records[ri].revoked) return false;
  uint8_t key[32]; if(!loadKey(id,key)) return false;
  Hermesh::Frame reply; reply.type=Hermesh::MessageType::PAIR_ACCEPT;
  reply.nodeId=id; reply.address=_records[ri].address; reply.length=sizeof(key);
  memcpy(reply.payload,key,sizeof(key)); memset(key,0,sizeof(key));
  delay(100); // Laat de node na het pairverzoek terugschakelen naar ontvangst.
  bool sent=sendPlain(reply);
  Serial.println(sent?F("Nieuwe node-sleutel verzonden"):F("Nieuwe node-sleutel verzenden mislukt"));
  return sent;
}
void HMGateway::completePairing(uint32_t id) {
  int pi=findPending(id); if(pi<0) return;
  for(uint8_t i=(uint8_t)pi;i+1<_pendingCount;++i) _pending[i]=_pending[i+1];
  --_pendingCount;
}
void HMGateway::receiveSecure(const uint8_t* raw,size_t n,int rssi) {
  if(n<3)return;
  if(raw[2]==Hermesh::VERSION) {
    Hermesh::Frame f;if(Hermesh::decode(raw,n,f))receiveHello(f,rssi);return;
  }
  if(raw[2]!=4 || n<32)return;
  if(raw[3]==HMSecure::READY) {Serial.print(F("Secure READY ontvangen, bytes="));Serial.println(n);}
  uint32_t id=(uint32_t)raw[4]|((uint32_t)raw[5]<<8)|((uint32_t)raw[6]<<16)|((uint32_t)raw[7]<<24);
  int ri=findRecord(id);if(ri<0)return;
  Hermesh::Frame f;bool accepted=HMSecure::open(_sessions[ri],raw,n,f);
  if(!accepted && _challengePending[ri] && raw[3]==HMSecure::READY) {
    uint8_t key[32];if(!loadKey(id,key))return;
    HMSecure::Session candidate;HMSecure::derive(candidate,key,id,_challenges[ri],false);memset(key,0,sizeof(key));
    if(HMSecure::open(candidate,raw,n,f) && (uint8_t)f.type==HMSecure::READY && f.address==_records[ri].address) {
      _sessions[ri]=candidate;candidate.clear();_challengePending[ri]=false;accepted=true;
      Serial.print(F("Beveiligde radiosessie: "));Serial.println(id,HEX);
    } else {candidate.clear();Serial.println(F("Secure READY: verificatie mislukt"));}
  }
  if(!accepted || f.nodeId!=id)return;
  if((uint8_t)f.type==HMSecure::READY) {
    if(f.address!=_records[ri].address)return;
    _records[ri].lastSeen=millis();_records[ri].lastRssi=rssi;
    completePairing(id);
    Hermesh::Frame ack;ack.type=(Hermesh::MessageType)HMSecure::READY_ACK;
    ack.nodeId=id;ack.address=_records[ri].address;sendFrame(ack);
    if(_records[ri].revoked) {
      Hermesh::Frame rv;rv.type=Hermesh::MessageType::PAIR_REVOKE;rv.nodeId=id;sendFrame(rv);
    } else {
      for(uint8_t slot=0;slot<9;slot++)queueConfig(_records[ri],slot);
    }
    return;
  }
  if((uint8_t)f.type==HMSecure::READY_ACK || (uint8_t)f.type==0)return;
  handleFrame(f,rssi);
}
void HMGateway::queueConfig(NodeRecord& r,uint8_t slot) {
  uint16_t bit=(uint16_t)1U<<slot;
  r.configPendingMask|=bit; r.configFailedMask&=~bit;
  r.configAttempts[slot]=0; r.lastConfigTx[slot]=0;
}
bool HMGateway::sendConfig(NodeRecord& r,uint8_t slot) {
  Hermesh::Frame c; c.type=Hermesh::MessageType::CONFIG_SET; c.nodeId=r.nodeId; c.address=r.address; c.sequence=++_sequence;
  c.payload[0]=slot;
  if(slot==Hermesh::I2C_SCAN_SLOT) {
    c.payload[1]=1; c.length=2; return sendFrame(c);
  }
  if(slot==Hermesh::AHT_INTERVAL_SLOT) {
    c.payload[1]=(uint8_t)r.ahtInterval; c.payload[2]=(uint8_t)(r.ahtInterval>>8); c.length=3;
    return sendFrame(c);
  }
  c.payload[1]=slot==8?(r.i2cEnabled?1:0):((r.ioEnabledMask&(1U<<slot))?1:0);
  c.length=2;
  if(slot<8) { String name=r.ioNames[slot]; if(name.length()>12)name.remove(12); c.payload[2]=name.length(); for(uint8_t i=0;i<name.length();++i)c.payload[3+i]=name[i]; c.length=3+name.length(); }
  return sendFrame(c);
}
void HMGateway::removeRecord(uint8_t index) {
  if(index>=_recordCount)return; char path[24]; configPath(path,sizeof(path),_records[index].nodeId); if(_fs&&_fs->exists(path))_fs->remove(path);
  metaPath(path,sizeof(path),_records[index].nodeId); if(_fs&&_fs->exists(path))_fs->remove(path);
  keyPath(path,sizeof(path),_records[index].nodeId);if(_fs&&_fs->exists(path))_fs->remove(path);
  for(uint8_t i=index;i+1<_recordCount;++i) {
    _records[i]=_records[i+1];_lastRevokeTx[i]=_lastRevokeTx[i+1];
    _sessions[i]=_sessions[i+1];memcpy(_challenges[i],_challenges[i+1],16);
    _challengePending[i]=_challengePending[i+1];
  }
  --_recordCount;_sessions[_recordCount].clear();_challengePending[_recordCount]=false;saveRegistry();
}
void HMGateway::handleFrame(const Hermesh::Frame& f,int rssi) {
  int ri=findRecord(f.nodeId);
  if(ri>=0) {
    NodeRecord &r=_records[ri]; r.lastSeen=millis(); r.lastRssi=rssi;
    if(r.revoked) {
      if(f.type==Hermesh::MessageType::PAIR_REVOKE_ACK) { removeRecord((uint8_t)ri); return; }
      Hermesh::Frame rv; rv.type=Hermesh::MessageType::PAIR_REVOKE; rv.nodeId=f.nodeId; rv.address=0; rv.sequence=++_sequence; sendFrame(rv); _lastRevokeTx[ri]=millis(); saveRegistry(); return;
    }
    if(r.paired && f.type==Hermesh::MessageType::PING) {
      Hermesh::Frame ack;ack.type=Hermesh::MessageType::ACK;ack.nodeId=f.nodeId;
      ack.address=r.address;ack.sequence=f.sequence;sendFrame(ack);
    }
    if(r.paired && f.type==Hermesh::MessageType::PAIR_REQUEST) { Hermesh::Frame a; a.type=Hermesh::MessageType::PAIR_ACCEPT; a.nodeId=f.nodeId; a.length=1; a.payload[0]=r.address; a.sequence=++_sequence; sendFrame(a); }
    if(r.paired && r.configKnown && f.type==Hermesh::MessageType::PAIR_CONFIRM) {
      for(uint8_t slot=0;slot<9;++slot) queueConfig(r,slot);
      if(r.supportsAhtInterval) queueConfig(r,Hermesh::AHT_INTERVAL_SLOT);
    }
    if(r.paired && f.type==Hermesh::MessageType::DATA) { Hermesh::Frame a; a.type=Hermesh::MessageType::ACK; a.nodeId=f.nodeId; a.address=r.address; a.sequence=f.sequence; sendFrame(a); if(!r.hasSequence||r.lastSequence!=f.sequence) { if(_dataCb)_dataCb(f.nodeId,f.payload,f.length,rssi); r.lastSequence=f.sequence; r.hasSequence=true; } }
    if(r.paired && f.type==Hermesh::MessageType::CAPABILITIES && f.length>=1) {
      bool intervalSupported=f.length>=5 && f.payload[4]==1;
      if(intervalSupported && !r.supportsAhtInterval) queueConfig(r,Hermesh::AHT_INTERVAL_SLOT);
      r.supportsAhtInterval=intervalSupported;
      r.supportsI2cScan=f.length>=6 && f.payload[5]==1;
      if(!r.supportsI2cScan && (r.configPendingMask&(1U<<Hermesh::I2C_SCAN_SLOT))) {
        r.configPendingMask&=~(1U<<Hermesh::I2C_SCAN_SLOT); r.i2cScanState=3;
      }
      if(!intervalSupported) {
        r.configPendingMask&=~(1U<<Hermesh::AHT_INTERVAL_SLOT);
        r.configFailedMask&=~(1U<<Hermesh::AHT_INTERVAL_SLOT);
      }
      r.outputMask=f.length>=2?f.payload[1]:f.payload[0]; r.supportsPulse=f.length>=4 && f.payload[2]==1;
      r.outputStateMask &= r.outputMask; r.outputKnownMask &= r.outputMask; r.outputPendingMask &= r.outputMask;
      if(f.length>=4 && f.payload[2]==1) { r.outputStateMask=f.payload[3]&r.outputMask; r.outputKnownMask=r.outputMask; }
    }
    if(r.paired && f.type==Hermesh::MessageType::CONFIG_REPORT && f.length>=2) {
      uint8_t slot=f.payload[0]; bool en=f.payload[1]!=0;
      if(slot==Hermesh::I2C_SCAN_SLOT) {
        uint16_t bit=(uint16_t)1U<<slot;
        if(r.configPendingMask&bit) {
          r.configPendingMask&=~bit; r.configFailedMask&=~bit;
          r.i2cScanState=en?2:3; r.i2cScanStarted=millis();
        }
        return;
      }
      if(slot==Hermesh::AHT_INTERVAL_SLOT) {
        uint16_t mask=(uint16_t)1U<<slot;
        if(f.length>=3 && ((uint16_t)f.payload[1]|((uint16_t)f.payload[2]<<8))==r.ahtInterval) {
          r.configPendingMask&=~mask; r.configFailedMask&=~mask;
        }
        return;
      }
      if(slot>8) return;
      uint16_t bit=(uint16_t)1U<<slot;
      if((r.configPendingMask|r.configFailedMask)&bit) {
        bool matches=en==(slot==8?r.i2cEnabled:((r.ioEnabledMask&(1U<<slot))!=0));
        if(slot<8) { uint8_t len=f.length>=3?f.payload[2]:255; matches=matches&&len<=12&&f.length>=3+len&&strlen(r.ioNames[slot])==len&&memcmp(r.ioNames[slot],f.payload+3,len)==0; }
        if(matches) { r.configPendingMask&=~bit; r.configFailedMask&=~bit; }
      } else {
        if(slot==8) r.i2cEnabled=en;
        else { if(en)r.ioEnabledMask|=(1U<<slot); else r.ioEnabledMask&=(uint8_t)~(1U<<slot); if(f.length>=3) { uint8_t len=f.payload[2]; if(len>12)len=12; if((uint8_t)(3+len)<=f.length) { memset(r.ioNames[slot],0,13); memcpy(r.ioNames[slot],f.payload+3,len); } } }
      }
    }
    if(r.paired && f.type==Hermesh::MessageType::TELEMETRY && f.length>=11) {
      for(uint8_t i=0;i<4;++i) r.analogValues[i]=(uint16_t)f.payload[1+i*2]|((uint16_t)f.payload[2+i*2]<<8);
      r.i2cCount=f.payload[10]; if(r.i2cCount>10)r.i2cCount=10; for(uint8_t i=0;i<r.i2cCount && (11+i)<f.length;++i)r.i2cAddresses[i]=f.payload[11+i];
      r.i2cDiagnostics=f.length>=22; if(r.i2cDiagnostics)r.i2cFlags=f.payload[21];
      if(r.i2cScanState==2 && r.i2cDiagnostics && !(r.i2cFlags&16) && (r.i2cFlags&15)) {
        r.i2cScanState=(r.i2cFlags&14)?3:4;
      }
      r.ahtSupported=f.length>=27;
      if(r.ahtSupported) {
        int16_t t=(int16_t)((uint16_t)f.payload[23]|((uint16_t)f.payload[24]<<8));
        uint16_t h=(uint16_t)f.payload[25]|((uint16_t)f.payload[26]<<8);
        r.ahtValid=f.payload[22]==1 && t>=-400 && t<=850 && h<=1000;
        if(r.ahtValid) {
          r.temperature10=t; r.humidity10=h;
          uint32_t now=millis(); bool newSample=true;
          uint16_t sampleAge=0;
          if(f.length>=31) {
            uint16_t sample=(uint16_t)f.payload[27]|((uint16_t)f.payload[28]<<8);
            uint16_t age=(uint16_t)f.payload[29]|((uint16_t)f.payload[30]<<8);
            sampleAge=age;
            newSample=!r.ahtSampleSeen || sample!=r.ahtSample;
            r.ahtSample=sample; r.ahtSampleSeen=true;
            r.sensorSeen=now-(uint32_t)age*1000UL;
            if(age>(uint32_t)r.ahtInterval+30UL) newSample=false;
          } else r.sensorSeen=now;
          if(newSample) _climateHistory.record(r.nodeId,t,h,r.ahtInterval,r.lastClimateBucket,sampleAge);
        }
      } else r.ahtValid=false;
    }
    if(r.paired && f.type==Hermesh::MessageType::OUTPUT_STATUS && f.address==r.address && f.length>=2) {
      uint8_t idx=f.payload[0]; if(idx<4 && (r.outputMask&(1U<<idx)) && f.payload[1]<=1) { uint8_t bit=1U<<idx;
        if((r.outputPendingMask&bit) && f.sequence!=r.outputSequence[idx]) return;
        if(f.payload[1])r.outputStateMask|=bit; else r.outputStateMask&=(uint8_t)~bit; r.outputKnownMask|=bit;
        if(f.sequence==r.outputSequence[idx] && r.outputSequence[idx]) {
          r.outputPendingMask&=(uint8_t)~bit; r.outputFailedMask&=(uint8_t)~bit;
          r.outputConfirmedMask|=bit; r.outputRetryCount[idx]=0;
        }
      }
    }
    return;
  }
  if(f.type==Hermesh::MessageType::PAIR_REQUEST && pairSearchActive()) {
    int pi=findPending(f.nodeId);
    if(pi>=0 && _pending[pi].rejected) return;
    if(pi<0 && _pendingCount<MAX_PENDING) { pi=_pendingCount++; _pending[pi]=Pending(); _pending[pi].nodeId=f.nodeId; }
    if(pi>=0) { _pending[pi].rssi=rssi; _pending[pi].keyless=false; _pairSearchFound=true; if(_pairCb)_pairCb(f.nodeId,rssi); }
  }
}
void HMGateway::poll() {
  uint8_t raw[HMSecure::WIRE_MAX];int size=HMRadio::receivePacket(raw,sizeof(raw));
  if(size>0)receiveSecure(raw,size,LoRa.packetRssi());
  uint32_t now=millis();
  if(_pairSearchActive && (int32_t)(_pairSearchUntil-now)<=0) {
    _pairSearchActive=false;
    Serial.println(_pairSearchFound?F("Pair zoeken verlopen; verzoeken gevonden"):F("Pair zoeken verlopen; geen node gevonden"));
  }
  if(now-_lastConfigSend>=750UL) {
    for(uint8_t i=0;i<_recordCount;++i) {
      uint8_t ri=(_configCursor+i)%_recordCount;
      NodeRecord& r=_records[ri]; if(!r.paired||r.revoked||!r.lastSeen||now-r.lastSeen>=NODE_OFFLINE_MS)continue;
      bool sent=false;
      for(uint8_t slot=0;slot<=Hermesh::I2C_SCAN_SLOT;++slot) {
        uint16_t bit=(uint16_t)1U<<slot;
        if(!(r.configPendingMask&bit)||(r.configAttempts[slot]&&now-r.lastConfigTx[slot]<4000UL))continue;
        if(r.configAttempts[slot]>=5) {
          r.configPendingMask&=~bit; r.configFailedMask|=bit;
          if(slot==Hermesh::I2C_SCAN_SLOT) r.i2cScanState=3;
          continue;
        }
        ++r.configAttempts[slot]; r.lastConfigTx[slot]=now; sendConfig(r,slot); _lastConfigSend=millis(); _configCursor=(ri+1)%_recordCount; sent=true; break;
      }
      if(sent)break;
    }
  }
  for(uint8_t i=0;i<_recordCount;++i) {
    NodeRecord &r=_records[i];
    if((r.i2cScanState==1 || r.i2cScanState==2) && now-r.i2cScanStarted>=60000UL) {
      r.i2cScanState=3; r.configPendingMask&=~(1U<<Hermesh::I2C_SCAN_SLOT);
    }
    if(r.paired && !r.revoked) for(uint8_t o=0;o<4;++o) {
      uint8_t bit=(uint8_t)(1U<<o);
      if((r.outputPendingMask&bit) && now-r.lastOutputCommand[o]>=1500UL) {
        if(r.outputRetryCount[o]<3) {
          if(sendOutput(r,o,(r.outputDesiredMask&bit)!=0,r.outputSequence[o])) { ++r.outputRetryCount[o]; r.lastOutputCommand[o]=now; }
        } else { r.outputPendingMask&=(uint8_t)~bit; r.outputConfirmedMask&=(uint8_t)~bit; r.outputFailedMask|=bit; }
      }
    }
  }
  for(uint8_t i=0;i<_recordCount;++i) if(_records[i].revoked && now-_lastRevokeTx[i]>=3000UL) { Hermesh::Frame rv;rv.type=Hermesh::MessageType::PAIR_REVOKE;rv.nodeId=_records[i].nodeId;rv.address=0;rv.sequence=++_sequence;sendFrame(rv);_lastRevokeTx[i]=now; }
  _automation.poll();
  _thermostats.poll();
}
bool HMGateway::approvePairing(uint32_t id) {
  int pi=findPending(id);if(pi<0 || _pending[pi].rejected)return false;
  if(_pending[pi].approved) { _pending[pi].bootstrapUntil=millis()+15000UL; return sendProvisioningKey(id); }
  if(_pending[pi].keyless) {
    if(findRecord(id)>=0 || _recordCount>=MAX_RECORDS) return false;
    int addr=freeAddress(); if(addr<1) return false;
    uint8_t key[32]; esp_fill_random(key,sizeof(key));
    if(!provisionKey(id,key)) { memset(key,0,sizeof(key)); return false; }
    NodeRecord record; record.nodeId=id; record.address=(uint8_t)addr; record.paired=true;
    loadNodeConfig(record); loadMeta(record);
    record.ioEnabledMask=0;
    record.configKnown=true;
    uint8_t index=_recordCount++; _records[index]=record;
    if(!saveNodeConfig(_records[index]) || !saveMeta(_records[index]) || !saveRegistry()) {
      char path[28]; keyPath(path,sizeof(path),id); if(_fs && _fs->exists(path)) _fs->remove(path);
      char config[24]; configPath(config,sizeof(config),id); if(_fs && _fs->exists(config)) _fs->remove(config);
      char meta[24]; metaPath(meta,sizeof(meta),id); if(_fs && _fs->exists(meta)) _fs->remove(meta);
      --_recordCount; _records[_recordCount]=NodeRecord(); saveRegistry(); memset(key,0,sizeof(key)); return false;
    }
    memset(key,0,sizeof(key)); _pending[pi].approved=true; _pending[pi].bootstrapUntil=millis()+15000UL;
    sendProvisioningKey(id);
    Serial.print(F("Pairing goedgekeurd; node krijgt een nieuwe sleutel: "));Serial.println(id,HEX);
    return true;
  }
  int ri=findRecord(id);if(ri<0){if(_recordCount>=MAX_RECORDS)return false;ri=_recordCount++;_records[ri]=NodeRecord();_records[ri].nodeId=id;loadNodeConfig(_records[ri]);_records[ri].ioEnabledMask=0;}
  int addr=freeAddress();if(addr<1)return false;NodeRecord&r=_records[ri];r.address=addr;r.paired=true;r.revoked=false;r.ioEnabledMask=0;
  if(!saveRegistry()||!saveNodeConfig(r))return false;
  r.configKnown=true;
  completePairing(id);
  // De volgende ondertekende aanvraag ontvangt een geauthenticeerde challenge.
  return true;
}
bool HMGateway::rejectPairing(uint32_t id) { int pi=findPending(id);if(pi<0 || _pending[pi].approved)return false;_pending[pi].rejected=true;return true; }
bool HMGateway::revokeNode(uint32_t id) { int ri=findRecord(id);if(ri<0||!_records[ri].paired||_records[ri].revoked)return false;_records[ri].revoked=true;_records[ri].paired=false;_lastRevokeTx[ri]=0;if(!saveRegistry())return false;Hermesh::Frame rv;rv.type=Hermesh::MessageType::PAIR_REVOKE;rv.nodeId=id;rv.sequence=++_sequence;sendFrame(rv);return true; }
bool HMGateway::forgetRevokedNode(uint32_t id) {
  int ri=findRecord(id);
  if(ri<0 || !_records[ri].revoked)return false;
  removeRecord((uint8_t)ri);
  return findRecord(id)<0;
}
bool HMGateway::configureIO(uint32_t id,uint8_t slot,bool enabled,const String& name) {
  int ri=findRecord(id);if(ri<0||!_records[ri].paired||_records[ri].revoked||slot>=8)return false;NodeRecord&r=_records[ri];String clean=name;clean.trim();clean.replace(",","_");clean.replace("\n"," ");clean.replace("\r"," ");if(clean.length()>12)clean.remove(12);if(!clean.length())clean=String(slot<4?"A":"D")+String(slot<4?slot:(slot==4?4:slot==5?7:slot==6?5:6));
  if(enabled)r.ioEnabledMask|=1U<<slot;else r.ioEnabledMask&=(uint8_t)~(1U<<slot);strncpy(r.ioNames[slot],clean.c_str(),12);r.ioNames[slot][12]=0;
  if(!saveNodeConfig(r))return false; r.configKnown=true; queueConfig(r,slot); return true;
}
bool HMGateway::configureI2C(uint32_t id,bool enabled) {
  int ri=findRecord(id); if(ri<0||!_records[ri].paired||_records[ri].revoked)return false;
  NodeRecord& r=_records[ri]; bool old=r.i2cEnabled; r.i2cEnabled=enabled;
  if(!saveNodeConfig(r)) { r.i2cEnabled=old; return false; }
  if(!enabled) { r.i2cScanState=0; r.configPendingMask&=~(1U<<Hermesh::I2C_SCAN_SLOT); }
  r.configKnown=true; queueConfig(r,8); return true;
}
bool HMGateway::scanI2C(uint32_t id) {
  int ri=findRecord(id); if(ri<0) return false;
  NodeRecord& r=_records[ri];
  if(!r.paired || r.revoked || !r.i2cEnabled || !r.supportsI2cScan || !r.lastSeen ||
     millis()-r.lastSeen>=NODE_OFFLINE_MS || r.i2cScanState==1 || r.i2cScanState==2 ||
     (r.configPendingMask&(1U<<8))) return false;
  r.i2cScanState=1; r.i2cScanStarted=millis(); queueConfig(r,Hermesh::I2C_SCAN_SLOT); return true;
}
bool HMGateway::setFavorite(uint32_t id,uint8_t slot,bool favorite) {
  int ri=findRecord(id); if(ri<0||slot>=8||!_records[ri].paired||_records[ri].revoked)return false;
  NodeRecord& r=_records[ri]; uint8_t previous=r.favoriteMask;
  if(favorite)r.favoriteMask|=(1U<<slot); else r.favoriteMask&=(uint8_t)~(1U<<slot);
  if(saveNodeConfig(r))return true; r.favoriteMask=previous; return false;
}
bool HMGateway::sendOutput(NodeRecord& r,uint8_t idx,bool on,uint16_t sequence) {
  if((r.momentaryMask&(1U<<idx))&&!r.supportsPulse)return false;
  Hermesh::Frame c; c.type=Hermesh::MessageType::OUTPUT_SET; c.nodeId=r.nodeId; c.address=r.address; c.sequence=sequence;
  c.length=5; c.payload[0]=idx; c.payload[1]=on?1:0; c.payload[2]=(r.momentaryMask>>idx)&1;
  c.payload[3]=(uint8_t)r.pulseMs[idx]; c.payload[4]=(uint8_t)(r.pulseMs[idx]>>8);
  return sendFrame(c);
}
bool HMGateway::setNodeOutput(uint32_t id,uint8_t idx,bool on,bool thermostatControl) {
  if(!thermostatControl && _thermostats.owns(id,idx)) return false;
  int ri=findRecord(id); if(ri<0||idx>=4||!_records[ri].paired||_records[ri].revoked)return false;
  NodeRecord&r=_records[ri]; if(!(r.ioEnabledMask&(1U<<(idx+4)))||!r.lastSeen||millis()-r.lastSeen>=NODE_OFFLINE_MS)return false;
  uint16_t seq=++_sequence; if(!sendOutput(r,idx,on,seq))return false; r.outputSequence[idx]=seq;
  r.outputPendingMask|=1U<<idx; r.outputConfirmedMask&=(uint8_t)~(1U<<idx); r.outputFailedMask&=(uint8_t)~(1U<<idx);
  if(on)r.outputDesiredMask|=1U<<idx;else r.outputDesiredMask&=(uint8_t)~(1U<<idx);
  r.outputRetryCount[idx]=0;r.lastOutputCommand[idx]=millis();return true;
}
uint8_t HMGateway::pairedCount() const { uint8_t n=0;for(uint8_t i=0;i<_recordCount;++i)if(_records[i].paired&&!_records[i].revoked)++n;return n; }
uint8_t HMGateway::pendingCount() const { uint8_t count=0;for(uint8_t i=0;i<_pendingCount;++i)if(!_pending[i].approved&&!_pending[i].rejected)++count;return count; }
bool HMGateway::getNode(uint8_t i,NodeRecord&out) const {if(i>=_recordCount)return false;out=_records[i];return true;}
bool HMGateway::getNodeById(uint32_t id,NodeRecord& out) const {
  int i=findRecord(id); if(i<0) return false; out=_records[i]; return true;
}
bool HMGateway::getPending(uint8_t index,uint32_t&id,int&rssi) const {
  uint8_t visible=0;
  for(uint8_t i=0;i<_pendingCount;++i) if(!_pending[i].approved&&!_pending[i].rejected) {
    if(visible++==index) { id=_pending[i].nodeId; rssi=_pending[i].rssi; return true; }
  }
  return false;
}
