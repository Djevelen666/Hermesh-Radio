#pragma once
#include <Arduino.h>
#include <FS.h>

class HMGateway;
class HMThermostats {
public:
  static constexpr uint8_t MAX_COUNT=4;
  struct Config {
    uint32_t sensor=0, outputNode=0;
    uint16_t minOffSeconds=180;
    uint16_t minOnSeconds=0;
    int16_t target10=210;
    uint8_t band10=3, output=0, mode=0, enabled=0;
    char name[25]={0};
    uint32_t woodSensor=0;
    int16_t woodTarget10=170, woodOn10=250, woodOff10=230;
    uint8_t woodSelection=0; // 0=uit, 1=automatisch, 2=aan
  };
  struct SwitchEvent { uint32_t timestamp; uint8_t on; uint8_t reserved[3]; };
  struct ModeEvent { uint32_t timestamp; uint8_t active, automatic; uint8_t reserved[2]; };
  static constexpr size_t HISTORY_CAPACITY=200;
  enum Status : uint8_t { Disabled, NoSensor, NoOutput, Waiting, Heating, Cooling, Idle, Switching };
  void begin(fs::FS& fs,HMGateway& gateway);
  void poll();
  const Config& get(uint8_t index) const { return _config[index]; }
  Status status(uint8_t index) const { return _status[index]; }
  bool woodActive(uint8_t index) const { return _woodActive[index]; }
  bool storageOk() const { return _storageOk; }
  bool owns(uint32_t node,uint8_t output) const;
  bool save(uint8_t id,const Config& config);
  bool setTarget(uint8_t id,int16_t target10);
  bool setWoodSelection(uint8_t id,uint8_t selection);
  bool setEnabled(uint8_t id,bool enabled);
  bool remove(uint8_t id);
  size_t history(uint8_t id,SwitchEvent* events,size_t capacity) const;
  size_t modeHistory(uint8_t id,ModeEvent* events,size_t capacity) const;
  bool takeModeEvent(uint8_t& id,bool& active);
private:
  Config _config[MAX_COUNT]{};
  Status _status[MAX_COUNT]{};
  uint32_t _offSince[MAX_COUNT]{}, _onSince[MAX_COUNT]{}, _lastTry[MAX_COUNT]{};
  bool _outputSeen[MAX_COUNT]{}, _lastOutputOn[MAX_COUNT]{};
  bool _historyPending[MAX_COUNT]{}, _historyPendingOn[MAX_COUNT]{};
  bool _woodActive[MAX_COUNT]{}, _woodAbove[MAX_COUNT]{}, _woodBelow[MAX_COUNT]{};
  bool _woodSampleSeen[MAX_COUNT]{};
  bool _woodEventPending[MAX_COUNT]{}, _woodEventActive[MAX_COUNT]{};
  bool _woodHistoryPending[MAX_COUNT]{}, _woodHistoryActive[MAX_COUNT]{}, _woodHistoryAutomatic[MAX_COUNT]{};
  uint32_t _woodLastSample[MAX_COUNT]{};
  fs::FS* _fs=nullptr;
  HMGateway* _gateway=nullptr;
  bool _storageOk=false;
  uint32_t _lastPoll=0;
  uint32_t _historyCleanupDay=0;
  bool persist();
  bool recordSwitchEvent(uint8_t id,bool on);
  bool recordModeEvent(uint8_t id,bool active,bool automatic);
  void cleanupHistory(uint32_t today);
  void removeHistory(uint8_t id);
  bool confirmedOff(uint32_t node,uint8_t output) const;
  bool read(const char* path);
  bool valid(const Config& config,uint8_t id) const;
};
