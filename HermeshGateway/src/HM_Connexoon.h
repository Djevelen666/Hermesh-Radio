#pragma once

#include <Arduino.h>
#include <FS.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>

// Connexoon network work runs outside the LoRa/web loop. The token is never
// included in status responses or diagnostics.
class HMConnexoon {
public:
  bool begin(fs::FS& filesystem);
  String statusJson();
  String devicesJson();
  bool configure(const String& ip, const String& pin, const String& token, String& error);
  bool requestRefresh();
  bool requestCapabilityDiagnostic();
  bool queueCommand(const String& deviceUrl, const String& action, int position, bool slow, String& error);

private:
  static constexpr uint8_t MAX_SHUTTERS = 24;
  struct Config { String ip, pin, token; };
  struct Shutter {
    String url, label;
    int closure = -1;
    bool available = false, canOpen = false, canClose = false;
    bool canStop = false, canPosition = false, canSlow = false;
    bool canSlowClosure = false, canSlowPosition = false;
    String openCommand, closeCommand;
  };
  struct Command { char url[128]; char name[32]; int position; };

  fs::FS* _fs = nullptr;
  SemaphoreHandle_t _lock = nullptr;
  QueueHandle_t _commands = nullptr;
  Config _config;
  Shutter _shutters[MAX_SHUTTERS];
  uint8_t _count = 0;
  String _error, _lastCommandError;
  bool _refreshRequested = false, _diagnosticRequested = false, _ready = false;
  uint32_t _lastSync = 0;
  uint32_t _lastCommandErrorMs = 0;

  bool saveConfig(const Config& next);
  static void taskEntry(void* context);
  void run();
  bool fetchDevices(const Config& config, Shutter* found, uint8_t& count, String& error, bool diagnostic);
  bool execute(const Config& config, const Command& command, String& error);
};
