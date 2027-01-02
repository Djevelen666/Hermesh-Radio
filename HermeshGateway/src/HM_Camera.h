#pragma once
#include <Arduino.h>
#include <FS.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

// One local camera. Still images are cached by a background task; MJPEG is
// relayed by a separate TLS worker so the radio/web loop stays responsive.
class HMCamera {
public:
  struct StreamTarget { String url,user,password;uint32_t revision=0; };
  bool begin(fs::FS& filesystem);
  bool configure(const String& type,const String& name,const String& ip,const String& url,
                 const String& user,const String& password,String& error);
  bool remove(String& error);
  String statusJson();
  String configJson();
  void view();
  bool consumeStreamKey(const String& key,StreamTarget& target);
  bool streamAllowed(uint32_t revision);
  bool lockSnapshot(const uint8_t*& bytes,size_t& size);
  void unlockSnapshot();
private:
  struct Config { String type="reolink",name,ip,url,user,password; };
  static void taskEntry(void* context);
  void run();
  bool saveConfig(const Config& next);
  bool fetch(const Config& config,uint8_t*& image,size_t& size,String& error);
  bool login(const Config& config,String& token,uint32_t& expires,String& error);
  fs::FS* _fs=nullptr;
  SemaphoreHandle_t _lock=nullptr;
  Config _config;
  String _token,_error;
  String _streamKey;
  uint32_t _streamKeyUntil=0,_streamRevision=0;
  uint32_t _tokenUntil=0,_viewUntil=0,_lastAttempt=0,_lastFrame=0;
  uint8_t* _image=nullptr;
  size_t _imageSize=0;
  bool _refresh=false,_loading=false;
};
