#pragma once
#include <Arduino.h>
#include <EEPROM.h>

namespace HMNodeStorage {
struct Record {
  uint16_t magic;
  uint32_t nodeId;
  uint8_t address;
  uint8_t paired;
  uint16_t checksum;
};
static constexpr uint8_t IO_COUNT = 8;
static constexpr uint8_t NAME_LENGTH = 12;
struct Config {
  uint8_t enabledMask;
  uint8_t i2cEnabled;
  char names[IO_COUNT][NAME_LENGTH + 1];
};
bool load(Record& record);
bool save(const Record& record);
uint16_t checksum(const Record& record);
bool loadConfig(Config& config);
bool saveConfig(Config& config);
uint16_t loadAhtInterval();
bool saveAhtInterval(uint16_t seconds);
void defaultConfig(Config& config);
bool loadKey(uint8_t key[32]);
bool provisionKey(const uint8_t key[32]);
bool clearKey();
bool advanceBoot(uint32_t& boot);
}
