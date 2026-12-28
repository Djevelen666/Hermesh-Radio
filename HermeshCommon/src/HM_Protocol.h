#pragma once
#include <Arduino.h>

namespace Hermesh {
static constexpr uint16_t MAGIC = 0x484D; // 'HM' on wire, little endian
static constexpr uint8_t VERSION = 2;
static constexpr uint8_t GATEWAY_ADDRESS = 0;
static constexpr uint8_t BROADCAST_ADDRESS = 255;
static constexpr uint8_t MAX_NODE_ADDRESS = 254;
static constexpr uint8_t MAX_PAYLOAD = 32;
static constexpr uint8_t HEADER_SIZE = 12;
static constexpr uint8_t TRAILER_SIZE = 2;
static constexpr uint8_t MAX_PACKET_SIZE = HEADER_SIZE + MAX_PAYLOAD + TRAILER_SIZE;

enum class MessageType : uint8_t {
  PAIR_REQUEST = 1,
  PAIR_ACCEPT = 2,
  PAIR_CONFIRM = 3,
  DATA = 4,
  ACK = 5,
  PING = 6,
  PAIR_REVOKE = 7,
  // 8 and 9 are reserved (used by the early LED-only prototype).
  CAPABILITIES = 10,
  OUTPUT_SET = 11,
  OUTPUT_STATUS = 12,
  CONFIG_SET = 13,
  CONFIG_REPORT = 14,
  TELEMETRY = 15,
  PAIR_REVOKE_ACK = 16
};

struct Frame {
  MessageType type = MessageType::PING;
  uint32_t nodeId = 0;
  uint8_t address = 0;
  uint16_t sequence = 0;
  uint8_t length = 0;
  uint8_t payload[MAX_PAYLOAD] = {0};
};

uint16_t crc16(const uint8_t* data, size_t length);
bool encode(const Frame& frame, uint8_t* out, size_t capacity, size_t& written);
bool decode(const uint8_t* data, size_t length, Frame& frame);
const char* messageTypeName(MessageType type);
}
