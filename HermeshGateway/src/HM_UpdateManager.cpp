#include "HM_UpdateManager.h"
#include "HM_UpdatePublicKey.h"
#include "HM_Gateway.h"
#include <ArduinoJson.h>
#include <WiFi.h>
#include <Update.h>
#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <mbedtls/pk.h>
#include <mbedtls/sha256.h>
#include <string.h>
#include <time.h>

namespace {
constexpr char manifestUrl[] = "https://raw.githubusercontent.com/Djevelen666/Hermesh-Radio/main/updates/stable.json";
constexpr char signatureUrl[] = "https://raw.githubusercontent.com/Djevelen666/Hermesh-Radio/main/updates/stable.sig";
constexpr char releasePrefix[] = "https://raw.githubusercontent.com/Djevelen666/Hermesh-Radio/main/firmware/";
constexpr uint32_t checkIntervalMs = 6UL * 60UL * 60UL * 1000UL;
constexpr char autoPath[] = "/hm_update_auto.cfg";

struct HttpSink {
  String* text=nullptr;
  size_t limit=0, received=0;
  bool firmware=false, failed=false;
  mbedtls_sha256_context* hash=nullptr;
  HMUpdateManager* manager=nullptr;
};

esp_err_t onHttpEvent(esp_http_client_event_t* event) {
  if(event->event_id != HTTP_EVENT_ON_DATA || event->data_len <= 0) return ESP_OK;
  HttpSink* sink=(HttpSink*)event->user_data;
  if(!sink || esp_http_client_get_status_code(event->client)!=200 ||
     (size_t)event->data_len > sink->limit-sink->received) {
    if(sink) sink->failed=true;
    return ESP_FAIL;
  }
  const size_t count=(size_t)event->data_len;
  if(sink->firmware) {
    if(Update.write((uint8_t*)event->data,count)!=count ||
       mbedtls_sha256_update(sink->hash,(const unsigned char*)event->data,count)!=0) {
      sink->failed=true; return ESP_FAIL;
    }
    sink->received+=count;
    sink->manager->setProgress((uint8_t)(sink->received*100U/sink->limit));
  } else {
    if(!sink->text->concat((const char*)event->data,(unsigned int)count)) {
      sink->failed=true; return ESP_FAIL;
    }
    sink->received+=count;
  }
  return ESP_OK;
}

bool getHttps(const char* url,HttpSink& sink,String& error) {
  esp_http_client_config_t config={};
  config.url=url;
  config.crt_bundle_attach=esp_crt_bundle_attach;
  config.timeout_ms=15000;
  config.max_redirection_count=4;
  config.event_handler=onHttpEvent;
  config.user_data=&sink;
  esp_http_client_handle_t client=esp_http_client_init(&config);
  if(!client) {error="HTTPS-client kon niet starten";return false;}
  esp_http_client_set_header(client,"Accept-Encoding","identity");
  const esp_err_t result=esp_http_client_perform(client);
  const int status=esp_http_client_get_status_code(client);
  esp_http_client_cleanup(client);
  if(sink.failed || result!=ESP_OK || status!=200) {
    error=String("Download mislukt (HTTP ")+status+", code "+(int)result+")";
    return false;
  }
  if(!sink.received) {error="Leeg updatebestand";return false;}
  return true;
}

int compareVersion(const char* a,const char* b) {
  unsigned int av[3]={},bv[3]={};char tail=0;
  if(sscanf(a,"%u.%u.%u%c",&av[0],&av[1],&av[2],&tail)!=3 ||
     sscanf(b,"%u.%u.%u%c",&bv[0],&bv[1],&bv[2],&tail)!=3) return -2;
  for(int i=0;i<3;++i) if(av[i]!=bv[i]) return av[i]>bv[i]?1:-1;
  return 0;
}

int hexDigit(char c) {
  if(c>='0'&&c<='9')return c-'0';
  if(c>='a'&&c<='f')return c-'a'+10;
  if(c>='A'&&c<='F')return c-'A'+10;
  return -1;
}
bool parseHex(const String& hex,uint8_t* output,size_t bytes) {
  if(hex.length()!=bytes*2)return false;
  for(size_t i=0;i<bytes;++i) {
    int a=hexDigit(hex[2*i]),b=hexDigit(hex[2*i+1]);
    if(a<0||b<0)return false;
    output[i]=(uint8_t)((a<<4)|b);
  }
  return true;
}
String jsonEscape(const char* in) {
  String result;
  for(;*in;++in) { if(*in=='"'||*in=='\\')result+='\\'; if((uint8_t)*in>=32)result+=*in; }
  return result;
}
}

bool HMUpdateManager::begin(fs::FS& filesystem,HMGateway& gateway,const char* currentVersion) {
  _fs=&filesystem;_gateway=&gateway;_currentVersion=currentVersion;
  _lock=xSemaphoreCreateMutex();
  if(!_lock)return false;
  File file=filesystem.open(autoPath,"r");
  if(file) {_autoInstall=file.read()=='1';file.close();}
  _lastCheckAt=millis()-(checkIntervalMs-30000UL);
  return true;
}

bool HMUpdateManager::busy() const {
  if(!_lock)return false;
  xSemaphoreTake(_lock,portMAX_DELAY);
  bool result=_busy||_restartAt!=0;
  xSemaphoreGive(_lock);
  return result;
}

bool HMUpdateManager::beginManualUpload() {
  if(!_lock)return false;
  xSemaphoreTake(_lock,portMAX_DELAY);
  bool allowed=!_busy&&!_manualUpload&&!_restartAt;
  if(allowed)_manualUpload=true;
  xSemaphoreGive(_lock);
  return allowed;
}
void HMUpdateManager::endManualUpload() {
  if(!_lock)return;
  xSemaphoreTake(_lock,portMAX_DELAY);_manualUpload=false;xSemaphoreGive(_lock);
}

bool HMUpdateManager::start(Operation operation,bool automatic) {
  if(!_lock || WiFi.status()!=WL_CONNECTED || time(nullptr)<1700000000)return false;
  xSemaphoreTake(_lock,portMAX_DELAY);
  if(_busy || _manualUpload || _restartAt) {xSemaphoreGive(_lock);return false;}
  _busy=true;_operation=operation;_automaticOperation=automatic;_progress=0;_error[0]=0;
  strlcpy(_phase,"checking",sizeof(_phase));
  _lastCheckAt=millis();
  xSemaphoreGive(_lock);
  if(xTaskCreate(taskEntry,"hmUpdate",12288,this,1,nullptr)!=pdPASS) {
    report("error","Update-taak kon niet starten");
    xSemaphoreTake(_lock,portMAX_DELAY);_busy=false;_operation=Operation::None;xSemaphoreGive(_lock);
    return false;
  }
  return true;
}
bool HMUpdateManager::checkNow(){return start(Operation::Check);}
bool HMUpdateManager::installNow(){return start(Operation::Install);}

bool HMUpdateManager::safeForAutomaticRestart() const {
  if(!_gateway)return false;
  HMGateway::NodeRecord node;
  for(uint8_t i=0;i<64 && _gateway->getNode(i,node);++i) {
    if(!node.paired || node.revoked)continue;
    if(!node.lastSeen || millis()-node.lastSeen>=HMGateway::NODE_OFFLINE_MS ||
       (node.outputKnownMask&node.outputMask)!=node.outputMask ||
       node.outputPendingMask || node.outputStateMask)return false;
  }
  return true;
}

bool HMUpdateManager::setAutoInstall(bool enabled) {
  if(!_fs)return false;
  File file=_fs->open(autoPath,"w");
  if(!file)return false;
  bool saved=file.write((uint8_t)(enabled?'1':'0'))==1;
  file.flush();file.close();
  if(saved) {
    xSemaphoreTake(_lock,portMAX_DELAY);_autoInstall=enabled;xSemaphoreGive(_lock);
  }
  return saved;
}

void HMUpdateManager::poll() {
  uint32_t restartAt=0,lastCheckAt=0;bool available=false,autoInstall=false,busyNow=false,restartAutomatic=false;
  xSemaphoreTake(_lock,portMAX_DELAY);
  restartAt=_restartAt;restartAutomatic=_restartAutomatic;lastCheckAt=_lastCheckAt;available=_available;autoInstall=_autoInstall;busyNow=_busy;
  xSemaphoreGive(_lock);
  if(restartAt && (int32_t)(millis()-restartAt)>=0 &&
     (!restartAutomatic || safeForAutomaticRestart())) ESP.restart();
  if(restartAt)return;
  if(busyNow || WiFi.status()!=WL_CONNECTED || time(nullptr)<1700000000)return;
  if(autoInstall && available) {
    time_t now=time(nullptr);struct tm local={};localtime_r(&now,&local);
    int32_t day=local.tm_year*366+local.tm_yday;
    if(local.tm_hour==3 && day!=_lastAutoDay && safeForAutomaticRestart()) {
      _lastAutoDay=day;
      if(start(Operation::Install,true))return;
    }
  }
  if((uint32_t)(millis()-lastCheckAt)>=checkIntervalMs) checkNow();
}

void HMUpdateManager::report(const char* phase,const String& error,uint8_t progress) {
  xSemaphoreTake(_lock,portMAX_DELAY);
  strlcpy(_phase,phase,sizeof(_phase));
  error.toCharArray(_error,sizeof(_error));
  _progress=progress;
  xSemaphoreGive(_lock);
}
void HMUpdateManager::setProgress(uint8_t progress) {
  xSemaphoreTake(_lock,portMAX_DELAY);_progress=progress;xSemaphoreGive(_lock);
}

String HMUpdateManager::statusJson() const {
  char phase[20],availableVersion[20],error[128];
  bool available,autoInstall,busyNow;uint8_t progress;time_t checked;
  xSemaphoreTake(_lock,portMAX_DELAY);
  strlcpy(phase,_phase,sizeof(phase));strlcpy(availableVersion,_availableVersion,sizeof(availableVersion));
  strlcpy(error,_error,sizeof(error));available=_available;autoInstall=_autoInstall;
  busyNow=_busy;progress=_progress;checked=_lastChecked;
  xSemaphoreGive(_lock);
  String json="{\"currentVersion\":\""+String(_currentVersion)+"\",\"availableVersion\":\"";
  json+=jsonEscape(availableVersion);
  json+="\",\"available\":";json+=available?"true":"false";
  json+=",\"autoInstall\":";json+=autoInstall?"true":"false";
  json+=",\"autoReady\":";json+=safeForAutomaticRestart()?"true":"false";
  json+=",\"busy\":";json+=busyNow?"true":"false";
  json+=",\"phase\":\"";json+=phase;
  json+="\",\"progress\":";json+=String(progress);
  json+=",\"lastChecked\":";json+=String((uint32_t)checked);
  json+=",\"error\":\"";json+=jsonEscape(error);json+="\"}";
  return json;
}

bool HMUpdateManager::fetchManifest(Manifest& manifest,String& error) {
  String body,signatureHex;
  body.reserve(1024);signatureHex.reserve(160);
  HttpSink bodySink;bodySink.text=&body;bodySink.limit=2048;
  if(!getHttps(manifestUrl,bodySink,error))return false;
  HttpSink signatureSink;signatureSink.text=&signatureHex;signatureSink.limit=256;
  if(!getHttps(signatureUrl,signatureSink,error))return false;
  signatureHex.trim();
  if(signatureHex.length()<120 || signatureHex.length()>160 || (signatureHex.length()&1)) {
    error="Ongeldige manifesthandtekening";return false;
  }
  uint8_t signature[80]={};
  const size_t signatureLength=signatureHex.length()/2;
  if(!parseHex(signatureHex,signature,signatureLength)) {error="Ongeldige manifesthandtekening";return false;}
  uint8_t hash[32]={};
  if(mbedtls_sha256((const unsigned char*)body.c_str(),body.length(),hash,0)!=0) {
    error="Manifesthash mislukt";return false;
  }
  mbedtls_pk_context publicKey;mbedtls_pk_init(&publicKey);
  int parsed=mbedtls_pk_parse_public_key(&publicKey,(const unsigned char*)HM_UPDATE_PUBLIC_KEY,sizeof(HM_UPDATE_PUBLIC_KEY));
  int verified=parsed?parsed:mbedtls_pk_verify(&publicKey,MBEDTLS_MD_SHA256,hash,sizeof(hash),signature,signatureLength);
  mbedtls_pk_free(&publicKey);
  if(verified!=0) {error="Manifesthandtekening niet vertrouwd";return false;}

  JsonDocument document;
  if(deserializeJson(document,body) || document["schema"].as<int>()!=1 ||
     document["hardware"].as<String>()!="esp32s3-16mb") {
    error="Update is niet geschikt voor deze gateway";return false;
  }
  manifest.version=document["gatewayVersion"].as<String>();
  manifest.url=document["firmwareUrl"].as<String>();
  manifest.size=document["firmwareSize"].as<uint32_t>();
  String digest=document["firmwareSha256"].as<String>();
  const esp_partition_t* target=esp_ota_get_next_update_partition(nullptr);
  if(!target || ESP.getFlashChipSize()<16UL*1024UL*1024UL ||
     compareVersion(manifest.version.c_str(),_currentVersion)==-2 ||
     !manifest.url.startsWith(releasePrefix) || manifest.url.indexOf('?',sizeof(releasePrefix))>=0 ||
     !manifest.size || manifest.size>target->size || !parseHex(digest,manifest.digest,32)) {
    error="Updategegevens ongeldig of OTA-partitie ontbreekt";return false;
  }
  return true;
}

bool HMUpdateManager::downloadFirmware(const Manifest& manifest,String& error) {
  const esp_partition_t* target=esp_ota_get_next_update_partition(nullptr);
  if(!target || manifest.size>target->size ||
     !Update.begin(manifest.size,U_FLASH,-1,LOW,target->label)) {
    error=String("OTA starten mislukt: ")+Update.errorString();return false;
  }
  mbedtls_sha256_context hash;mbedtls_sha256_init(&hash);
  if(mbedtls_sha256_starts(&hash,0)!=0) {
    mbedtls_sha256_free(&hash);Update.abort();error="Firmwarehash starten mislukt";return false;
  }
  HttpSink sink;sink.firmware=true;sink.limit=manifest.size;sink.hash=&hash;sink.manager=this;
  bool downloaded=getHttps(manifest.url.c_str(),sink,error);
  uint8_t digest[32]={};
  if(downloaded && sink.received==manifest.size && mbedtls_sha256_finish(&hash,digest)==0) {
    uint8_t difference=0;
    for(size_t i=0;i<sizeof(digest);++i) difference|=digest[i]^manifest.digest[i];
    if(difference) {error="Firmwarehash komt niet overeen";downloaded=false;}
  } else if(downloaded) {error="Firmware onvolledig";downloaded=false;}
  mbedtls_sha256_free(&hash);
  if(!downloaded) {Update.abort();return false;}
  if(!Update.end(false) || !Update.isFinished()) {
    error=String("Firmwarecontrole mislukt: ")+Update.errorString();Update.abort();return false;
  }
  return true;
}

void HMUpdateManager::taskEntry(void* context) {
  HMUpdateManager* self=(HMUpdateManager*)context;
  self->run();
  vTaskDelete(nullptr);
}
void HMUpdateManager::run() {
  Operation operation;
  bool automatic;
  xSemaphoreTake(_lock,portMAX_DELAY);operation=_operation;automatic=_automaticOperation;xSemaphoreGive(_lock);
  Manifest manifest;String error;
  const bool valid=fetchManifest(manifest,error);
  const int order=valid?compareVersion(manifest.version.c_str(),_currentVersion):0;
  if(valid) {
    xSemaphoreTake(_lock,portMAX_DELAY);
    _available=order>0;
    if(_available)manifest.version.toCharArray(_availableVersion,sizeof(_availableVersion));
    else _availableVersion[0]=0;
    _lastChecked=time(nullptr);
    xSemaphoreGive(_lock);
  }
  if(!valid) report("error",error);
  else if(order<=0) report("current");
  else if(operation==Operation::Check) report("available");
  else {
    report("downloading");
    if(downloadFirmware(manifest,error)) {
      report("restarting","",100);
      xSemaphoreTake(_lock,portMAX_DELAY);_restartAutomatic=automatic;_restartAt=millis()+3000UL;xSemaphoreGive(_lock);
    } else report("error",error);
  }
  xSemaphoreTake(_lock,portMAX_DELAY);_busy=false;_operation=Operation::None;xSemaphoreGive(_lock);
}
