#pragma once
#include <Arduino.h>
#include <FS.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
class HMGateway;

class HMUpdateManager {
public:
  bool begin(fs::FS& filesystem, HMGateway& gateway, const char* currentVersion);
  void poll();
  bool checkNow();
  bool installNow();
  bool setAutoInstall(bool enabled);
  bool busy() const;
  bool beginManualUpload();
  void endManualUpload();
  String statusJson() const;
  void setProgress(uint8_t progress);

private:
  enum class Operation : uint8_t { None, Check, Install };
  struct Manifest {
    String version;
    String url;
    uint32_t size=0;
    uint8_t digest[32]={};
  };
  static void taskEntry(void* context);
  void run();
  bool start(Operation operation, bool automatic=false);
  bool safeForAutomaticRestart() const;
  bool fetchManifest(Manifest& manifest, String& error);
  bool downloadFirmware(const Manifest& manifest, String& error);
  void report(const char* phase, const String& error="", uint8_t progress=0);

  fs::FS* _fs=nullptr;
  HMGateway* _gateway=nullptr;
  const char* _currentVersion=nullptr;
  mutable SemaphoreHandle_t _lock=nullptr;
  Operation _operation=Operation::None;
  bool _busy=false, _manualUpload=false, _available=false, _autoInstall=false, _automaticOperation=false, _restartAutomatic=false;
  uint8_t _progress=0;
  char _phase[20]="idle", _availableVersion[20]={}, _error[128]={};
  uint32_t _lastCheckAt=0, _restartAt=0;
  time_t _lastChecked=0;
  int32_t _lastAutoDay=-1;
};
