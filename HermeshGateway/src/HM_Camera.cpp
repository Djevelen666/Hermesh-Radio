#include "HM_Camera.h"
#include <ArduinoJson.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <esp_heap_caps.h>
#include <ctype.h>

namespace {
constexpr char CONFIG_PATH[]="/hm_camera.cfg";
constexpr char TEMP_PATH[]="/hm_camera.tmp";
constexpr size_t MAX_JPEG=160*1024;
constexpr uint32_t FRAME_MS=5000;

bool privateIp(const String& text) {
  IPAddress ip;
  if(!ip.fromString(text)) return false;
  return ip[0]==10 || (ip[0]==172 && ip[1]>=16 && ip[1]<=31) ||
         (ip[0]==192 && ip[1]==168);
}
bool safeText(const String& text,size_t maxLength) {
  if(!text.length() || text.length()>maxLength) return false;
  for(size_t i=0;i<text.length();++i) if((unsigned char)text[i]<32 || text[i]==127) return false;
  return true;
}
bool safeToken(const String& text) {
  if(!text.length() || text.length()>128) return false;
  for(size_t i=0;i<text.length();++i) if(!isalnum((unsigned char)text[i])) return false;
  return true;
}
}

bool HMCamera::begin(fs::FS& filesystem) {
  _fs=&filesystem;
  _lock=xSemaphoreCreateMutex();
  if(!_lock) return false;
  File file=filesystem.open(CONFIG_PATH,"r");
  if(file) {
    JsonDocument document;
    if(!deserializeJson(document,file)) {
      Config saved{document["name"].as<String>(),document["ip"].as<String>(),
                   document["user"].as<String>(),document["password"].as<String>()};
      if(safeText(saved.name,40) && privateIp(saved.ip) &&
         safeText(saved.user,40) && safeText(saved.password,128)) _config=saved;
    }
    file.close();
  }
  return xTaskCreatePinnedToCore(taskEntry,"camera",8192,this,1,nullptr,0)==pdPASS;
}

bool HMCamera::saveConfig(const Config& next) {
  File file=_fs->open(TEMP_PATH,"w");
  if(!file) return false;
  JsonDocument document;
  document["name"]=next.name;document["ip"]=next.ip;
  document["user"]=next.user;document["password"]=next.password;
  const bool written=serializeJson(document,file)>0;
  file.flush();file.close();
  if(!written) { _fs->remove(TEMP_PATH);return false; }
  const bool had=_fs->exists(CONFIG_PATH);
  if(had) {
    _fs->remove("/hm_camera.bak");
    if(!_fs->rename(CONFIG_PATH,"/hm_camera.bak")) { _fs->remove(TEMP_PATH);return false; }
  }
  if(!_fs->rename(TEMP_PATH,CONFIG_PATH)) {
    if(had) _fs->rename("/hm_camera.bak",CONFIG_PATH);
    _fs->remove(TEMP_PATH);return false;
  }
  if(had) _fs->remove("/hm_camera.bak");
  return true;
}

bool HMCamera::configure(const String& name,const String& ip,const String& user,const String& password,String& error) {
  Config next{name,ip,user,password};
  next.name.trim();next.ip.trim();next.user.trim();
  if(!safeText(next.name,40) || !privateIp(next.ip) || !safeText(next.user,40)) {
    error="Naam, lokaal IP-adres of gebruiker ongeldig";return false;
  }
  xSemaphoreTake(_lock,portMAX_DELAY);
  if(!next.password.length()) next.password=_config.password;
  xSemaphoreGive(_lock);
  if(!safeText(next.password,128)) {error="Voer een camerawachtwoord in";return false;}
  if(!saveConfig(next)) {error="Camerainstellingen niet opgeslagen";return false;}
  xSemaphoreTake(_lock,portMAX_DELAY);
  _config=next;_token="";_tokenUntil=0;_error="";_lastFrame=0;_refresh=true;
  if(_image) {heap_caps_free(_image);_image=nullptr;_imageSize=0;}
  xSemaphoreGive(_lock);
  return true;
}

bool HMCamera::remove(String& error) {
  if(_fs->exists(CONFIG_PATH) && !_fs->remove(CONFIG_PATH)) {error="Camera kon niet worden verwijderd";return false;}
  _fs->remove("/hm_camera.bak");
  xSemaphoreTake(_lock,portMAX_DELAY);
  _config=Config();_token="";_tokenUntil=0;_viewUntil=0;_error="";_loading=false;
  if(_image) {heap_caps_free(_image);_image=nullptr;_imageSize=0;}
  _lastFrame=0;
  xSemaphoreGive(_lock);
  return true;
}

String HMCamera::configJson() {
  xSemaphoreTake(_lock,portMAX_DELAY);
  JsonDocument document;
  document["configured"]=_config.password.length()>0;
  document["name"]=_config.name;document["ip"]=_config.ip;
  document["user"]=_config.user;document["hasPassword"]=_config.password.length()>0;
  String result;serializeJson(document,result);
  xSemaphoreGive(_lock);
  return result;
}

String HMCamera::statusJson() {
  xSemaphoreTake(_lock,portMAX_DELAY);
  JsonDocument document;
  document["configured"]=_config.password.length()>0;
  document["name"]=_config.name;
  document["ready"]=_imageSize>0 && (uint32_t)(millis()-_lastFrame)<30000UL;
  document["loading"]=_loading;
  document["error"]=_error;
  document["frameAgeMs"]=_lastFrame?(uint32_t)(millis()-_lastFrame):0;
  String result;serializeJson(document,result);
  xSemaphoreGive(_lock);
  return result;
}

void HMCamera::view() {
  xSemaphoreTake(_lock,portMAX_DELAY);
  _viewUntil=millis()+15000UL;
  if(!_lastFrame || (uint32_t)(millis()-_lastFrame)>=FRAME_MS) _refresh=true;
  xSemaphoreGive(_lock);
}

bool HMCamera::lockSnapshot(const uint8_t*& bytes,size_t& size) {
  xSemaphoreTake(_lock,portMAX_DELAY);
  if(!_image || !_imageSize) {xSemaphoreGive(_lock);return false;}
  bytes=_image;size=_imageSize;return true;
}
void HMCamera::unlockSnapshot() {xSemaphoreGive(_lock);}

bool HMCamera::login(const Config& config,String& token,uint32_t& expires,String& error) {
  WiFiClient client;HTTPClient http;
  const String url="http://"+config.ip+"/cgi-bin/api.cgi?cmd=Login";
  if(!http.begin(client,url)) {error="Camera niet bereikbaar";return false;}
  http.setTimeout(5000);
  http.addHeader("Content-Type","application/json");
  JsonDocument request;
  JsonObject command=request.to<JsonArray>().add<JsonObject>();
  command["cmd"]="Login";
  JsonObject login=command["param"]["User"].to<JsonObject>();
  login["Version"]="0";login["userName"]=config.user;login["password"]=config.password;
  String body;serializeJson(request,body);
  int status=http.POST(body);
  if(status!=200 || http.getSize()>4096) {http.end();error="Camera-aanmelding mislukt";return false;}
  String response=http.getString();http.end();
  if(response.length()>4096) {error="Camera-antwoord te groot";return false;}
  JsonDocument result;
  if(deserializeJson(result,response) || result[0]["code"].as<int>()!=0) {
    error="Camera weigert de aanmelding";return false;
  }
  token=result[0]["value"]["Token"]["name"].as<String>();
  if(!safeToken(token)) {error="Camera gaf geen geldig sessietoken";return false;}
  uint32_t lease=result[0]["value"]["Token"]["leaseTime"].as<uint32_t>();
  expires=millis()+(lease>60?lease-30:30)*1000UL;
  return true;
}

bool HMCamera::fetch(const Config& config,uint8_t*& image,size_t& size,String& error) {
  if(WiFi.status()!=WL_CONNECTED) {error="Gateway heeft geen wifi";return false;}
  String token;uint32_t until;
  xSemaphoreTake(_lock,portMAX_DELAY);token=_token;until=_tokenUntil;xSemaphoreGive(_lock);
  if(!token.length() || (int32_t)(millis()-until)>=0) {
    if(!login(config,token,until,error)) return false;
    xSemaphoreTake(_lock,portMAX_DELAY);_token=token;_tokenUntil=until;xSemaphoreGive(_lock);
  }
  WiFiClient client;HTTPClient http;
  const String url="http://"+config.ip+"/cgi-bin/api.cgi?cmd=Snap&channel=0&rs=hermesh&width=640&height=480&token="+token;
  if(!http.begin(client,url)) {error="Camera niet bereikbaar";return false;}
  http.setTimeout(5000);
  const int status=http.GET();
  const int expected=http.getSize();
  if(status!=200 || expected>(int)MAX_JPEG) {
    http.end();error=status==200?"Camerabeeld te groot":"Camera gaf geen beeld";return false;
  }
  const uint32_t caps=psramFound()?MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT:MALLOC_CAP_8BIT;
  uint8_t* buffer=static_cast<uint8_t*>(heap_caps_malloc(MAX_JPEG,caps));
  if(!buffer) {http.end();error="Te weinig geheugen voor camerabeeld";return false;}
  WiFiClient* stream=http.getStreamPtr();
  size_t used=0;uint32_t last=millis();
  while(used<MAX_JPEG && (expected<0 || used<(size_t)expected)) {
    int available=stream->available();
    if(available>0) {
      const size_t count=min((size_t)available,MAX_JPEG-used);
      int received=stream->readBytes(buffer+used,count);
      if(received<=0) break;
      used+=received;last=millis();
    } else if((uint32_t)(millis()-last)>2000UL || !http.connected()) break;
    else delay(10);
  }
  http.end();
  if(used<4 || buffer[0]!=0xFF || buffer[1]!=0xD8 || buffer[used-2]!=0xFF || buffer[used-1]!=0xD9 ||
     (expected>=0 && used!=(size_t)expected)) {
    heap_caps_free(buffer);error="Camera stuurde geen volledig JPEG-beeld";return false;
  }
  image=buffer;size=used;return true;
}

void HMCamera::taskEntry(void* context) {static_cast<HMCamera*>(context)->run();}
void HMCamera::run() {
  for(;;) {
    xSemaphoreTake(_lock,portMAX_DELAY);
    const uint32_t now=millis();
    bool due=_config.password.length() && (int32_t)(_viewUntil-now)>0 &&
             (_refresh || !_lastAttempt || (uint32_t)(now-_lastAttempt)>=FRAME_MS);
    Config config=_config;
    if(due) {_lastAttempt=now;_refresh=false;_loading=true;}
    xSemaphoreGive(_lock);
    if(due) {
      uint8_t* image=nullptr;size_t size=0;String error;
      bool ok=fetch(config,image,size,error);
      xSemaphoreTake(_lock,portMAX_DELAY);
      if(config.ip==_config.ip && config.user==_config.user && config.password==_config.password) {
        _error=ok?"":error;
        if(ok) {
          if(_image) heap_caps_free(_image);
          _image=image;_imageSize=size;_lastFrame=millis();image=nullptr;
        } else _tokenUntil=0;
      }
      _loading=false;
      xSemaphoreGive(_lock);
      if(image) heap_caps_free(image);
    }
    vTaskDelay(pdMS_TO_TICKS(200));
  }
}
