#pragma once
#include <Arduino.h>
#include <HM_Protocol.h>
#include <HM_AhtConfig.h>
#include <HM_I2cConfig.h>
#include <HM_Secure.h>
#include "HM_NodeStorage.h"

class HMNode {
public:
  using DataCallback = void (*)(const uint8_t* data, uint8_t length, int rssi);
  bool begin(uint32_t entropySeed = 0);
  void poll();
  bool sendData(const uint8_t* data, uint8_t length);
  void setDataCallback(DataCallback cb) { _dataCallback = cb; }
  uint32_t nodeId() const { return _record.nodeId; }
  uint8_t address() const { return _record.address; }
  uint8_t securityState() const { return _securityState; }
  bool paired() const { return _record.paired == 1; }
  bool sendPairRequest();
  bool resetPairing();
  bool sendCapabilities();
  bool provisionKey(const uint8_t key[32]) { return HMNodeStorage::provisionKey(key); }
private:
  uint8_t _key[32]={0},_context[16]={0},_securityState=0;
  uint32_t _boot=0,_handshake=0,_securityTime=0;
  uint32_t _pairButtonAt=0,_pairModeUntil=0,_lastPairRequest=0;
  bool _hasKey=false,_pairButtonTiming=false,_pairButtonTriggered=false,_pairModeActive=false;
  uint8_t _securityActions=0;
  HMSecure::Session _session;
  // Ontvangst wordt volledig gedecodeerd voordat een antwoord wordt verzonden.
  // Deel de pakketbuffer om dubbele buffers op de kleine Uno-stack te vermijden.
  uint8_t _wire[HMSecure::WIRE_MAX];
  void startHandshake();
  void sendHello();
  void sendReady();
  void pollPairButton();
  void sendOpenPairRequest();
  void receiveSecure(const uint8_t* raw,size_t n,int rssi);
  void pollReceive();
  bool sendPlain(Hermesh::Frame& frame);
  bool sendSealed(Hermesh::Frame& frame);
  HMNodeStorage::Record _record{};
  HMNodeStorage::Config _config{};
  uint16_t _sequence=0, _lastPingSequence=0;
  uint32_t _lastContact=0, _lastRetry=0, _lastCapabilitiesTx=0, _lastTelemetryTx=0;
  uint32_t _pingInterval=5000, _telemetryInterval=10000, _jitter=1;
  uint32_t jitter(uint32_t range);
  bool _waitingPingAck=false, _waitingAck=false, _i2cStarted=false;
  uint8_t _i2cNext=1, _i2cCount=0, _i2cAddresses[10]={0};
  uint8_t _scanCount=0, _scanAddresses[10]={0}, _i2cFlags=0;
  uint8_t _ahtStep=0;
  uint32_t _ahtTime=0, _ahtLast=0, _ahtStart=0;
  uint32_t _ahtSampleTime=0;
  uint16_t _ahtInterval=Hermesh::AHT_INTERVAL_DEFAULT, _ahtSample=0;
  int16_t _temperature10=0;
  uint16_t _humidity10=0;
  bool _ahtValid=false, _ahtTriedE1=false;
  uint32_t _lastI2CStep=0;
  uint8_t _outputState=0, _pulseActive=0, _commandSeen=0;
  uint16_t _commandSequence[4]={0};
  uint32_t _pulseStart[4]={0}, _commandTime[4]={0};
  uint16_t _pulseDuration[4]={0};
  uint8_t _retryCount=0;
  uint32_t _lastDataTx=0;
  Hermesh::Frame _pendingDataFrame{};
  DataCallback _dataCallback=nullptr;
  bool sendFrame(Hermesh::Frame& frame);
  void handleFrame(const Hermesh::Frame& frame, int rssi);
  void sendConfigReports();
  void sendConfigReport(uint8_t slot);
  void sendTelemetry();
  void pollI2C();
  void restartI2CScan();
  void pollAht10();
  bool ahtCommand(uint8_t command,uint8_t a,uint8_t b);
  void reportOutput(uint8_t index,uint16_t sequence);
  void pollOutputs();
  void applyOutputsSafe();
};
