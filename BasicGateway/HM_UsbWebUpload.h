#pragma once
#include <Arduino.h>
#include <FS.h>
#include <mbedtls/md.h>

// Alleen de drie openbare webbestanden kunnen via de fysieke USB-poort worden bijgewerkt.
class HMUsbWebUpload {
public:
  bool active() const { return receiving; }
  void start(fs::FS& fs,const String& command);
  void accept(uint8_t byte);
  void poll();
private:
  fs::FS* storage=nullptr;
  File file;
  mbedtls_md_context_t hash;
  bool receiving=false;
  size_t remaining=0,used=0;
  uint8_t blockCount=0;
  uint32_t lastByte=0;
  uint8_t expected[32],buffer[512];
  String destination;
  void finish(bool success);
};
