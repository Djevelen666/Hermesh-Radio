#include "HM_Connexoon.h"
#include "HM_OverkizRootCA.h"
#include <ArduinoJson.h>
#include <WiFi.h>
#include <esp_http_client.h>
#include <esp_heap_caps.h>
#include <ctype.h>
#include <string.h>

namespace {
constexpr char CONFIG_PATH[]="/hm_connexoon.cfg";
constexpr char TEMP_PATH[]="/hm_connexoon.tmp";
constexpr char API_PATH[]="/enduser-mobile-web/1/enduserAPI";
constexpr size_t MAX_DEVICE_RESPONSE=2*1024*1024;
constexpr size_t MAX_COMMAND_RESPONSE=32*1024;
constexpr uint32_t REFRESH_MS=60000;
constexpr uint32_t COMMAND_REFRESH_DELAY_MS=8000;
constexpr uint32_t FAILED_REFRESH_RETRY_MS=10000;
constexpr uint32_t CACHED_DEVICES_MS=120000;

struct HttpBody {
  explicit HttpBody(size_t maximum):limit(maximum) {}
  HttpBody(const HttpBody&)=delete;
  HttpBody& operator=(const HttpBody&)=delete;
  ~HttpBody() { heap_caps_free(text); }

  bool append(const char* bytes,size_t count) {
    if(count>limit-length) { overflow=true; return false; }
    const size_t needed=length+count+1;
    if(needed>capacity) {
      size_t next=capacity?capacity:8192;
      while(next<needed && next<limit+1) next*=2;
      if(next>limit+1) next=limit+1;
      const uint32_t caps=psramFound() ? MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT : MALLOC_CAP_8BIT;
      char* grown=static_cast<char*>(heap_caps_realloc(text,next,caps));
      if(!grown) { noMemory=true; return false; }
      text=grown;
      capacity=next;
    }
    memcpy(text+length,bytes,count);
    length+=count;
    text[length]='\0';
    return true;
  }

  char* text=nullptr;
  size_t length=0;
  size_t capacity=0;
  const size_t limit;
  bool overflow=false;
  bool noMemory=false;
};

esp_err_t onHttpEvent(esp_http_client_event_t* event) {
  if(event->event_id!=HTTP_EVENT_ON_DATA || event->data_len<=0) return ESP_OK;
  HttpBody* sink=static_cast<HttpBody*>(event->user_data);
  return sink && sink->append(static_cast<const char*>(event->data),(size_t)event->data_len)
    ? ESP_OK : ESP_FAIL;
}

bool validPin(const String& pin) {
  if(pin.length()!=14) return false;
  for(int i=0;i<14;i++)
    if((i==4||i==9) ? pin[i]!='-' : !isdigit((unsigned char)pin[i])) return false;
  return true;
}

bool validIp(const String& text) {
  IPAddress ip;
  return ip.fromString(text) && ip[0]!=0 && ip[0]!=127 && ip[0]<224;
}

bool validToken(const String& token) {
  if(token.length()<16 || token.length()>256) return false;
  for(size_t i=0;i<token.length();i++)
    if(!isalnum((unsigned char)token[i]) && token[i]!='-' && token[i]!='_' && token[i]!='.') return false;
  return true;
}

bool request(const String& ip,const String& pin,const String& token,
             const char* path,const String* payload,
             HttpBody& answer,String& error) {
  if(WiFi.status()!=WL_CONNECTED) { error="Gateway heeft geen wifi"; return false; }
  String url=String("https://")+ip+":8443"+API_PATH+path;
  String commonName=pin+".local";
  String authorization=String("Bearer ")+token;
  esp_http_client_config_t config={};
  config.url=url.c_str();
  config.cert_pem=HM_OVERKIZ_ROOT_CA;
  config.common_name=commonName.c_str();
  config.timeout_ms=9000;
  config.event_handler=onHttpEvent;
  config.user_data=&answer;
  for(uint8_t attempt=0;attempt<2;attempt++) {
    esp_http_client_handle_t client=esp_http_client_init(&config);
    if(!client) { error="HTTPS-client kon niet starten"; return false; }
    esp_http_client_set_header(client,"Authorization",authorization.c_str());
    esp_http_client_set_header(client,"Accept","application/json");
    esp_http_client_set_header(client,"Accept-Encoding","identity");
    if(payload) {
      esp_http_client_set_method(client,HTTP_METHOD_POST);
      esp_http_client_set_header(client,"Content-Type","application/json");
      esp_http_client_set_post_field(client,payload->c_str(),payload->length());
    }
    const esp_err_t result=esp_http_client_perform(client);
    const int status=esp_http_client_get_status_code(client);
    const int socketError=esp_http_client_get_errno(client);
    int tlsError=0,tlsFlags=0;
    esp_http_client_get_and_clear_last_tls_error(client,&tlsError,&tlsFlags);
    esp_http_client_cleanup(client);
    if(answer.overflow) { error="Somfy-antwoord groter dan 2 MB"; return false; }
    if(answer.noMemory) { error="Onvoldoende geheugen voor Somfy-antwoord"; return false; }
    if(result==ESP_ERR_HTTP_CONNECT) {
      Serial.printf("Connexoon HTTPS-connect faalt: poging=%u socket=%d tls=%d flags=0x%X wifi=%d rssi=%d vrij=%u grootste=%u\n",
        (unsigned)(attempt+1),socketError,tlsError,tlsFlags,(int)WiFi.status(),WiFi.RSSI(),
        (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),
        (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT));
      if(tlsFlags) { error="Connexoon TLS-certificaat ongeldig"; return false; }
      // CONNECT faalt voordat een POST-body verstuurd wordt; één retry dupliceert geen rolluikopdracht.
      if(attempt==0) {
        answer.length=0;
        if(answer.text) answer.text[0]='\0';
        // 0x7F00: TLS-geheugen tekort. Geef de inkomende HTTPS-sessie tijd om te sluiten.
        delay(tlsError==0x7F00?1500:350);
        continue;
      }
      error="Connexoon HTTPS-verbinding mislukt";
      return false;
    }
    if(result!=ESP_OK) { error=String("Connexoon HTTPS-fout ")+(int)result; return false; }
    if(status==401 || status==403) { error="Somfy-token geweigerd"; return false; }
    if(status<200 || status>=300) { error=String("Somfy API HTTP ")+status; return false; }
    return true;
  }
  return false;
}
}

bool HMConnexoon::begin(fs::FS& filesystem) {
  Serial.printf("Connexoon: PSRAM %u KB\n",(unsigned)(ESP.getPsramSize()/1024));
  _fs=&filesystem;
  _lock=xSemaphoreCreateMutex();
  _commands=xQueueCreate(12,sizeof(Command));
  if(!_lock || !_commands) return false;
  File file=filesystem.open(CONFIG_PATH,"r");
  if(!file && filesystem.exists("/hm_connexoon.bak")) {
    filesystem.rename("/hm_connexoon.bak",CONFIG_PATH);
    file=filesystem.open(CONFIG_PATH,"r");
  }
  if(file) {
    Config saved;
    saved.ip=file.readStringUntil('\n');
    saved.pin=file.readStringUntil('\n');
    saved.token=file.readStringUntil('\n');
    file.close();
    saved.ip.trim(); saved.pin.trim(); saved.token.trim();
    if(validIp(saved.ip) && validPin(saved.pin) && validToken(saved.token)) {
      _config=saved;
      _refreshRequested=true;
    }
  }
  return xTaskCreatePinnedToCore(taskEntry,"connexoon",16384,this,1,nullptr,0)==pdPASS;
}

bool HMConnexoon::saveConfig(const Config& next) {
  if(!_fs) return false;
  File file=_fs->open(TEMP_PATH,"w");
  if(!file) return false;
  bool ok=file.println(next.ip)>0 && file.println(next.pin)>0 && file.println(next.token)>0;
  file.flush(); file.close();
  if(!ok) { _fs->remove(TEMP_PATH); return false; }
  // Keep the old credential if replacing the file fails.
  if(_fs->exists("/hm_connexoon.bak")) _fs->remove("/hm_connexoon.bak");
  if(_fs->exists(CONFIG_PATH) && !_fs->rename(CONFIG_PATH,"/hm_connexoon.bak")) return false;
  if(!_fs->rename(TEMP_PATH,CONFIG_PATH)) {
    _fs->rename("/hm_connexoon.bak",CONFIG_PATH);
    return false;
  }
  _fs->remove("/hm_connexoon.bak");
  return true;
}

bool HMConnexoon::configure(const String& ip,const String& pin,const String& token,String& error) {
  Config next{ip,pin,token};
  next.ip.trim(); next.pin.trim(); next.token.trim();
  if(!validIp(next.ip) || !validPin(next.pin)) { error="Ongeldig IP-adres of box-PIN"; return false; }
  xSemaphoreTake(_lock,portMAX_DELAY);
  if(!next.token.length()) next.token=_config.token;
  xSemaphoreGive(_lock);
  if(!validToken(next.token)) { error="Voer een geldig Somfy-token in"; return false; }
  if(!saveConfig(next)) { error="Connexoon-instellingen niet opgeslagen"; return false; }
  xSemaphoreTake(_lock,portMAX_DELAY);
  _config=next;
  _ready=false;
  _count=0;
  _lastSync=0;
  _error="";
  _lastCommandError="";
  _lastCommandErrorMs=0;
  _refreshRequested=true;
  xQueueReset(_commands);
  xSemaphoreGive(_lock);
  return true;
}

String HMConnexoon::statusJson() {
  xSemaphoreTake(_lock,portMAX_DELAY);
  JsonDocument data;
  data["configured"]=_config.token.length()>0;
  data["ip"]=_config.ip;
  data["pin"]=_config.pin;
  data["hasToken"]=_config.token.length()>0;
  data["ready"]=_ready;
  data["error"]=_error;
  data["lastCommandError"]=_lastCommandError;
  data["lastCommandErrorAgeMs"]=_lastCommandErrorMs?(uint32_t)(millis()-_lastCommandErrorMs):0;
  data["lastSyncMs"]=_lastSync;
  String json;
  serializeJson(data,json);
  xSemaphoreGive(_lock);
  return json;
}

String HMConnexoon::devicesJson() {
  xSemaphoreTake(_lock,portMAX_DELAY);
  JsonDocument data;
  data["configured"]=_config.token.length()>0;
  data["ready"]=_ready;
  data["error"]=_error;
  data["lastCommandError"]=_lastCommandError;
  data["lastCommandErrorAgeMs"]=_lastCommandErrorMs?(uint32_t)(millis()-_lastCommandErrorMs):0;
  data["lastSyncMs"]=_lastSync;
  JsonArray devices=data["devices"].to<JsonArray>();
  for(uint8_t i=0;i<_count;i++) {
    const Shutter& shutter=_shutters[i];
    JsonObject item=devices.add<JsonObject>();
    item["url"]=shutter.url;
    item["label"]=shutter.label;
    item["closure"]=shutter.closure;
    item["available"]=shutter.available;
    item["canOpen"]=shutter.canOpen;
    item["canClose"]=shutter.canClose;
    item["canStop"]=shutter.canStop;
    item["canPosition"]=shutter.canPosition;
    item["canSlow"]=shutter.canSlow;
  }
  String json;
  serializeJson(data,json);
  xSemaphoreGive(_lock);
  return json;
}

bool HMConnexoon::requestRefresh() {
  xSemaphoreTake(_lock,portMAX_DELAY);
  bool configured=_config.token.length()>0;
  if(configured) _refreshRequested=true;
  xSemaphoreGive(_lock);
  return configured;
}

bool HMConnexoon::requestCapabilityDiagnostic() {
  xSemaphoreTake(_lock,portMAX_DELAY);
  const bool configured=_config.token.length()>0;
  if(configured) { _diagnosticRequested=true; _refreshRequested=true; }
  xSemaphoreGive(_lock);
  return configured;
}

bool HMConnexoon::queueCommand(const String& deviceUrl,const String& action,int position,bool slow,String& error) {
  Command command={};
  xSemaphoreTake(_lock,portMAX_DELAY);
  if(!_ready) { error="Connexoon-gegevens zijn niet actueel"; xSemaphoreGive(_lock); return false; }
  const Shutter* shutter=nullptr;
  for(uint8_t i=0;i<_count;i++) if(_shutters[i].url==deviceUrl) { shutter=&_shutters[i]; break; }
  if(!shutter || !shutter->available || deviceUrl.length()>=sizeof(command.url)) {
    error="Rolluik niet beschikbaar"; xSemaphoreGive(_lock); return false;
  }
  String name;
  if(action=="open" && shutter->canOpen) name=shutter->openCommand;
  else if(action=="close" && shutter->canClose) name=shutter->closeCommand;
  else if(action=="stop" && shutter->canStop) name="stop";
  else if(action=="position" && shutter->canPosition && position>=0 && position<=100) name="setClosure";
  if(!name.length()) { error="Actie niet ondersteund door dit rolluik"; xSemaphoreGive(_lock); return false; }
  if(slow) {
    if(!shutter->canSlow || action=="stop") {
      error="Stille modus niet ondersteund door dit rolluik"; xSemaphoreGive(_lock); return false;
    }
    const int closure=action=="open"?0:action=="close"?100:position;
    if((closure==0 && shutter->canSlowPosition) || !shutter->canSlowClosure) {
      name="setPositionAndLinearSpeed";
      position=100-closure;
    } else {
      name="setClosureAndLinearSpeed";
      position=closure;
    }
  }
  strlcpy(command.url,deviceUrl.c_str(),sizeof(command.url));
  strlcpy(command.name,name.c_str(),sizeof(command.name));
  command.position=(action=="position" || slow)?position:-1;
  xSemaphoreGive(_lock);
  if(xQueueSend(_commands,&command,0)!=pdTRUE) { error="Connexoon-wachtrij vol"; return false; }
  return true;
}

void HMConnexoon::taskEntry(void* context) { static_cast<HMConnexoon*>(context)->run(); }

void HMConnexoon::run() {
  uint32_t lastAttempt=0;
  uint32_t nextRefreshAt=0;
  for(;;) {
    Command command;
    if(xQueueReceive(_commands,&command,pdMS_TO_TICKS(250))==pdTRUE) {
      xSemaphoreTake(_lock,portMAX_DELAY);
      Config config=_config;
      xSemaphoreGive(_lock);
      String error;
      bool ok=execute(config,command,error);
      xSemaphoreTake(_lock,portMAX_DELAY);
      _lastCommandError=ok?"":error;
      _lastCommandErrorMs=ok?0:millis();
      _refreshRequested=true;
      xSemaphoreGive(_lock);
      nextRefreshAt=millis()+COMMAND_REFRESH_DELAY_MS;
    }
    xSemaphoreTake(_lock,portMAX_DELAY);
    Config config=_config;
    bool refresh=_refreshRequested;
    bool diagnostic=_diagnosticRequested;
    bool due=(uint32_t)(millis()-lastAttempt)>=REFRESH_MS;
    bool canRefresh=!nextRefreshAt || (int32_t)(millis()-nextRefreshAt)>=0;
    if(config.token.length() && (refresh || due) && canRefresh) {
      _refreshRequested=false; _diagnosticRequested=false;
    }
    xSemaphoreGive(_lock);
    if(!config.token.length() || (!refresh && !due) || !canRefresh) continue;
    lastAttempt=millis();
    Shutter found[MAX_SHUTTERS];
    uint8_t count=0;
    String error;
    bool ok=fetchDevices(config,found,count,error,diagnostic);
    if(diagnostic) {
      uint8_t slowCount=0;
      if(ok) for(uint8_t i=0;i<count;i++) if(found[i].canSlow) slowCount++;
      Serial.print(F("SOMFY CAP uitlezen "));
      Serial.print(ok?F("geslaagd, rolluiken="):F("mislukt, rolluiken="));
      Serial.print(count);Serial.print(F(" stil="));Serial.println(slowCount);
    }
    xSemaphoreTake(_lock,portMAX_DELAY);
    // A changed configuration must never be overwritten by an in-flight reply.
    if(config.ip==_config.ip && config.pin==_config.pin && config.token==_config.token) {
      // Een enkele HTTPS-fout mag de laatst bekende rolluiken niet direct blokkeren.
      _ready=ok || (_lastSync && (uint32_t)(millis()-_lastSync)<CACHED_DEVICES_MS);
      _error=ok?"":error;
      if(ok) {
        _count=count;
        for(uint8_t i=0;i<count;i++) _shutters[i]=found[i];
        _lastSync=millis();
      }
      else {
        _refreshRequested=true;
        nextRefreshAt=millis()+FAILED_REFRESH_RETRY_MS;
      }
    }
    xSemaphoreGive(_lock);
  }
}

bool HMConnexoon::fetchDevices(const Config& config,Shutter* found,uint8_t& count,String& error,bool diagnostic) {
  HttpBody body(MAX_DEVICE_RESPONSE);
  if(!request(config.ip,config.pin,config.token,"/setup/devices",nullptr,body,error)) return false;
  JsonDocument filter;
  JsonObject item=filter.to<JsonArray>().add<JsonObject>();
  item["deviceURL"]=true;
  item["label"]=true;
  item["available"]=true;
  item["definition"]["uiClass"]=true;
  item["definition"]["commands"][0]["commandName"]=true;
  item["definition"]["commands"][0]["nparams"]=true;
  item["states"][0]["name"]=true;
  item["states"][0]["value"]=true;
  JsonDocument document;
  DeserializationError parse=deserializeJson(document,body.text,body.length,DeserializationOption::Filter(filter));
  if(parse || !document.is<JsonArray>()) { error="Ongeldig Somfy-apparatenoverzicht"; return false; }
  for(JsonObjectConst device : document.as<JsonArrayConst>()) {
    String ui=device["definition"]["uiClass"] | "";
    if(ui.indexOf("RollerShutter")<0 || count>=MAX_SHUTTERS) continue;
    Shutter shutter;
    shutter.url=device["deviceURL"] | "";
    shutter.label=device["label"] | "Rolluik";
    shutter.available=device["available"] | false;
    if(!shutter.url.length() || shutter.url.length()>=128) continue;
    for(JsonObjectConst state : device["states"].as<JsonArrayConst>()) {
      if(String(state["name"] | "")=="core:ClosureState") {
        int value=state["value"] | -1;
        if(value>=0 && value<=100) shutter.closure=value;
      }
    }
    bool up=false,down=false;
    for(JsonObjectConst definition : device["definition"]["commands"].as<JsonArrayConst>()) {
      String name=definition["commandName"] | "";
      if(diagnostic && name.indexOf("LinearSpeed")>=0) {
        Serial.print(F("SOMFY CAP "));Serial.print(count+1);
        Serial.print(' ');Serial.print(ui);Serial.print(' ');
        Serial.print(name);Serial.print('(');
        Serial.print(definition["nparams"] | -1);Serial.println(')');
      }
      if(name=="open") { shutter.canOpen=true; shutter.openCommand="open"; }
      else if(name=="close") { shutter.canClose=true; shutter.closeCommand="close"; }
      else if(name=="up") up=true;
      else if(name=="down") down=true;
      else if(name=="stop") shutter.canStop=true;
      else if(name=="setClosure") shutter.canPosition=true;
      else if(name=="setClosureAndLinearSpeed" && (definition["nparams"] | 0)>=1) shutter.canSlowClosure=true;
      else if(name=="setPositionAndLinearSpeed" && (definition["nparams"] | 0)>=1) shutter.canSlowPosition=true;
    }
    shutter.canSlow=shutter.canSlowClosure || shutter.canSlowPosition;
    if(!shutter.canOpen && up) { shutter.canOpen=true; shutter.openCommand="up"; }
    if(!shutter.canClose && down) { shutter.canClose=true; shutter.closeCommand="down"; }
    if(shutter.canOpen || shutter.canClose || shutter.canPosition) found[count++]=shutter;
  }
  return true;
}

bool HMConnexoon::execute(const Config& config,const Command& command,String& error) {
  JsonDocument document;
  document["label"]="Hermesh rolluik";
  JsonObject action=document["actions"].to<JsonArray>().add<JsonObject>();
  action["deviceURL"]=command.url;
  JsonObject instruction=action["commands"].to<JsonArray>().add<JsonObject>();
  instruction["name"]=command.name;
  if(command.position>=0) {
    JsonArray parameters=instruction["parameters"].to<JsonArray>();
    parameters.add(command.position);
    if(strcmp(command.name,"setClosureAndLinearSpeed")==0 ||
       strcmp(command.name,"setPositionAndLinearSpeed")==0) parameters.add("lowspeed");
  }
  String payload;
  HttpBody answer(MAX_COMMAND_RESPONSE);
  serializeJson(document,payload);
  bool ok=request(config.ip,config.pin,config.token,"/exec/apply",&payload,answer,error);
  if(!ok) {
    Serial.printf("Connexoon opdracht %s mislukt: %s\n",command.name,error.c_str());
    return false;
  }
  if(answer.length) {
    JsonDocument response;
    if(!deserializeJson(response,answer.text,answer.length)) {
      if(response["errorCode"].is<const char*>()) {
        error="Somfy weigerde de rolluikopdracht";
        Serial.printf("Connexoon opdracht %s: Somfy antwoord met foutcode\n",command.name);
        return false;
      }
      Serial.printf("Connexoon opdracht %s: execId=%s\n",command.name,
        response["execId"].is<const char*>()?"aanwezig":"ontbreekt");
    }
  }
  return true;
}
