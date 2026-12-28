#pragma once

#include "HM_Gateway.h"

class HMDailyReport {
public:
  void begin(fs::FS& fs);
  bool poll(const HMGateway& gateway);
  uint32_t latest() const { return _latest; }
  String available() const;
  File open(uint32_t end) const;

private:
  struct Observed {
    uint32_t id=0;
    bool seen=false, linkKnown=false, linkUp=false, sensorKnown=false, sensorUp=false;
  };
  fs::FS* _fs=nullptr;
  Observed _nodes[64]{};
  uint32_t _latest=0, _checkAt=0, _heartbeatAt=0, _checkedEnd=0, _attemptAt=0;
  bool _wifiKnown=false, _wifiUp=false;

  bool build(const HMGateway& gateway,uint32_t end);
  void cleanup(uint32_t now);
};
