#pragma once
#include <Arduino.h>
#include <FS.h>

class HMGateway;

class HMAutomation {
public:
  static constexpr uint8_t MAX_GROUPS=8, MAX_MEMBERS=16, MAX_RULES=12;
  struct Member { uint32_t node; uint8_t slot; };
  struct Group { uint16_t id; char name[25]; uint8_t count; Member members[MAX_MEMBERS]; };
  // 0 analog, 1 temperature, 2 humidity, 3 daily schedule.
  struct Rule {
    uint16_t id; char name[25]; bool enabled; uint8_t trigger;
    uint32_t source; uint8_t slot; bool above; float threshold, hysteresis;
    uint16_t holdSeconds, minute; uint8_t days;
    bool groupTarget; uint32_t target; uint8_t output; bool on;
  };
  struct Runtime {
    bool initialized, latched, timing;
    uint32_t since, lastDay, lastRun, runs;
    uint8_t sent, failed, pending;
    bool queueFull;
  };
  void begin(fs::FS& fs,HMGateway& gateway);
  void poll();
  const Group& group(uint8_t i) const { return _config.groups[i]; }
  const Rule& rule(uint8_t i) const { return _config.rules[i]; }
  const Runtime& runtime(uint8_t i) const { return _runtime[i]; }
  bool storageOk() const { return _storageOk; }
  bool saveGroup(Group value);
  bool deleteGroup(uint16_t id);
  bool saveRule(Rule value);
  bool deleteRule(uint16_t id);
  bool enableRule(uint16_t id,bool enabled);
  bool controlsOutput(uint32_t node,uint8_t output) const;
  int runGroup(uint16_t id,bool on);
private:
  struct Config { Group groups[MAX_GROUPS]; Rule rules[MAX_RULES]; };
  Config _config{};
  Runtime _runtime[MAX_RULES]={};
  struct Job { uint32_t node; uint16_t rule; uint8_t output; bool on; };
  Job _jobs[32]={}; uint8_t _jobCount=0;
  fs::FS* _fs=nullptr; HMGateway* _gateway=nullptr;
  bool _storageOk=false;
  uint32_t _lastPoll=0, _lastSend=0;
  bool persist();
  bool readConfig(const char* path);
  int groupIndex(uint16_t id) const;
  int ruleIndex(uint16_t id) const;
  bool validMember(const Member& m) const;
  bool validOutput(uint32_t node,uint8_t output) const;
  bool validRule(const Rule& rule) const;
  bool enqueue(uint16_t rule,bool groupTarget,uint32_t target,uint8_t output,bool on);
  void clearJobs();
  bool readValue(const Rule& rule,float& value) const;
  void fire(uint8_t index);
};
