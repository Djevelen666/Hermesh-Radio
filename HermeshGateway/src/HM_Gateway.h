#pragma once
#include <Arduino.h>
#include <FS.h>
#include <HM_Protocol.h>
#include <HM_AhtConfig.h>
#include <HM_I2cConfig.h>
#include <HM_Secure.h>
#include "HM_ClimateHistory.h"
#include "HM_Automation.h"
#include "HM_Thermostats.h"

class HMGateway {
public:
  struct NodeRecord {
    uint32_t nodeId=0; uint8_t address=0; bool paired=false; bool revoked=false;
    uint32_t lastSeen=0; int16_t lastRssi=0; uint16_t lastSequence=0; bool hasSequence=false; bool online=false;
    uint8_t outputMask=0, outputStateMask=0, outputKnownMask=0, outputPendingMask=0;
    uint8_t outputConfirmedMask=0, outputFailedMask=0;
    uint32_t lastOutputCommand[8]={0}; uint8_t outputRetryCount[8]={0}; uint8_t outputDesiredMask=0;
    uint8_t ioEnabledMask=0; bool i2cEnabled=false; bool configKnown=false; char ioNames[8][13]={{0}};
    uint8_t favoriteMask=0;
    char name[25]={0};
    uint8_t momentaryMask=0;
    bool supportsPulse=false;
    uint16_t pulseMs[4]={1000,1000,1000,1000};
    uint16_t outputSequence[4]={0};
    uint16_t configPendingMask=0, configFailedMask=0;
    uint32_t lastConfigTx[11]={0}; uint8_t configAttempts[11]={0};
    uint16_t analogValues[4]={0xFFFF,0xFFFF,0xFFFF,0xFFFF};
    uint8_t i2cAddresses[10]={0}; uint8_t i2cCount=0;
    struct SensorName { uint8_t address=0; char name[25]={0}; };
    SensorName sensorNames[10]; uint8_t sensorNameCount=0;
    uint8_t i2cFlags=0; bool i2cDiagnostics=false;
    bool supportsI2cScan=false; uint8_t i2cScanState=0; uint32_t i2cScanStarted=0;
    bool ahtValid=false, ahtSupported=false;
    bool supportsAhtInterval=false, ahtSampleSeen=false;
    uint16_t ahtInterval=Hermesh::AHT_INTERVAL_DEFAULT, ahtSample=0;
    int16_t temperature10=0; uint16_t humidity10=0; uint32_t sensorSeen=0;
    uint32_t lastClimateBucket=0;
  };
  using PairRequestCallback = void (*)(uint32_t nodeId, int rssi);
  using DataCallback = void (*)(uint32_t nodeId, const uint8_t* data, uint8_t length, int rssi);
  bool begin(fs::FS& filesystem, const char* registryPath="/hermesh_nodes.csv");
  void poll();
  bool startPairSearch();
  bool cancelPairSearch();
  bool pairSearchActive() const;
  bool pairSearchFound() const { return _pairSearchFound; }
  uint8_t pairSearchRemainingSeconds() const;
  bool approvePairing(uint32_t nodeId);
  bool rejectPairing(uint32_t nodeId);
  bool revokeNode(uint32_t nodeId);
  bool forgetRevokedNode(uint32_t nodeId);
  bool setNodeOutput(uint32_t nodeId, uint8_t outputIndex, bool on, bool thermostatControl=false);
  bool configureIO(uint32_t nodeId, uint8_t slot, bool enabled, const String& name);
  bool configureI2C(uint32_t nodeId, bool enabled);
  bool scanI2C(uint32_t nodeId);
  bool setAhtInterval(uint32_t nodeId,uint16_t seconds);
  bool setSensorName(uint32_t nodeId,uint8_t address,const String& name);
  bool setFavorite(uint32_t nodeId, uint8_t slot, bool favorite);
  bool setName(uint32_t nodeId,const String& name);
  bool setOutputMode(uint32_t nodeId,uint8_t index,bool momentary,uint16_t duration);
  static constexpr uint32_t NODE_OFFLINE_MS=45000UL;
  uint8_t pairedCount() const; uint8_t pendingCount() const;
  bool getNode(uint8_t index, NodeRecord& out) const;
  bool getNodeById(uint32_t id,NodeRecord& out) const;
  HMAutomation& automation() { return _automation; }
  HMThermostats& thermostats() { return _thermostats; }
  size_t readClimateHistory(uint32_t nodeId,uint32_t since,uint32_t until,HMClimateHistory::Point* out,size_t capacity);
  bool getPending(uint8_t index, uint32_t& nodeId, int& rssi) const;
  bool provisionKey(uint32_t nodeId,const uint8_t key[32]);
  void setPairRequestCallback(PairRequestCallback cb) { _pairCb=cb; }
  void setDataCallback(DataCallback cb) { _dataCb=cb; }
private:
  static constexpr uint8_t MAX_RECORDS=64, MAX_PENDING=16;
  fs::FS* _fs=nullptr; String _path;
  HMClimateHistory _climateHistory;
  HMAutomation _automation;
  HMThermostats _thermostats;
  NodeRecord _records[MAX_RECORDS]; uint8_t _recordCount=0;
  struct Pending {
    uint32_t nodeId=0, bootstrapUntil=0;
    int16_t rssi=0;
    bool keyless=false, approved=false, rejected=false;
  };
  Pending _pending[MAX_PENDING]; uint8_t _pendingCount=0;
  bool _pairSearchActive=false,_pairSearchFound=false;
  uint32_t _pairSearchUntil=0;
  uint16_t _sequence=0; uint32_t _lastRevokeTx[ MAX_RECORDS ]={0};
  PairRequestCallback _pairCb=nullptr; DataCallback _dataCb=nullptr;
  bool loadRegistry(); bool saveRegistry(); bool loadNodeConfig(NodeRecord& r); bool saveNodeConfig(const NodeRecord& r);
  int findRecord(uint32_t nodeId) const; int findPending(uint32_t nodeId) const; int freeAddress() const;
  bool sendFrame(const Hermesh::Frame& frame); void handleFrame(const Hermesh::Frame& frame,int rssi);
  bool sendConfig(NodeRecord& r, uint8_t slot);
  void queueConfig(NodeRecord& r, uint8_t slot);
  uint32_t _lastConfigSend=0;
  uint8_t _configCursor=0;
  HMSecure::Session _sessions[MAX_RECORDS];
  uint8_t _challenges[MAX_RECORDS][16]={{0}};
  bool _challengePending[MAX_RECORDS]={false};
  bool loadKey(uint32_t id,uint8_t key[32]);
  void receiveSecure(const uint8_t* raw,size_t n,int rssi);
  void receiveHello(const Hermesh::Frame& frame,int rssi);
  void receivePlainPairRequest(const Hermesh::Frame& frame,int rssi);
  bool sendProvisioningKey(uint32_t nodeId);
  void completePairing(uint32_t nodeId);
  bool sendPlain(const Hermesh::Frame& frame);
  bool loadMeta(NodeRecord& r);
  bool saveMeta(const NodeRecord& r);
  bool sendOutput(NodeRecord& r,uint8_t index,bool on,uint16_t sequence);
  void removeRecord(uint8_t index);
};
