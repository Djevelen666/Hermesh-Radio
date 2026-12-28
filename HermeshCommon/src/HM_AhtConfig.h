#pragma once
#include <Arduino.h>

namespace Hermesh {
static constexpr uint8_t AHT_INTERVAL_SLOT=9;
static constexpr uint16_t AHT_INTERVAL_DEFAULT=15;
static constexpr uint16_t AHT_INTERVAL_MIN=15;
static constexpr uint16_t AHT_INTERVAL_MAX=3600;
inline bool validAhtInterval(uint16_t seconds) {
  return seconds>=AHT_INTERVAL_MIN && seconds<=AHT_INTERVAL_MAX;
}
}
