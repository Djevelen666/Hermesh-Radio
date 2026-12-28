#include "HM_InstallReset.h"
#include <WiFi.h>
#include <esp_random.h>
#include <esp_wifi.h>

namespace {
constexpr const char* marker="/hm_reset_pending";
constexpr const char* identityPath="/hm_install_id";

bool keepAsset(const String& path) {
  return path==marker || path=="/index.html" || path=="/app.js" ||
         path=="/style.css" || path=="/qrcode.js" || path=="/qrcode-generator-LICENSE.txt" ||
         path=="/hm_tls_cert.pem" || path=="/hm_tls_key.pem";
}

bool eraseDirectory(fs::FS& fs,const String& path) {
  for(;;) {
    File directory=fs.open(path);
    if(!directory || !directory.isDirectory()) return false;
    String next;
    bool subdirectory=false;
    for(File entry=directory.openNextFile();entry;entry=directory.openNextFile()) {
      next=entry.path();
      subdirectory=entry.isDirectory();
      if(!keepAsset(next)) break;
      next="";
    }
    directory.close();
    if(!next.length()) return true;
    if(subdirectory) {
      if(!eraseDirectory(fs,next) || !fs.rmdir(next.c_str())) return false;
    } else if(!fs.remove(next.c_str())) return false;
  }
}
}

String HMInstall::newToken() {
  uint8_t bytes[16];
  esp_fill_random(bytes,sizeof(bytes));
  char text[33]={};
  for(size_t i=0;i<sizeof(bytes);i++) snprintf(text+2*i,3,"%02x",(unsigned)bytes[i]);
  return text;
}

String HMInstall::identity(fs::FS& fs) {
  File file=fs.open(identityPath);
  if(file) {
    String previous=file.readStringUntil('\n');
    previous.trim();
    file.close();
    if(previous.length()==32 && previous.indexOf('"')<0 && previous.indexOf('\\')<0) return previous;
  }
  const String id=newToken();
  file=fs.open(identityPath,"w");
  if(!file) return "";
  const bool written=file.print(id)==id.length();
  file.close();
  return written?id:"";
}

bool HMInstall::armReset(fs::FS& fs) {
  File file=fs.open(marker,"w");
  if(!file) return false;
  const bool saved=file.print("reset")==5;
  file.close();
  if(!saved) fs.remove(marker);
  return saved;
}

bool HMInstall::finishReset(fs::FS& fs) {
  if(!fs.exists(marker)) return true;
  Serial.println(F("Hermesh-installatie wissen"));
  if(!eraseDirectory(fs,"/")) return false;
  WiFi.persistent(true);
  if(!WiFi.mode(WIFI_STA)) return false;
  wifi_config_t empty={};
  if(esp_wifi_set_storage(WIFI_STORAGE_FLASH)!=ESP_OK ||
     esp_wifi_set_config(WIFI_IF_STA,&empty)!=ESP_OK) return false;
  WiFi.mode(WIFI_OFF);
  return fs.remove(marker);
}
