#pragma once
#include <Arduino.h>
#include <FS.h>
#include <HM_AhtConfig.h>

class HMClimateHistory {
public:
  struct Point { uint32_t timestamp; int16_t temperature10; uint16_t humidity10; };
  static constexpr uint32_t HISTORY_WINDOW_SECONDS=86400UL;
  static constexpr size_t MAX_POINTS=HISTORY_WINDOW_SECONDS/Hermesh::AHT_INTERVAL_MIN+1;
  void begin(fs::FS& fs) { _fs=&fs; }
  void record(uint32_t nodeId, int16_t temperature10, uint16_t humidity10,
              uint16_t intervalSeconds, uint32_t& lastBucket, uint16_t ageSeconds=0);
  size_t read(uint32_t nodeId, uint32_t since, uint32_t until, Point* out, size_t capacity);
  static uint32_t currentTime();
private:
  fs::FS* _fs=nullptr;
  uint32_t _cleanupDay=0;
  void cleanup(uint32_t day);
  static void pathFor(char* path, size_t capacity, uint32_t nodeId, uint32_t day);
};
