#include "HM_Node.h"
#include <LoRa.h>
#include <HM_RadioConfig.h>
#include <Wire.h>
#include <string.h>

// D3 conflicteert met de RFM95-TX op deze Uno-opstelling; gebruik D7.
// Radio: D2/D9/D10-D13. Uitgangen: D4/D7/D5/D6.
static const uint8_t OUTPUT_PINS[4] = {4,7,5,6};
static const uint8_t INPUT_PINS[4] = {A0,A1,A2,A3};
static const uint8_t PAIR_BUTTON_PIN = 8; // Knop tussen D8 en GND; intern opgetrokken.
static const uint8_t I2C_CONFIG_SLOT = 8;
static void startI2C() {
  Wire.begin(); Wire.setClock(100000);
#if defined(ARDUINO_ARCH_AVR)
  Wire.setWireTimeout(25000, true);
#endif
}

void HMNode::applyOutputsSafe() {
  for(uint8_t i=0;i<4;++i) { digitalWrite(OUTPUT_PINS[i],LOW); pinMode(OUTPUT_PINS[i],OUTPUT); digitalWrite(OUTPUT_PINS[i],LOW); }
}

bool HMNode::begin(uint32_t entropySeed) {
  // Veiligheidsuitgangen eerst laag, nog vóór EEPROM/radio-initialisatie.
  applyOutputsSafe();
  pinMode(PAIR_BUTTON_PIN,INPUT_PULLUP);
  if (!HMNodeStorage::load(_record)) {
    // Overschrijf een bestaand beschadigd record niet automatisch.
    HMNodeStorage::Record stored;EEPROM.get(0,stored);
    if(stored.magic!=0xffff) {Serial.println(F("EEPROM-identiteit ongeldig; herstel via USB vereist"));return false;}
    uint32_t seed=entropySeed ? entropySeed : (uint32_t)micros() ^ ((uint32_t)analogRead(A0)<<16) ^ (uint32_t)analogRead(A1);
    randomSeed(seed); _record.nodeId=((uint32_t)random(0,65536L)<<16)|(uint32_t)random(0,65536L);
    if(!_record.nodeId) _record.nodeId=0x484D0001UL;
    _record.address=0; _record.paired=0; if(!HMNodeStorage::save(_record)) return false;
  }
  HMNodeStorage::loadConfig(_config);
  _ahtInterval=HMNodeStorage::loadAhtInterval();
  _hasKey=HMNodeStorage::loadKey(_key);
  if(_hasKey && HMNodeStorage::advanceBoot(_boot)) startHandshake();
  else if(!_hasKey) Serial.println(F("Geen radiosleutel; houd de pairknop op D8 8 seconden ingedrukt"));
  else Serial.println(F("Radiosleutel aanwezig maar bootcounter ongeldig; USB-herstel vereist"));
  _lastContact=millis(); _lastRetry=0; _lastCapabilitiesTx=0; _lastTelemetryTx=0;
  _jitter=_record.nodeId?_record.nodeId:1;
  if(paired()) {
    uint32_t now=millis(), phase=_record.nodeId;
    _lastRetry=now-(5000UL-(500UL+phase%4000UL));
    _lastTelemetryTx=now-(10000UL-(1000UL+(phase/4000UL)%8000UL));
    _lastCapabilitiesTx=now-(30000UL-(1500UL+(phase/32000UL)%10000UL));
  }
  if(_config.i2cEnabled) { startI2C(); _i2cStarted=true; }
  return true;
}

void HMNode::pollPairButton() {
  if(_hasKey || _securityState==3) { _pairButtonTiming=false; return; }
  uint32_t now=millis(); bool down=digitalRead(PAIR_BUTTON_PIN)==LOW;
  if(down) {
    if(!_pairButtonTiming) { _pairButtonTiming=true; _pairButtonTriggered=false; _pairButtonAt=now; }
    else if(!_pairButtonTriggered && (uint32_t)(now-_pairButtonAt)>=8000UL) {
      _pairButtonTriggered=true; _pairModeActive=true; _pairModeUntil=now+60000UL; _lastPairRequest=now-1500UL;
      Serial.println(F("Pairmodus actief: maximaal 60 seconden"));
    }
  } else { _pairButtonTiming=false; _pairButtonTriggered=false; }
  if(_pairModeActive && (int32_t)(_pairModeUntil-now)<=0) {
    _pairModeActive=false;
    Serial.println(F("Pairmodus verlopen; geen koppeling voltooid"));
  }
}

void HMNode::sendOpenPairRequest() {
  Hermesh::Frame f; f.type=Hermesh::MessageType::PAIR_REQUEST; f.nodeId=_record.nodeId;
  f.address=0; f.sequence=++_sequence; f.length=0;
  if(sendPlain(f)) Serial.println(F("Pairverzoek verzonden"));
}

uint32_t HMNode::jitter(uint32_t range) {
  _jitter^=_jitter<<13; _jitter^=_jitter>>17; _jitter^=_jitter<<5;
  return _jitter%range;
}
bool HMNode::sendFrame(Hermesh::Frame& f) {
  return _securityState==3 && sendSealed(f);
}
bool HMNode::sendPlain(Hermesh::Frame& f) {
  size_t n=0;
  if(!Hermesh::encode(f,_wire,sizeof(_wire),n)) return false;
  return HMRadio::sendPacket(_wire,n);
}
bool HMNode::sendSealed(Hermesh::Frame& f) {
  size_t n=0;
  return HMSecure::seal(_session,f,_wire,sizeof(_wire),n) && HMRadio::sendPacket(_wire,n);
}
void HMNode::startHandshake() {
  _session.clear();_securityState=0;
  if(!_boot || _handshake==0xffffffffUL)return;
  ++_handshake;
  for(int i=0;i<4;i++){_context[i]=_boot>>(8*i);_context[4+i]=_handshake>>(8*i);}
  _securityState=1;_securityTime=millis()-3000UL;
}
void HMNode::sendHello() {
  Hermesh::Frame f;f.type=Hermesh::MessageType::PAIR_REQUEST;f.nodeId=_record.nodeId;
  f.address=_record.address;memcpy(f.payload,_context,8);HMSecure::signHello(f,_key,8);
  Serial.println(sendPlain(f)?F("Secure HELLO verzonden"):F("Secure HELLO verzenden mislukt"));
}
void HMNode::sendReady() {
  Hermesh::Frame f;f.type=(Hermesh::MessageType)HMSecure::READY;f.nodeId=_record.nodeId;
  f.address=_record.address;
  Serial.println(sendSealed(f)?F("Secure READY verzonden"):F("Secure READY verzenden mislukt"));
}
void HMNode::receiveSecure(const uint8_t* raw,size_t n,int rssi) {
  if(n<3)return;
  if(_pairModeActive && raw[2]==Hermesh::VERSION) {
    Hermesh::Frame pairing;
    if(!Hermesh::decode(raw,n,pairing) || pairing.type!=Hermesh::MessageType::PAIR_ACCEPT ||
       pairing.nodeId!=_record.nodeId || pairing.address==0 || pairing.address==255 || pairing.length!=32) return;
    uint8_t storedKey[32]; bool hadKey=HMNodeStorage::loadKey(storedKey);
    bool keyMatches=hadKey && memcmp(storedKey,pairing.payload,32)==0;
    memset(storedKey,0,sizeof(storedKey));
    if(hadKey && !keyMatches) { Serial.println(F("Pairafwijzing: bestaande nodesleutel verschilt")); return; }
    if(!hadKey && _config.enabledMask) {
      _config.enabledMask=0;
      if(!HMNodeStorage::saveConfig(_config)) { Serial.println(F("Pairfout: I/O niet veilig opgeslagen")); return; }
    }
    if(!hadKey && !HMNodeStorage::provisionKey(pairing.payload)) { Serial.println(F("Pairfout: sleutel niet opgeslagen")); return; }
    memcpy(_key,pairing.payload,32); _hasKey=true;
    _record.address=pairing.address; _record.paired=1;
    if(!HMNodeStorage::save(_record)) { Serial.println(F("Pairfout: nodeadres niet opgeslagen")); return; }
    if(!_boot && !HMNodeStorage::advanceBoot(_boot)) { Serial.println(F("Pairfout: bootcounter niet opgeslagen")); return; }
    _pairModeActive=false; startHandshake();
    Serial.println(F("Pairantwoord ontvangen; beveiligde sessie starten"));
    return;
  }
  if(raw[2]==Hermesh::VERSION && _securityState==1) {
    Hermesh::Frame f;
    if(!Hermesh::decode(raw,n,f)) {Serial.println(F("Secure challenge: frame ongeldig"));return;}
    if(f.type!=Hermesh::MessageType::PAIR_ACCEPT || f.nodeId!=_record.nodeId || !f.address || f.address==255) {
      Serial.print(F("Secure challenge: adres of type ongeldig, id="));Serial.println(f.nodeId,HEX);return;
    }
    if(!HMSecure::verifyHello(f,_key,16)) {Serial.println(F("Secure challenge: MAC ongeldig"));return;}
    if(memcmp(f.payload,_context,8)) {Serial.println(F("Secure challenge: context ongeldig"));return;}
    Serial.println(F("Secure challenge geverifieerd"));
    memcpy(_context,f.payload,16);
    if(_record.address!=f.address || !_record.paired) {
      _record.address=f.address;_record.paired=1;
      if(!HMNodeStorage::save(_record)){_securityState=0;return;}
    }
    HMSecure::derive(_session,_key,_record.nodeId,_context,true);
    Serial.println(F("Secure sessiesleutels afgeleid"));
    _securityState=2;_lastContact=millis();_securityActions|=1;return;
  }
  if(_securityState<2)return;
  Hermesh::Frame f;
  if(!HMSecure::open(_session,raw,n,f) || f.nodeId!=_record.nodeId || f.address!=_record.address)return;
  _lastContact=millis();
  if((uint8_t)f.type==HMSecure::READY_ACK && _securityState==2) {
    _securityState=3;Serial.println(F("Beveiligde radiosessie gereed"));
    _securityActions|=2;return;
  }
  if(_securityState==3)handleFrame(f,rssi);
}

bool HMNode::sendCapabilities() {
  if(!paired()) return false;
  Hermesh::Frame f; f.type=Hermesh::MessageType::CAPABILITIES; f.nodeId=_record.nodeId; f.address=_record.address; f.sequence=++_sequence;
  f.length=6; f.payload[0]=0x0F; f.payload[1]=0x0F; f.payload[2]=1; f.payload[3]=_outputState; f.payload[4]=1; f.payload[5]=1; return sendFrame(f);
}
void HMNode::reportOutput(uint8_t idx,uint16_t sequence) {
  Hermesh::Frame st; st.type=Hermesh::MessageType::OUTPUT_STATUS; st.nodeId=_record.nodeId;
  st.address=_record.address; st.sequence=sequence; st.length=2; st.payload[0]=idx;
  st.payload[1]=(_outputState>>idx)&1; sendFrame(st);
}
void HMNode::pollOutputs() {
  uint32_t now=millis();
  for(uint8_t i=0;i<4;++i) {
    uint8_t bit=1U<<i;
    if((_pulseActive&bit) && now-_pulseStart[i]>=_pulseDuration[i]) {
      digitalWrite(OUTPUT_PINS[i],LOW); _outputState&=(uint8_t)~bit; _pulseActive&=(uint8_t)~bit;
      if(paired())reportOutput(i,_commandSequence[i]);
    }
  }
}

void HMNode::sendConfigReport(uint8_t slot) {
  if(!paired() || slot>Hermesh::I2C_SCAN_SLOT) return;
  Hermesh::Frame f; f.type=Hermesh::MessageType::CONFIG_REPORT; f.nodeId=_record.nodeId; f.address=_record.address; f.sequence=++_sequence;
  f.payload[0]=slot;
  if(slot==Hermesh::I2C_SCAN_SLOT) { f.length=2; f.payload[1]=_config.i2cEnabled && _i2cStarted?1:0; }
  else if(slot==Hermesh::AHT_INTERVAL_SLOT) { f.length=3; f.payload[1]=(uint8_t)_ahtInterval; f.payload[2]=(uint8_t)(_ahtInterval>>8); }
  else if(slot==I2C_CONFIG_SLOT) { f.length=2; f.payload[1]=_config.i2cEnabled?1:0; }
  else { f.length=3; f.payload[1]=(_config.enabledMask&(1U<<slot))?1:0; uint8_t len=0; while(len<HMNodeStorage::NAME_LENGTH && _config.names[slot][len]) ++len; f.payload[2]=len; for(uint8_t j=0;j<len;++j) f.payload[3+j]=(uint8_t)_config.names[slot][j]; f.length=3+len; }
  sendFrame(f);
}
void HMNode::sendConfigReports() {
  if(!paired()) return;
  for(uint8_t slot=0;slot<9;++slot) { sendConfigReport(slot); delay(8); }
}

void HMNode::sendTelemetry() {
  if(!paired()) return;
  Hermesh::Frame f; f.type=Hermesh::MessageType::TELEMETRY; f.nodeId=_record.nodeId; f.address=_record.address; f.sequence=++_sequence;
  f.length=10;
  for(uint8_t i=0;i<4;++i) { uint16_t v=(_config.enabledMask&(1U<<i))?(uint16_t)analogRead(INPUT_PINS[i]):0xFFFF; f.payload[1+i*2]=(uint8_t)v; f.payload[2+i*2]=(uint8_t)(v>>8); }
  f.payload[0]=_config.i2cEnabled?1:0;
  uint8_t count=(_config.i2cEnabled && _i2cStarted)?_i2cCount:0;
  for(uint8_t i=0;i<count;++i) f.payload[11+i]=_i2cAddresses[i];
  f.payload[10]=count; f.payload[21]=_config.i2cEnabled?_i2cFlags:0; f.length=22;
  f.payload[22]=(_config.i2cEnabled && _ahtValid)?1:0;
  f.payload[23]=(uint8_t)_temperature10; f.payload[24]=(uint8_t)((uint16_t)_temperature10>>8);
  f.payload[25]=(uint8_t)_humidity10; f.payload[26]=(uint8_t)(_humidity10>>8);
  uint32_t age=(uint32_t)(millis()-_ahtSampleTime)/1000UL;
  uint16_t ageSeconds=age>65535UL?65535U:(uint16_t)age;
  f.payload[27]=(uint8_t)_ahtSample; f.payload[28]=(uint8_t)(_ahtSample>>8);
  f.payload[29]=(uint8_t)ageSeconds; f.payload[30]=(uint8_t)(ageSeconds>>8); f.length=31;
  sendFrame(f);
}

bool HMNode::ahtCommand(uint8_t command,uint8_t a,uint8_t b) {
  Wire.beginTransmission(0x38); Wire.write(command); Wire.write(a); Wire.write(b);
  return Wire.endTransmission()==0;
}
void HMNode::pollAht10() {
  if(!_config.i2cEnabled || !_i2cStarted) { _ahtStep=0; _ahtValid=false; _ahtLast=0; return; }
  uint32_t now=millis();
  if(now-_ahtStart<1000UL) return;
  if(_ahtStep==0) {
    if(_ahtLast && now-_ahtLast<(uint32_t)_ahtInterval*1000UL) return;
    _ahtLast=now;
    Wire.beginTransmission(0x38); Wire.write((uint8_t)0x71);
    if(Wire.endTransmission()!=0 || Wire.requestFrom((uint8_t)0x38,(uint8_t)1)!=(uint8_t)1) { _ahtValid=false; return; }
    uint8_t status=Wire.read(); if(status&0x80) { _ahtValid=false; return; }
    if(!(status&0x08) && !ahtCommand(0xE1,0x08,0x00)) { _ahtValid=false; return; }
    _ahtTime=now; _ahtStep=1; return;
  }
  if(_ahtStep==1) {
    if(now-_ahtTime<10UL) return;
    if(!ahtCommand(0xAC,0x33,0x00)) { _ahtValid=false; _ahtStep=0; return; }
    _ahtTime=now; _ahtStep=2; return;
  }
  if(now-_ahtTime<85UL) return;
  uint8_t data[6];
  if(Wire.requestFrom((uint8_t)0x38,(uint8_t)6)!=(uint8_t)6) { _ahtValid=false; _ahtStep=0; return; }
  for(uint8_t i=0;i<6;++i) data[i]=Wire.read();
  if(data[0]&0x80) { if(now-_ahtTime>250UL) { _ahtValid=false; _ahtStep=0; } return; }
  _ahtStep=0;
  if(!(data[0]&0x08)) { _ahtValid=false; return; }
  uint32_t h=((uint32_t)data[1]<<12)|((uint32_t)data[2]<<4)|(data[3]>>4);
  uint32_t t=((uint32_t)(data[3]&15)<<16)|((uint32_t)data[4]<<8)|data[5];
  _humidity10=(uint16_t)((h*1000UL+524288UL)/1048576UL);
  _temperature10=(int16_t)((t*2000UL+524288UL)/1048576UL)-500;
  _ahtValid=true; _ahtSampleTime=millis(); ++_ahtSample;
}

void HMNode::restartI2CScan() {
  _i2cNext=1; _scanCount=0; _i2cFlags=16; _lastI2CStep=millis()-15UL;
}
void HMNode::pollI2C() {
  if(!_config.i2cEnabled || !_i2cStarted) return;
  uint32_t now=millis();
  if(_i2cNext==0) {
    if(now-_lastI2CStep<10000UL) return;
    _i2cNext=1; _scanCount=0;
  } else if(now-_lastI2CStep<15UL) return;
  if(_i2cNext==1) {
    _i2cFlags=16;
    if(digitalRead(SDA)==LOW) _i2cFlags|=4;
    if(digitalRead(SCL)==LOW) _i2cFlags|=8;
    if(_i2cFlags&12) { _i2cFlags&=(uint8_t)~16; _i2cNext=0; _i2cCount=0; _lastI2CStep=now; return; }
  }
  Wire.beginTransmission(_i2cNext);
  uint8_t result=Wire.endTransmission();
#if defined(ARDUINO_ARCH_AVR)
  if(Wire.getWireTimeoutFlag()) {
    Wire.clearWireTimeoutFlag(); _i2cFlags=2; _i2cCount=0; _i2cNext=0; _lastI2CStep=millis(); return;
  }
#endif
  if(result==0 && _scanCount<10) _scanAddresses[_scanCount++]=_i2cNext;
  ++_i2cNext;
  if(_i2cNext>=127 || _scanCount>=10) {
    _i2cNext=0; _i2cFlags=1; _i2cCount=_scanCount;
    memcpy(_i2cAddresses,_scanAddresses,_i2cCount);
  }
  _lastI2CStep=millis();
}

bool HMNode::sendPairRequest() {
  Hermesh::Frame f; f.type=Hermesh::MessageType::PAIR_REQUEST; f.nodeId=_record.nodeId; f.address=0; f.sequence=++_sequence;
  return sendFrame(f);
}

bool HMNode::sendData(const uint8_t* data,uint8_t length) {
  if(!paired()||_waitingAck||!data||length>Hermesh::MAX_PAYLOAD) return false;
  Hermesh::Frame f; f.type=Hermesh::MessageType::DATA; f.nodeId=_record.nodeId; f.address=_record.address; f.sequence=++_sequence; f.length=length;
  for(uint8_t i=0;i<length;++i) f.payload[i]=data[i]; if(!sendFrame(f)) return false;
  _pendingDataFrame=f; _waitingAck=true; _retryCount=0; _lastDataTx=millis(); return true;
}

bool HMNode::resetPairing() {
  applyOutputsSafe(); _outputState=0; _pulseActive=0; _commandSeen=0;
  _config.enabledMask=0;
  if(!HMNodeStorage::saveConfig(_config))return false;
  if(!HMNodeStorage::clearKey())return false;
  _record.address=0; _record.paired=0; _waitingAck=false; _waitingPingAck=false; _retryCount=0; _lastRetry=0;
  _session.clear();memset(_key,0,sizeof(_key));memset(_context,0,sizeof(_context));
  _hasKey=false;_boot=0;_handshake=0;_securityState=0;_securityActions=0;
  _pairModeActive=false;_pairButtonTiming=false;_pairButtonTriggered=false;
  return HMNodeStorage::save(_record);
}

void HMNode::handleFrame(const Hermesh::Frame& f,int rssi) {
  if(f.nodeId!=_record.nodeId) return;
  switch(f.type) {
    case Hermesh::MessageType::PAIR_ACCEPT:
      if(f.length>=1 && f.payload[0]>0 && f.payload[0]<255) {
        _record.address=f.payload[0]; _record.paired=1; HMNodeStorage::save(_record);
        Hermesh::Frame c; c.type=Hermesh::MessageType::PAIR_CONFIRM; c.nodeId=_record.nodeId; c.address=_record.address; c.sequence=++_sequence; sendFrame(c);
        sendCapabilities(); _lastCapabilitiesTx=millis();
      } break;
    case Hermesh::MessageType::PAIR_REVOKE: {
      Hermesh::Frame ack; ack.type=Hermesh::MessageType::PAIR_REVOKE_ACK; ack.nodeId=_record.nodeId; ack.address=0; ack.sequence=f.sequence;
      sendFrame(ack);resetPairing();
      break;
    }
    case Hermesh::MessageType::CONFIG_SET:
      if(paired() && f.address==_record.address && f.length>=2) {
        uint8_t slot=f.payload[0]; bool enabled=f.payload[1]!=0;
        if(slot==Hermesh::I2C_SCAN_SLOT) {
          if(enabled && _config.i2cEnabled && _i2cStarted) restartI2CScan();
          sendConfigReport(slot);
          break;
        }
        if(slot==Hermesh::AHT_INTERVAL_SLOT) {
          if(f.length>=3) {
            uint16_t seconds=(uint16_t)f.payload[1]|((uint16_t)f.payload[2]<<8);
            if(Hermesh::validAhtInterval(seconds) && (seconds==_ahtInterval || HMNodeStorage::saveAhtInterval(seconds))) {
              _ahtInterval=seconds; sendConfigReport(slot);
            }
          }
          break;
        }
        if(slot==I2C_CONFIG_SLOT) {
          _config.i2cEnabled=enabled?1:0;
          if(_config.i2cEnabled && !_i2cStarted) { startI2C(); _i2cStarted=true; _i2cCount=0; restartI2CScan(); }
          if(!_config.i2cEnabled && _i2cStarted) { Wire.end(); _i2cStarted=false; _i2cNext=1; _i2cCount=0; _scanCount=0; _i2cFlags=0; }
        } else if(slot<HMNodeStorage::IO_COUNT && f.length>=3) {
          if(enabled) _config.enabledMask|=(1U<<slot); else _config.enabledMask&=(uint8_t)~(1U<<slot);
          uint8_t len=f.payload[2]; if(len>HMNodeStorage::NAME_LENGTH) len=HMNodeStorage::NAME_LENGTH;
          if((uint8_t)(3+len)<=f.length) { memset(_config.names[slot],0,sizeof(_config.names[slot])); for(uint8_t i=0;i<len;++i) _config.names[slot][i]=(char)f.payload[3+i]; }
          if(slot>=4 && !enabled) { uint8_t idx=slot-4, bit=1U<<idx; digitalWrite(OUTPUT_PINS[idx],LOW); _outputState&=(uint8_t)~bit; _pulseActive&=(uint8_t)~bit; }
        }
        HMNodeStorage::saveConfig(_config);
        sendConfigReport(slot);
      }
      break;
    case Hermesh::MessageType::ACK:
      if(_waitingAck && f.sequence==_pendingDataFrame.sequence) _waitingAck=false;
      if(_waitingPingAck && f.sequence==_lastPingSequence) _waitingPingAck=false;
      break;
    case Hermesh::MessageType::OUTPUT_SET:
      if(paired() && f.address==_record.address && f.length>=2) {
        uint8_t idx=f.payload[0]; if(idx<4 && (_config.enabledMask&(1U<<(idx+4)))) {
          uint8_t bit=1U<<idx; uint32_t now=millis();
          bool duplicate=(_commandSeen&bit) && _commandSequence[idx]==f.sequence && now-_commandTime[idx]<15000UL;
          if(!duplicate) {
            bool state=f.payload[1]!=0, pulse=f.length>=5 && f.payload[2]==1;
            uint16_t duration=pulse?((uint16_t)f.payload[3]|((uint16_t)f.payload[4]<<8)):0;
            if(pulse && (duration<100||duration>60000))break;
            _commandSeen|=bit; _commandSequence[idx]=f.sequence; _commandTime[idx]=now;
            _pulseActive&=(uint8_t)~bit;
            if(state) _outputState|=bit; else _outputState&=(uint8_t)~bit;
            digitalWrite(OUTPUT_PINS[idx],state?HIGH:LOW);
            if(state&&pulse) { _pulseActive|=bit; _pulseStart[idx]=now; _pulseDuration[idx]=duration; }
          }
          reportOutput(idx,f.sequence);
        }
      } break;
    case Hermesh::MessageType::DATA: if(_dataCallback) _dataCallback(f.payload,f.length,rssi); break;
    default: break;
  }
  _lastContact=millis();
}

__attribute__((noinline)) void HMNode::pollReceive() {
  int n=HMRadio::receivePacket(_wire,sizeof(_wire));
  if(n>0)receiveSecure(_wire,n,LoRa.packetRssi());
}
void HMNode::poll() {
  pollOutputs();
  pollPairButton();
  pollReceive();
  if(_securityActions&1) {
    _securityActions&=(uint8_t)~1;sendReady();_securityTime=millis();
  }
  if(_securityActions&2) {
    _securityActions&=(uint8_t)~2;sendCapabilities();_lastCapabilitiesTx=millis();
  }
  uint32_t now=millis();
  if(_pairModeActive) {
    if((uint32_t)(now-_lastPairRequest)>=1500UL) { sendOpenPairRequest(); _lastPairRequest=millis(); }
    return;
  }
  if(_securityState!=3) {
    if(_securityState && (uint32_t)(now-_securityTime)>=3000UL) {
      if(_securityState==1)sendHello();
      else if(_securityState==2) {
        // Na meerdere onbeantwoorde pogingen begint een nieuwe sessie.
        if((uint32_t)(now-_lastContact)>15000UL)startHandshake();else sendReady();
      }
      _securityTime=millis();
    }
    return;
  }
  if((uint32_t)(now-_lastContact)>25000UL) {startHandshake();return;}
  if(_waitingAck && now-_lastDataTx>=1500UL) { if(_retryCount<3) { sendFrame(_pendingDataFrame); ++_retryCount; _lastDataTx=now; } else _waitingAck=false; }
  if(paired() && (now-_lastCapabilitiesTx>=30000UL)) { sendCapabilities(); _lastCapabilitiesTx=now; }
  if(paired() && now-_lastTelemetryTx>=_telemetryInterval) { sendTelemetry(); _lastTelemetryTx=millis(); _telemetryInterval=10000UL+jitter(4001); }
  if(paired() && now-_lastRetry>=_pingInterval) { Hermesh::Frame ping; ping.type=Hermesh::MessageType::PING; ping.nodeId=_record.nodeId; ping.address=_record.address; ping.sequence=++_sequence; sendFrame(ping); _lastRetry=millis(); _pingInterval=5000UL+jitter(2001); }
  pollI2C();
  pollAht10();
  pollOutputs();
}
