#include "HM_Web.h"
#include "HM_InstallReset.h"
#include <time.h>
#include <LittleFS.h>
#include <Update.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <nvs.h>
static String jsonSafe(const String& in);

// Browser-based web-file updater. Only the dashboard's four public files may be replaced.
// The node registry (/hermesh_nodes.csv) is deliberately not writable here.
static File webUploadFile;
static bool webUploadOk = false;
static bool webUploadAllowed = false;
static String webUploadPath;
static const size_t WEB_UPLOAD_MAX_BYTES = 262144;

static bool isAllowedWebFile(const String& name) {
  return name == "index.html" || name == "style.css" || name == "app.js" || name == "qrcode.js";
}

static const char WEB_UPDATE_PAGE[] PROGMEM = R"HTML(
<!doctype html>
<html lang="nl">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Hermesh - Webinterface bijwerken</title>
<style>
:root{color-scheme:dark;font-family:system-ui,sans-serif;background:#101820;color:#e8eef2}
*{box-sizing:border-box}body{max-width:700px;margin:0 auto;padding:24px 16px}
h1{font-size:1.45rem;margin:0 0 16px}main{background:#192936;border:1px solid #304554;padding:18px;border-radius:12px}
p{color:#aabac7;line-height:1.45}input,button{font:inherit}input{display:block;width:100%;margin:12px 0;padding:10px;border:1px solid #304554;border-radius:8px;background:#15232f;color:#e8eef2}
button{min-height:48px;padding:8px 14px;border:1px solid #304554;border-radius:8px;background:#315c75;color:#fff;font-weight:650;cursor:pointer}
button:hover,button:focus-visible{filter:brightness(1.12);border-color:#60a5fa}a{color:#93c5fd}
#result{white-space:pre-wrap;margin-top:14px;color:#aabac7;overflow-wrap:anywhere}
</style>
</head>
<body>
<h1>Hermesh · Geavanceerd herstel</h1>
<main>
<h2>Webbestanden uploaden</h2>
<p>Selecteer één of meer webbestanden. Alleen <b>index.html</b>, <b>style.css</b>, <b>app.js</b> en <b>qrcode.js</b> worden geaccepteerd.</p>
<p><b>De node-registratie blijft behouden.</b> Dit scherm schrijft uitsluitend de geselecteerde webbestanden en formatteert LittleFS nooit.</p>
<input id="files" type="file" multiple accept=".html,.css,.js">
<br><button id="upload">Webbestanden uploaden</button>
<div id="result">Wachten op bestanden...</div>
<p><a href="/">Terug naar Hermesh</a></p>
</main>
<script>
const picker=document.getElementById('files');
const result=document.getElementById('result');
document.getElementById('upload').addEventListener('click',async()=>{
 const files=Array.from(picker.files||[]);
 if(!files.length){result.textContent='Selecteer eerst een bestand.';return;}
 result.textContent='Upload gestart...';
 for(const file of files){
  if(!['index.html','style.css','app.js','qrcode.js'].includes(file.name)){
   result.textContent+='\nOvergeslagen (niet toegestaan): '+file.name;continue;
  }
  const data=new FormData();data.append('file',file,file.name);
  try{
   const response=await fetch('/api/web/upload',{method:'POST',headers:{'X-Hermesh-Request':'1'},body:data});
   const body=await response.text();
   if(!response.ok)throw new Error(body||('HTTP '+response.status));
   result.textContent+='\nBijgewerkt: '+file.name;
  }catch(error){result.textContent+='\nFOUT bij '+file.name+': '+error.message;return;}
 }
 result.textContent+='\nKlaar. Open de startpagina opnieuw of vernieuw deze met een harde refresh.';
});
</script>
</body>
</html>
)HTML";

bool HMWeb::begin(HMGateway& gateway, fs::FS& filesystem, bool radioReady, HMUpdateManager* updates) {
  _gateway=&gateway; _fs=&filesystem; _updates=updates; _radioReady=radioReady;
  if(!_access.begin(filesystem)) { Serial.println(F("Webtoegang: opslag ongeldig, toegang gesloten")); }
  const char* headers[]={"Cookie","Origin","X-Hermesh-Request"};
  _server.collectHeaders(headers,3);
  _server.addMiddleware([this](WebServer& s,Middleware::Callback next){
    if(_resetPending) { s.send(503,"application/json","{\"error\":\"Gateway herstart voor fabrieksreset\"}"); return true; }
    return _access.gate(s,next);
  });
  _access.routes(_server);
  loadSettings();
  _installationId=HMInstall::identity(filesystem);
  _daily.begin(filesystem);
  if(!_connexoon.begin(filesystem)) { Serial.println(F("Connexoon-taak kon niet starten")); return false; }
  _cameraReady=_camera.begin(filesystem);
  if(!_cameraReady) Serial.println(F("Camerataak kon niet starten; gateway blijft beschikbaar"));
  if(filesystem.exists("/hm_push.cfg")) filesystem.remove("/hm_push.cfg");
  if(filesystem.exists("/hm_push.bak")) filesystem.remove("/hm_push.bak");
  if(filesystem.exists("/hm_push.tmp")) filesystem.remove("/hm_push.tmp");
  _server.on("/api/settings", HTTP_GET, [this](){ sendSettings(); });
  _server.on("/api/settings", HTTP_POST, [this](){ saveSettings(); });
  _server.on("/api/camera/status",HTTP_GET,[this](){
    if(!_cameraReady){_server.send(503,"application/json","{\"error\":\"Camera niet beschikbaar\"}");return;}
    _server.send(200,"application/json",_camera.statusJson());
  });
  _server.on("/api/camera/config",HTTP_GET,[this](){
    if(!_access.permitted(_server,true)){_server.send(403,"application/json","{\"error\":\"Beheerderstoegang vereist\"}");return;}
    if(!_cameraReady){_server.send(503,"application/json","{\"error\":\"Camera niet beschikbaar\"}");return;}
    _server.send(200,"application/json",_camera.configJson());
  });
  _server.on("/api/camera/config",HTTP_POST,[this](){
    if(!_access.permitted(_server,true)){_server.send(403,"application/json","{\"error\":\"Beheerderstoegang vereist\"}");return;}
    if(!_cameraReady){_server.send(503,"application/json","{\"error\":\"Camera niet beschikbaar\"}");return;}
    String error;
    if(!_camera.configure(_server.arg("type"),_server.arg("name"),_server.arg("ip"),
                          _server.arg("url"),_server.arg("user"),_server.arg("password"),error)) {
      _server.send(400,"application/json",String("{\"error\":\"")+jsonSafe(error)+"\"}");return;
    }
    log("Camera-instellingen bijgewerkt");
    _server.send(200,"application/json",_camera.configJson());
  });
  _server.on("/api/camera/remove",HTTP_POST,[this](){
    if(!_access.permitted(_server,true)){_server.send(403,"application/json","{\"error\":\"Beheerderstoegang vereist\"}");return;}
    if(!_cameraReady){_server.send(503,"application/json","{\"error\":\"Camera niet beschikbaar\"}");return;}
    String error;
    if(!_camera.remove(error)) {_server.send(500,"application/json",String("{\"error\":\"")+jsonSafe(error)+"\"}");return;}
    log("Camera verwijderd");_server.send(200,"application/json","{\"ok\":true}");
  });
  _server.on("/api/camera/view",HTTP_POST,[this](){
    if(!_cameraReady){_server.send(503,"application/json","{\"error\":\"Camera niet beschikbaar\"}");return;}
    _camera.view();_server.send(200,"application/json",_camera.statusJson());
  });
  _server.on("/api/camera/snapshot",HTTP_GET,[this](){
    if(!_cameraReady){_server.send(503,"text/plain","Camera niet beschikbaar");return;}
    const uint8_t* image=nullptr;size_t size=0;
    if(!_camera.lockSnapshot(image,size)) {_server.send(404,"text/plain","Nog geen camerabeeld");return;}
    _server.sendHeader("Cache-Control","no-store");
    _server.setContentLength(size);
    _server.send(200,"image/jpeg","");
    size_t sent=0;
    while(sent<size) {
      const size_t count=_server.client().write(image+sent,min(size-sent,(size_t)1024));
      if(!count) break;
      sent+=count;
    }
    _camera.unlockSnapshot();
  });
  _server.on("/api/connexoon/config", HTTP_GET, [this](){
    if(!_access.permitted(_server,true)){_server.send(403,"application/json","{\"error\":\"Beheerderstoegang vereist\"}");return;}
    _server.send(200,"application/json",_connexoon.statusJson());
  });
  _server.on("/api/connexoon/config", HTTP_POST, [this](){
    if(!_access.permitted(_server,true)){_server.send(403,"application/json","{\"error\":\"Beheerderstoegang vereist\"}");return;}
    String error;
    if(!_connexoon.configure(_server.arg("ip"),_server.arg("pin"),_server.arg("token"),error)) {
      _server.send(400,"application/json",String("{\"error\":\"")+jsonSafe(error)+"\"}");return;
    }
    log("Connexoon-instellingen bijgewerkt");
    _server.send(200,"application/json",_connexoon.statusJson());
  });
  _server.on("/api/connexoon/devices", HTTP_GET, [this](){
    _server.send(200,"application/json",_connexoon.devicesJson());
  });
  _server.on("/api/connexoon/detect", HTTP_POST, [this](){
    bool ok=_connexoon.requestRefresh();
    _server.send(ok?202:409,"application/json",ok?"{\"ok\":true}":"{\"error\":\"Stel eerst de Connexoon in\"}");
  });
  _server.on("/api/connexoon/command", HTTP_POST, [this](){
    String positionText=_server.arg("position");
    if(positionText.length()>3 || (_server.arg("action")=="position" && !positionText.length())) {
      _server.send(400,"application/json","{\"error\":\"Ongeldige positie\"}");return;
    }
    for(size_t i=0;i<positionText.length();i++) if(!isdigit((unsigned char)positionText[i])) {
      _server.send(400,"application/json","{\"error\":\"Ongeldige positie\"}");return;
    }
    String error;
    String slowText=_server.arg("slow");
    if(slowText.length() && slowText!="1") {
      _server.send(400,"application/json","{\"error\":\"Ongeldige snelheidskeuze\"}");return;
    }
    bool ok=_connexoon.queueCommand(_server.arg("url"),_server.arg("action"),positionText.toInt(),slowText=="1",error);
    _server.send(ok?202:409,"application/json",ok?"{\"queued\":true}":String("{\"error\":\"")+jsonSafe(error)+"\"}");
  });
  _server.on("/api/dashboard/layout", HTTP_GET, [this](){ sendDashboardLayout(); });
  _server.on("/api/dashboard/layout", HTTP_POST, [this](){ saveDashboardLayout(); });
  _server.on("/api/status", HTTP_GET, [this](){ sendStatus(); });
  _server.on("/api/system", HTTP_GET, [this](){ sendSystemInfo(); });
  _server.on("/api/update/status", HTTP_GET, [this](){
    _server.send(_updates?200:503,"application/json",_updates?_updates->statusJson():"{\"error\":\"Updater niet beschikbaar\"}");
  });
  _server.on("/api/update/check", HTTP_POST, [this](){
    if(!_access.permitted(_server,true)){_server.send(403,"application/json","{\"error\":\"Beheerderstoegang vereist\"}");return;}
    bool ok=_updates&&_updates->checkNow();
    _server.send(ok?202:409,"application/json",ok?"{\"ok\":true}":"{\"error\":\"Controle kon niet starten; controleer wifi en tijd\"}");
  });
  _server.on("/api/update/install", HTTP_POST, [this](){
    if(!_access.permitted(_server,true)){_server.send(403,"application/json","{\"error\":\"Beheerderstoegang vereist\"}");return;}
    bool ok=_updates&&_updates->installNow();
    _server.send(ok?202:409,"application/json",ok?"{\"ok\":true}":"{\"error\":\"Installatie kon niet starten\"}");
  });
  _server.on("/api/update/auto", HTTP_POST, [this](){
    if(!_access.permitted(_server,true)){_server.send(403,"application/json","{\"error\":\"Beheerderstoegang vereist\"}");return;}
    const String enabled=_server.arg("enabled");
    if(enabled!="0"&&enabled!="1") {_server.send(400,"application/json","{\"error\":\"enabled moet 0 of 1 zijn\"}");return;}
    bool ok=_updates&&_updates->setAutoInstall(enabled=="1");
    _server.send(ok?200:500,"application/json",ok?"{\"ok\":true}":"{\"error\":\"Instelling niet opgeslagen\"}");
  });
  _server.on("/api/reports/daily", HTTP_GET, [this](){ sendDailyReport(); });
  _server.on("/api/install/reset/prepare", HTTP_POST, [this](){ prepareInstallReset(); });
  _server.on("/api/install/reset/confirm", HTTP_POST, [this](){ confirmInstallReset(); });
  _server.on("/api/nodes", HTTP_GET, [this](){ sendNodes(); });
  _server.on("/api/climate/history", HTTP_GET, [this](){ sendClimateHistory(); });
  _server.on("/api/automation", HTTP_GET, [this](){ sendAutomation(); });
  _server.on("/api/automation/group", HTTP_POST, [this](){ saveAutomationGroup(); });
  _server.on("/api/automation/group/delete", HTTP_POST, [this](){ deleteAutomationGroup(); });
  _server.on("/api/automation/group/run", HTTP_POST, [this](){ runAutomationGroup(); });
  _server.on("/api/automation/rule", HTTP_POST, [this](){ saveAutomationRule(); });
  _server.on("/api/automation/rule/delete", HTTP_POST, [this](){ deleteAutomationRule(); });
  _server.on("/api/automation/rule/enable", HTTP_POST, [this](){ enableAutomationRule(); });
  _server.on("/api/thermostats", HTTP_GET, [this](){ sendThermostats(); });
  _server.on("/api/thermostat/history", HTTP_GET, [this](){ sendThermostatHistory(); });
  _server.on("/api/thermostat/modes", HTTP_GET, [this](){ sendThermostatModeHistory(); });
  _server.on("/api/thermostat", HTTP_POST, [this](){ saveThermostat(); });
  _server.on("/api/thermostat/target", HTTP_POST, [this](){ setThermostatTarget(); });
  _server.on("/api/thermostat/enable", HTTP_POST, [this](){ enableThermostat(); });
  _server.on("/api/thermostat/wood", HTTP_POST, [this](){ setThermostatWoodSelection(); });
  _server.on("/api/thermostat/delete", HTTP_POST, [this](){ deleteThermostat(); });
  _server.on("/api/pending", HTTP_GET, [this](){ sendPending(); });
  _server.on("/api/pair/search", HTTP_POST, [this](){ startPairSearch(); });
  _server.on("/api/pair/cancel", HTTP_POST, [this](){ cancelPairSearch(); });
  _server.on("/api/logs", HTTP_GET, [this](){ sendLogs(); });
  _server.on("/api/pair/approve", HTTP_POST, [this](){ approve(); });
  _server.on("/api/pair/reject", HTTP_POST, [this](){ reject(); });
  _server.on("/api/node/output", HTTP_POST, [this](){ setOutput(); });
  _server.on("/api/node/config", HTTP_POST, [this](){ configureIO(); });
  _server.on("/api/node/i2c", HTTP_POST, [this](){ configureI2C(); });
  _server.on("/api/node/i2c/scan", HTTP_POST, [this](){ scanI2C(); });
  _server.on("/api/node/aht-interval", HTTP_POST, [this](){ setAhtInterval(); });
  _server.on("/api/node/sensor-name", HTTP_POST, [this](){ setSensorName(); });
  _server.on("/api/node/favorite", HTTP_POST, [this](){ setFavorite(); });
  _server.on("/api/node/name", HTTP_POST, [this](){ setName(); });
  _server.on("/api/node/mode", HTTP_POST, [this](){ setOutputMode(); });
  _server.on("/api/node/remove", HTTP_POST, [this](){ removeNode(); });

  // Webbestanden bijwerken via browser, zonder de rest van LittleFS te wissen.
  _server.on("/update", HTTP_GET, [this]() {
    _server.send_P(200, "text/html; charset=utf-8", WEB_UPDATE_PAGE);
  });
  _server.on("/api/web/upload", HTTP_POST,
    [this]() {
      if (webUploadFile) webUploadFile.close();
      if (webUploadOk) {
        log(String("Webbestand bijgewerkt: ") + webUploadPath);
        _server.send(200, "text/plain; charset=utf-8", "Webbestand succesvol bijgewerkt.");
      } else {
        _server.send(400, "text/plain; charset=utf-8", "Upload mislukt of bestand niet toegestaan.");
      }
      webUploadAllowed = false;
      webUploadPath = "";
    },
    [this]() {
      HTTPUpload& upload = _server.upload();
      if (upload.status == UPLOAD_FILE_START) {
        if (webUploadFile) webUploadFile.close();
        webUploadOk = false;
        webUploadAllowed = _access.permitted(_server,true) && isAllowedWebFile(upload.filename);
        webUploadPath = webUploadAllowed ? String("/") + upload.filename : "";
        if (webUploadAllowed && _fs) {
          webUploadFile = _fs->open(webUploadPath, "w");
          webUploadOk = (bool)webUploadFile;
        }
      } else if (upload.status == UPLOAD_FILE_WRITE) {
        if (webUploadAllowed && webUploadOk) {
          if (upload.totalSize > WEB_UPLOAD_MAX_BYTES ||
              webUploadFile.write(upload.buf, upload.currentSize) != upload.currentSize) {
            webUploadOk = false;
            webUploadFile.close();
          }
        }
      } else if (upload.status == UPLOAD_FILE_END) {
        if (webUploadFile) {
          webUploadFile.flush();
          webUploadFile.close();
        }
        if (upload.totalSize > WEB_UPLOAD_MAX_BYTES) webUploadOk = false;
      } else if (upload.status == UPLOAD_FILE_ABORTED) {
        if (webUploadFile) webUploadFile.close();
        webUploadOk = false;
      }
    }
  );

  // Firmware uploads are administrator-only through HMWebAccess and the HTTPS proxy.
  _server.on("/api/ota", HTTP_POST,
    [this]() {
      if (_otaUploadFinished) {
        log(String("OTA firmware ontvangen: ") + String(_otaWrittenBytes) + " bytes; herstart gepland");
        _server.send(200, "text/plain; charset=utf-8", "Firmware gecontroleerd en opgeslagen. De gateway start opnieuw op.");
      } else {
        String message = _otaError.length() ? _otaError : String("Firmware-upload mislukt.");
        log(String("OTA upload mislukt: ") + message);
        _server.send(400, "text/plain; charset=utf-8", message);
      }
      _otaUploadStarted = false;
      _otaUploadOk = false;
      _otaUploadFinished = false;
      _otaError = "";
      if(_updates)_updates->endManualUpload();
    },
    [this]() {
      HTTPUpload& upload = _server.upload();
      if (upload.status == UPLOAD_FILE_START) {
        if (_otaUploadStarted) Update.abort();
        if(_updates)_updates->endManualUpload();
        _otaUploadStarted = false;
        _otaUploadOk = false;
        _otaUploadFinished = false;
        _otaRestartPending = false;
        _otaWrittenBytes = 0;
        _otaTargetBytes = 0;
        _otaError = "";

        String filename = upload.filename;
        filename.toLowerCase();
        if (!_access.permitted(_server, true)) {
          _otaError = "Beheerderstoegang vereist.";
          return;
        }
        if (!filename.endsWith(".bin")) {
          _otaError = "Selecteer een ESP32-firmwarebestand met de extensie .bin.";
          return;
        }
        if (_updates && !_updates->beginManualUpload()) {
          _otaError = "Er loopt al een firmware-update.";
          return;
        }
        const esp_partition_t* target = esp_ota_get_next_update_partition(nullptr);
        if (!target || target->size == 0) {
          _otaError = "Geen OTA-doelpartitie gevonden. Flash eerst de 16MB OTA-partitie-indeling via USB.";
          if(_updates)_updates->endManualUpload();
          return;
        }
        _otaTargetBytes = target->size;
        if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH, -1, LOW, target->label)) {
          _otaError = String("OTA starten mislukt: ") + Update.errorString();
          if(_updates)_updates->endManualUpload();
          return;
        }
        _otaUploadStarted = true;
        _otaUploadOk = true;
      } else if (upload.status == UPLOAD_FILE_WRITE) {
        if (!_otaUploadStarted || !_otaUploadOk) return;
        if (upload.totalSize > _otaTargetBytes) {
          _otaUploadOk = false;
          _otaError = "Firmwarebestand is groter dan de inactieve OTA-partitie.";
          Update.abort();
          return;
        }
        size_t written = Update.write(upload.buf, upload.currentSize);
        if (written != upload.currentSize) {
          _otaUploadOk = false;
          _otaError = String("Firmware schrijven mislukt: ") + Update.errorString();
          Update.abort();
          return;
        }
        _otaWrittenBytes += written;
      } else if (upload.status == UPLOAD_FILE_END) {
        if (!_otaUploadStarted || !_otaUploadOk) return;
        if (Update.end(true) && Update.isFinished()) {
          _otaUploadFinished = true;
          _otaWrittenBytes = upload.totalSize;
          _otaRestartPending = true;
          _otaRestartAt = millis() + 3000UL;
        } else {
          _otaError = String("Firmwarecontrole mislukt: ") + Update.errorString();
          Update.abort();
        }
        _otaUploadStarted = false;
      } else if (upload.status == UPLOAD_FILE_ABORTED) {
        if (_otaUploadStarted) Update.abort();
        _otaUploadStarted = false;
        _otaUploadOk = false;
        _otaError = "Upload afgebroken.";
      }
    }
  );

  // ESP32 Arduino core 3.x: serveStatic() returns void.
  _server.on("/", HTTP_GET, [this]() {
    if (!_fs) { _server.send(500, "text/plain", "Filesystem niet beschikbaar"); return; }
    File file = _fs->open("/index.html", "r");
    if (!file) { _server.send(404, "text/plain", "index.html niet gevonden"); return; }
    _server.streamFile(file, "text/html; charset=utf-8");
    file.close();
  });
  // Publiceer uitsluitend webbestanden. Registratie en sleutels blijven privé.
  _server.on("/app.js",HTTP_GET,[this](){
    File f=_fs->open("/app.js","r");if(!f){_server.send(404,"text/plain","Not found");return;}
    _server.streamFile(f,"text/javascript; charset=utf-8");f.close();
  });
  _server.on("/style.css",HTTP_GET,[this](){
    File f=_fs->open("/style.css","r");if(!f){_server.send(404,"text/plain","Not found");return;}
    _server.streamFile(f,"text/css; charset=utf-8");f.close();
  });
  _server.on("/qrcode.js",HTTP_GET,[this](){
    File f=_fs->open("/qrcode.js","r");if(!f){_server.send(404,"text/plain","Not found");return;}
    _server.sendHeader("Cache-Control","public, max-age=31536000, immutable");
    _server.streamFile(f,"application/javascript; charset=utf-8");f.close();
  });
  _server.begin();
  log("Webserver gestart; webupdate beschikbaar op /update");
  return true;
}

void HMWeb::handleClient() {
  if(_resetPending) pollInstallReset();
  _server.handleClient();
  if(!_resetPending && _gateway) {
    uint8_t id;bool woodActive;
    while(_gateway->thermostats().takeModeEvent(id,woodActive)) {
      log(String("Thermostaat ")+String(id)+(woodActive?" houtkachelstand aan":" houtkachelstand uit"));
    }
  }
  if(!_resetPending && _gateway && _daily.poll(*_gateway)) log("24-uursrapport beschikbaar");
  if (_otaRestartPending && (int32_t)(millis() - _otaRestartAt) >= 0) ESP.restart();
}

static bool validAccent(const String& s) {
  return s=="blue" || s=="teal" || s=="violet" || s=="amber" || s=="rose" ||
    s=="cyan" || s=="indigo" || s=="green" || s=="orange" || s=="red" ||
    s=="magenta" || s=="slate";
}
static bool validDensity(const String& s) { return s=="comfortable" || s=="compact"; }
static bool validCorners(const String& s) { return s=="soft" || s=="round" || s=="square"; }
static bool validCardStyle(const String& s) { return s=="filled" || s=="outline"; }
static bool validBackground(const String& s) { return s=="solid" || s=="gradient" || s=="glow" || s=="grid"; }
static bool validTransparency(const String& s) {
  if(!s.length() || s.length()>2) return false;
  for(size_t i=0;i<s.length();++i) if(s[i]<'0' || s[i]>'9') return false;
  return s.toInt()<=60;
}

void HMWeb::loadSettings() {
  if(!_fs)return; File f=_fs->open("/hermesh_ui.cfg","r"); if(!f)return;
  auto line=[&](){ return f.available()?f.readStringUntil('\n'):String(); };
  String name=line(), theme=line(), unit=line(), accent=line(), density=line();
  String corners=line(), cards=line(), background=line(), transparency=line(); f.close();
  name.trim(); theme.trim(); unit.trim();
  accent.trim(); density.trim(); corners.trim(); cards.trim();
  background.trim(); transparency.trim();
  if(name.length() && name.length()<=32)_gatewayName=name;
  if(theme=="dark"||theme=="light"||theme=="system")_theme=theme;
  if(unit=="C"||unit=="F")_tempUnit=unit;
  if(validAccent(accent))_accent=accent;
  if(validDensity(density))_density=density;
  if(validCorners(corners))_corners=corners;
  if(validCardStyle(cards))_cardStyle=cards;
  if(validBackground(background))_background=background;
  if(validTransparency(transparency))_transparency=(uint8_t)transparency.toInt();
}
void HMWeb::sendSettings() {
  String json="{\"gatewayName\":\""+jsonSafe(_gatewayName)+"\",\"theme\":\""+_theme+"\",\"tempUnit\":\""+_tempUnit+
    "\",\"accent\":\""+_accent+"\",\"density\":\""+_density+"\",\"corners\":\""+_corners+"\",\"cardStyle\":\""+_cardStyle+
    "\",\"background\":\""+_background+"\",\"transparency\":"+String(_transparency)+
    ",\"installationId\":\""+_installationId+"\"}";
  _server.send(200,"application/json",json);
}
void HMWeb::saveSettings() {
  String name=_server.arg("gatewayName"), theme=_server.arg("theme"), unit=_server.arg("tempUnit");
  String accent=_server.hasArg("accent")?_server.arg("accent"):_accent;
  String density=_server.hasArg("density")?_server.arg("density"):_density;
  String corners=_server.hasArg("corners")?_server.arg("corners"):_corners;
  String cards=_server.hasArg("cardStyle")?_server.arg("cardStyle"):_cardStyle;
  String background=_server.hasArg("background")?_server.arg("background"):_background;
  String transparency=_server.hasArg("transparency")?_server.arg("transparency"):String(_transparency);
  name.trim();
  if(!name.length()||name.length()>32||name.indexOf('\n')>=0||name.indexOf('\r')>=0||
    (theme!="dark"&&theme!="light"&&theme!="system")||(unit!="C"&&unit!="F") ||
    !validAccent(accent)||!validDensity(density)||!validCorners(corners)||!validCardStyle(cards)||
    !validBackground(background)||!validTransparency(transparency)) {
    _server.send(400,"application/json","{\"ok\":false}"); return;
  }
  if(!_fs) { _server.send(500,"application/json","{\"ok\":false}"); return; }
  File f=_fs->open("/hermesh_ui.tmp","w");
  if(!f) { _server.send(500,"application/json","{\"ok\":false}"); return; }
  f.println(name); f.println(theme); f.println(unit);
  f.println(accent); f.println(density); f.println(corners); f.println(cards);
  f.println(background); f.println(transparency); f.close();
  if(_fs->exists("/hermesh_ui.cfg"))_fs->remove("/hermesh_ui.cfg");
  if(!_fs->rename("/hermesh_ui.tmp","/hermesh_ui.cfg")) { _server.send(500,"application/json","{\"ok\":false}"); return; }
  _gatewayName=name; _theme=theme; _tempUnit=unit; _accent=accent; _density=density;
  _corners=corners; _cardStyle=cards; _background=background; _transparency=(uint8_t)transparency.toInt();
  log("Gatewayinstellingen opgeslagen"); sendSettings();
}

void HMWeb::log(const String& message) {
  time_t now=time(nullptr); struct tm local; char stamp[24]="Tijd onbekend";
  if(now>=1700000000 && localtime_r(&now,&local))
    strftime(stamp,sizeof(stamp),"%Y-%m-%d %H:%M:%S",&local);
  String entry=String(stamp)+"  "+message;
  uint8_t index=(_logStart+_logCount)%LOG_CAPACITY;
  if(_logCount==LOG_CAPACITY) { _logStart=(_logStart+1)%LOG_CAPACITY; index=(_logStart+_logCount-1)%LOG_CAPACITY; }
  else ++_logCount;
  _logs[index]=entry;
}

void HMWeb::sendStatus() {
  String json="{\"gateway\":\"online\",\"radioReady\":"; json+=_radioReady?"true":"false";
  json+=",\"paired\":"+String(_gateway?_gateway->pairedCount():0);
  json+=",\"pending\":"+String(_gateway?_gateway->pendingCount():0);
  json+=",\"pairSearchActive\":"; json+=(_gateway&&_gateway->pairSearchActive())?"true":"false";
  json+=",\"pairSearchFound\":"; json+=(_gateway&&_gateway->pairSearchFound())?"true":"false";
  json+=",\"pairSearchRemainingSeconds\":"+String(_gateway?_gateway->pairSearchRemainingSeconds():0);
  json+=",\"maxNodes\":32,\"uptimeMs\":"+String(millis())+"}";
  _server.send(200,"application/json",json);
}

void HMWeb::sendSystemInfo() {
  const esp_partition_t* running = esp_ota_get_running_partition();
  const esp_partition_t* target = esp_ota_get_next_update_partition(nullptr);
  const esp_partition_t* nvsPartition = esp_partition_find_first(
    ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS, "nvs");
  nvs_stats_t nvsStats = {};
  bool nvsOk = nvs_get_stats("nvs", &nvsStats) == ESP_OK;

  String json;
  json.reserve(1100);
  json = "{\"firmwareVersion\":\"";
  json += HERMESH_GATEWAY_VERSION;
  json += "\",\"webVersion\":\"";
  json += HERMESH_WEB_VERSION;
  json += "\",\"build\":\"";
  json += jsonSafe(String(__DATE__) + " " + __TIME__);
  json += "\",\"chip\":{\"model\":\"";
  json += jsonSafe(String(ESP.getChipModel()));
  json += "\",\"revision\":";
  json += String(ESP.getChipRevision());
  json += ",\"arduinoCore\":\"";
  json += jsonSafe(String(ESP.getCoreVersion()));
  json += "\",\"sdk\":\"";
  json += jsonSafe(String(ESP.getSdkVersion()));
  json += "\",\"flashBytes\":";
  json += String(ESP.getFlashChipSize());
  json += "},\"app\":{\"activeLabel\":\"";
  json += running ? jsonSafe(String(running->label)) : String("unknown");
  json += "\",\"activeOffset\":";
  json += String(running ? running->address : 0);
  json += ",\"activeSlotBytes\":";
  json += String(running ? running->size : 0);
  json += ",\"usedBytes\":";
  json += String(ESP.getSketchSize());
  json += ",\"targetLabel\":\"";
  json += target ? jsonSafe(String(target->label)) : String("none");
  json += "\",\"targetBytes\":";
  json += String(target ? target->size : 0);
  json += "},\"filesystem\":{\"name\":\"LittleFS\",\"usedBytes\":";
  json += String(LittleFS.usedBytes());
  json += ",\"totalBytes\":";
  json += String(LittleFS.totalBytes());
  json += "},\"nvs\":{\"available\":";
  json += nvsOk ? "true" : "false";
  json += ",\"partitionBytes\":";
  json += String(nvsPartition ? nvsPartition->size : 0);
  json += ",\"usedEntries\":";
  json += String(nvsOk ? nvsStats.used_entries : 0);
  json += ",\"freeEntries\":";
  json += String(nvsOk ? nvsStats.free_entries : 0);
  json += ",\"totalEntries\":";
  json += String(nvsOk ? nvsStats.total_entries : 0);
  json += "}}";
  _server.send(200, "application/json", json);
}

static String jsonSafe(const String& in) { String o; for(size_t i=0;i<in.length();++i){char c=in[i];if(c=='\\'||c=='"')o+='\\';if((uint8_t)c>=32)o+=c;}return o; }
void HMWeb::sendNodes() {
  String json="[";
  if(_gateway) for(uint8_t i=0;i<64;++i) {
    HMGateway::NodeRecord n; if(!_gateway->getNode(i,n)) break; if(i)json+=",";
    bool online=n.paired&&!n.revoked&&n.lastSeen!=0&&(uint32_t)(millis()-n.lastSeen)<HMGateway::NODE_OFFLINE_MS;
    json+="{\"nodeId\":"+String(n.nodeId)+",\"address\":"+String(n.address)+",\"paired\":"+(n.paired?"true":"false")+",\"revoked\":"+(n.revoked?"true":"false")+",\"online\":"+(online?"true":"false")+",\"rssi\":"+String(n.lastRssi)+",\"ioEnabledMask\":"+String(n.ioEnabledMask)+",\"i2cEnabled\":"+(n.i2cEnabled?"true":"false")+",\"names\":[";
    for(uint8_t j=0;j<8;++j){if(j)json+=",";json+="\""+jsonSafe(String(n.ioNames[j]))+"\"";}
    json+="],\"analog\":[";for(uint8_t j=0;j<4;++j){if(j)json+=",";json+=String(n.analogValues[j]);}
    json+="],\"i2cAddresses\":[";for(uint8_t j=0;j<n.i2cCount;++j){if(j)json+=",";json+=String(n.i2cAddresses[j]);}
    json+="],\"sensorNames\":{";
    for(uint8_t j=0;j<n.sensorNameCount;++j) {
      if(j) json+=',';
      json+="\"";json+=String(n.sensorNames[j].address);json+="\"";
      json+=":\""+jsonSafe(String(n.sensorNames[j].name))+"\"";
    }
    json+="},\"name\":\""+jsonSafe(String(n.name))+"\",\"ageMs\":"+(n.lastSeen?String((uint32_t)(millis()-n.lastSeen)):String("null"));
    json+=",\"i2cFlags\":"+(n.i2cDiagnostics?String(n.i2cFlags):String("null"));
    json+=",\"supportsI2cScan\":"; json+=n.supportsI2cScan?"true":"false";
    json+=",\"i2cScanState\":"+String(n.i2cScanState);
    bool sensorFresh=n.ahtValid && (uint32_t)(millis()-n.sensorSeen)<(uint32_t)(n.ahtInterval+45UL)*1000UL && online;
    json+=",\"supportsAhtInterval\":"; json+=n.supportsAhtInterval?"true":"false";
    json+=",\"ahtInterval\":"+String(n.ahtInterval);
    json+=",\"temperatureC\":"+(sensorFresh?String(n.temperature10/10.0,1):String("null"));
    json+=",\"humidity\":"+(sensorFresh?String(n.humidity10/10.0,1):String("null"));
    json+=",\"supportsPulse\":"; json+=n.supportsPulse?"true":"false";
    json+=",\"momentaryMask\":"+String(n.momentaryMask)+",\"pulseMs\":[";
    for(uint8_t j=0;j<4;++j){if(j)json+=",";json+=String(n.pulseMs[j]);}
    json+="],\"favoriteMask\":"+String(n.favoriteMask)+",\"configPendingMask\":"+String(n.configPendingMask)+",\"configFailedMask\":"+String(n.configFailedMask)+",\"outputStateMask\":"+String(n.outputStateMask)+",\"outputKnownMask\":"+String(n.outputKnownMask)+",\"outputPendingMask\":"+String(n.outputPendingMask);
    json+=",\"outputConfirmedMask\":"+String(n.outputConfirmedMask)+",\"outputFailedMask\":"+String(n.outputFailedMask)+",\"outputSequence\":[";
    for(uint8_t oi=0;oi<4;++oi) { if(oi)json+=','; json+=String(n.outputSequence[oi]); }
    json+="]}";
  }
  json+="]"; _server.send(200,"application/json",json);
}

static bool validDashboardCard(const String& id) {
  if(id=="status") return true;
  const char* p=id.c_str();
  bool io=false;
  if(id.startsWith("climate-")) p+=8;
  else if(id.startsWith("thermostat-")) p+=11;
  else if(id.startsWith("group-")) p+=6;
  else if(id.startsWith("io-")) { p+=3; io=true; }
  else return false;
  uint64_t value=0; unsigned digits=0;
  while(*p>='0' && *p<='9') {
    value=value*10+(*p++-'0');
    if(++digits>10 || value>UINT32_MAX) return false;
  }
  if(!digits || !value) return false;
  return io ? (*p=='-' && p[1]>='0' && p[1]<='7' && p[2]=='\0') : *p=='\0';
}

void HMWeb::sendDashboardLayout() {
  if(!_fs) { _server.send(500,"application/json","{\"error\":\"Opslag niet beschikbaar\"}"); return; }
  File f=_fs->open("/hermesh_dashboard.cfg","r");
  if(!f) f=_fs->open("/hermesh_dashboard.bak","r");
  String json="{\"cards\":[";
  bool first=true;
  if(f) {
    while(f.available()) {
      String line=f.readStringUntil('\n'); line.trim();
      int split=line.lastIndexOf(':');
      if(split<0) continue;
      String id=line.substring(0,split), span=line.substring(split+1);
      if(!validDashboardCard(id) || (span!="1" && span!="2")) continue;
      if(!first) json+=",";
      json+="{\"id\":\""+id+"\",\"span\":"+span+"}";
      first=false;
    }
    f.close();
  }
  json+="]}";
  _server.sendHeader("Cache-Control","no-store");
  _server.send(200,"application/json",json);
}

void HMWeb::saveDashboardLayout() {
  if(!_fs || !_server.hasArg("layout")) { _server.send(400,"application/json","{\"ok\":false}"); return; }
  String layout=_server.arg("layout"), seen="\n";
  if(layout.length()>18000) { _server.send(413,"application/json","{\"ok\":false}"); return; }
  int pos=0, count=0;
  while(pos<(int)layout.length()) {
    int end=layout.indexOf(';',pos); if(end<0) end=layout.length();
    String item=layout.substring(pos,end); int split=item.lastIndexOf(':');
    if(split<0) { _server.send(400,"application/json","{\"ok\":false}"); return; }
    String id=item.substring(0,split), span=item.substring(split+1);
    if(!validDashboardCard(id) || (span!="1" && span!="2") ||
       seen.indexOf("\n"+id+"\n")>=0 || ++count>600) {
      _server.send(400,"application/json","{\"ok\":false}"); return;
    }
    seen+=id+"\n"; pos=end+1;
  }
  File f=_fs->open("/hermesh_dashboard.tmp","w");
  if(!f) { _server.send(500,"application/json","{\"ok\":false}"); return; }
  bool ok=true; pos=0;
  while(pos<(int)layout.length()) {
    int end=layout.indexOf(';',pos); if(end<0) end=layout.length();
    String line=layout.substring(pos,end);
    if(f.print(line)!=line.length() || f.print('\n')!=1) ok=false;
    pos=end+1;
  }
  f.close();
  if(!ok) { _fs->remove("/hermesh_dashboard.tmp"); _server.send(500,"application/json","{\"ok\":false}"); return; }
  const char* path="/hermesh_dashboard.cfg";
  const char* backup="/hermesh_dashboard.bak";
  if(_fs->exists(backup)) _fs->remove(backup);
  bool hadFile=_fs->exists(path);
  if(hadFile && !_fs->rename(path,backup)) { _server.send(500,"application/json","{\"ok\":false}"); return; }
  if(!_fs->rename("/hermesh_dashboard.tmp",path)) {
    if(hadFile) _fs->rename(backup,path);
    _server.send(500,"application/json","{\"ok\":false}"); return;
  }
  if(hadFile) _fs->remove(backup);
  _server.send(200,"application/json","{\"ok\":true}");
}

void HMWeb::sendClimateHistory() {
  if(!_gateway || !_server.hasArg("nodeId") || !_server.hasArg("hours")) {
    _server.send(400,"application/json","{\"error\":\"Ongeldige aanvraag\"}"); return;
  }
  String idText=_server.arg("nodeId"), hoursText=_server.arg("hours");
  char* end=nullptr;
  unsigned long id=strtoul(idText.c_str(),&end,10);
  if(!id || !end || *end || idText.length()>10 ||
     (hoursText!="1" && hoursText!="4" && hoursText!="12" && hoursText!="24")) {
    _server.send(400,"application/json","{\"error\":\"Ongeldige periode of node\"}"); return;
  }
  HMGateway::NodeRecord node;
  if(!_gateway->getNodeById((uint32_t)id,node) || !node.paired || node.revoked) {
    _server.send(404,"application/json","{\"error\":\"Node onbekend\"}"); return;
  }
  uint32_t hours=hoursText.toInt();
  uint16_t intervalSeconds=Hermesh::validAhtInterval(node.ahtInterval)
    ? node.ahtInterval : Hermesh::AHT_INTERVAL_DEFAULT;
  uint32_t now=HMClimateHistory::currentTime();
  if(!now) { _server.send(503,"application/json","{\"error\":\"Gatewaytijd nog niet gesynchroniseerd\"}"); return; }
  // 256 punten vullen ook op een telefoon de grafiek, met een vaste kleine buffer.
  constexpr size_t capacity=256;
  auto* points=(HMClimateHistory::Point*)malloc(capacity*sizeof(HMClimateHistory::Point));
  if(!points) { _server.send(503,"application/json","{\"error\":\"Onvoldoende geheugen\"}"); return; }
  size_t count=_gateway->readClimateHistory((uint32_t)id,now-hours*3600UL,now,points,capacity);
  _server.sendHeader("Cache-Control","no-store");
  _server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  _server.send(200,"application/json"," ");
  char chunk[512], item[48];
  uint32_t plotIntervalSeconds=(hours*3600UL+capacity-1)/capacity;
  snprintf(chunk,sizeof(chunk),"{\"now\":%lu,\"intervalSeconds\":%u,\"plotIntervalSeconds\":%lu,\"points\":[",
    (unsigned long)now,(unsigned)intervalSeconds,(unsigned long)plotIntervalSeconds);
  size_t used=strlen(chunk);
  for(size_t i=0;i<count;++i) {
    int len=snprintf(item,sizeof(item),"%s[%lu,%d,%u]",i?",":"",(unsigned long)points[i].timestamp,
      (int)points[i].temperature10,(unsigned)points[i].humidity10);
    if(len<=0 || (size_t)len>=sizeof(item)) continue;
    if(used+(size_t)len>=sizeof(chunk)) { chunk[used]=0; _server.sendContent(chunk); used=0; }
    memcpy(chunk+used,item,len); used+=len;
  }
  free(points);
  if(used+3>=sizeof(chunk)) { chunk[used]=0; _server.sendContent(chunk); used=0; }
  memcpy(chunk+used,"]}",3);
  _server.sendContent(chunk);
  _server.sendContent("");
}

void HMWeb::sendPending() {
  String json="[";
  if(_gateway) for(uint8_t i=0;i<_gateway->pendingCount();++i) {
    uint32_t id; int rssi; if(!_gateway->getPending(i,id,rssi)) continue;
    if(i) json+=",";
    json+="{\"nodeId\":"+String(id)+",\"rssi\":"+String(rssi)+"}";
  }
  json+="]"; _server.send(200,"application/json",json);
}

void HMWeb::sendLogs() {
  String json="[";
  for(uint8_t i=0;i<_logCount;++i) {
    if(i) json+=",";
    String item=_logs[(_logStart+i)%LOG_CAPACITY];
    item.replace("\\", "\\\\");
    item.replace("\"", "\\\"");
    item.replace("\n", " ");
    json+="\""+item+"\"";
  }
  json+="]"; _server.send(200,"application/json",json);
}

void HMWeb::startPairSearch() {
  bool ok=_gateway && _radioReady && _gateway->startPairSearch();
  log(ok?"Zoeken naar nodes gestart (60 seconden)":"Zoeken naar nodes kon niet starten");
  _server.send(ok?200:409,"application/json",ok?"{\"ok\":true,\"seconds\":60}":"{\"ok\":false}");
}

void HMWeb::cancelPairSearch() {
  if(!_gateway) { _server.send(409,"application/json","{\"ok\":false}"); return; }
  if(_gateway->cancelPairSearch()) log("Zoeken naar nodes geannuleerd");
  _server.send(200,"application/json","{\"ok\":true}");
}

void HMWeb::approve() {
  if(!_gateway || !_server.hasArg("nodeId")) { _server.send(400,"text/plain","nodeId ontbreekt"); return; }
  uint32_t id=(uint32_t)strtoul(_server.arg("nodeId").c_str(),nullptr,10);
  bool ok=_gateway->approvePairing(id); log(String("Pairing approve ")+String(id)+ (ok?" OK":" mislukt"));
  _server.send(ok?200:409,"application/json",ok?"{\"ok\":true}":"{\"ok\":false}");
}

void HMWeb::reject() {
  if(!_gateway || !_server.hasArg("nodeId")) { _server.send(400,"text/plain","nodeId ontbreekt"); return; }
  uint32_t id=(uint32_t)strtoul(_server.arg("nodeId").c_str(),nullptr,10);
  bool ok=_gateway->rejectPairing(id); log(String("Pairing reject ")+String(id)+(ok?" OK":" mislukt"));
  _server.send(ok?200:404,"application/json",ok?"{\"ok\":true}":"{\"ok\":false}");
}


void HMWeb::setOutput() {
  if (!_gateway || !_server.hasArg("nodeId") || !_server.hasArg("index") || !_server.hasArg("state")) {
    _server.send(400, "application/json", "{\"ok\":false,\"error\":\"nodeId, index en state zijn verplicht\"}");
    return;
  }
  const uint32_t id=(uint32_t)strtoul(_server.arg("nodeId").c_str(), nullptr, 10);
  const int index=_server.arg("index").toInt();
  const String state=_server.arg("state");
  if (index < 0 || index > 3 || (state != "0" && state != "1")) {
    _server.send(400, "application/json", "{\"ok\":false,\"error\":\"ongeldige index of state\"}");
    return;
  }
  const bool ok=_gateway->setNodeOutput(id, (uint8_t)index, state == "1");
  log(String("OUTPUT ")+String(index)+" node "+String(id)+(state=="1"?" AAN":" UIT")+(ok?" verzonden":" geweigerd/mislukt"));
  HMGateway::NodeRecord record;
  const bool found=ok && _gateway->getNodeById(id,record);
  _server.send(ok?200:409, "application/json", found?"{\"ok\":true,\"pending\":true,\"sequence\":"+String(record.outputSequence[index])+"}":"{\"ok\":false}");
}

void HMWeb::configureIO() {
  if(!_gateway||!_server.hasArg("nodeId")||!_server.hasArg("slot")||!_server.hasArg("enabled")||!_server.hasArg("name")){_server.send(400,"application/json","{\"ok\":false}");return;}
  uint32_t id=strtoul(_server.arg("nodeId").c_str(),nullptr,10);int slot=_server.arg("slot").toInt();String en=_server.arg("enabled");
  if(slot<0||slot>7||(en!="0"&&en!="1")){_server.send(400,"application/json","{\"ok\":false}");return;}
  bool ok=_gateway->configureIO(id,(uint8_t)slot,en=="1",_server.arg("name"));log(String("IO-config node ")+id+" slot "+slot+(ok?" verzonden":" mislukt"));
  _server.send(ok?200:409,"application/json",ok?"{\"ok\":true}":"{\"ok\":false}");
}
void HMWeb::configureI2C() {
  if(!_gateway||!_server.hasArg("nodeId")||!_server.hasArg("enabled")){_server.send(400,"application/json","{\"ok\":false}");return;}
  uint32_t id=strtoul(_server.arg("nodeId").c_str(),nullptr,10);String en=_server.arg("enabled");if(en!="0"&&en!="1"){_server.send(400,"application/json","{\"ok\":false}");return;}
  bool ok=_gateway->configureI2C(id,en=="1");log(String("I2C node ")+id+(en=="1"?" AAN":" UIT")+(ok?" verzonden":" mislukt"));_server.send(ok?200:409,"application/json",ok?"{\"ok\":true}":"{\"ok\":false}");
}
void HMWeb::scanI2C() {
  if(!_gateway || !_server.hasArg("nodeId")) { _server.send(400,"application/json","{\"ok\":false}"); return; }
  String raw=_server.arg("nodeId"); const char* p=raw.c_str(); char* end=nullptr;
  unsigned long id=strtoul(p,&end,10);
  if(!*p || *end || !id) { _server.send(400,"application/json","{\"ok\":false}"); return; }
  bool ok=_gateway->scanI2C((uint32_t)id);
  if(ok) log(String("I2C-scan aangevraagd voor node ")+id);
  _server.send(ok?200:409,"application/json",ok?"{\"ok\":true}":"{\"ok\":false}");
}
void HMWeb::setAhtInterval() {
  if(!_gateway || !_server.hasArg("nodeId") || !_server.hasArg("seconds")) {
    _server.send(400,"application/json","{\"ok\":false}"); return;
  }
  String value=_server.arg("seconds"); const char* p=value.c_str(); char* end=nullptr;
  unsigned long seconds=strtoul(p,&end,10);
  if(!*p || *end || seconds<Hermesh::AHT_INTERVAL_MIN || seconds>Hermesh::AHT_INTERVAL_MAX) {
    _server.send(400,"application/json","{\"ok\":false}"); return;
  }
  uint32_t id=strtoul(_server.arg("nodeId").c_str(),nullptr,10);
  bool ok=_gateway->setAhtInterval(id,(uint16_t)seconds);
  log(String("AHT10 meetinterval node ")+id+(ok?" opgeslagen":" mislukt"));
  _server.send(ok?200:409,"application/json",ok?"{\"ok\":true,\"pending\":true}":"{\"ok\":false}");
}
void HMWeb::setSensorName() {
  if(!_gateway || !_server.hasArg("nodeId") || !_server.hasArg("address") || !_server.hasArg("name")) {
    _server.send(400,"application/json","{\"ok\":false}"); return;
  }
  String rawId=_server.arg("nodeId"),rawAddress=_server.arg("address");
  char* idEnd=nullptr; char* addressEnd=nullptr;
  unsigned long id=strtoul(rawId.c_str(),&idEnd,10);
  unsigned long address=strtoul(rawAddress.c_str(),&addressEnd,10);
  if(!rawId.length() || *idEnd || !id || !rawAddress.length() || *addressEnd ||
     address<0x08 || address>0x77) {
    _server.send(400,"application/json","{\"ok\":false}"); return;
  }
  bool ok=_gateway->setSensorName((uint32_t)id,(uint8_t)address,_server.arg("name"));
  if(ok) log(String("Sensornaam node ")+id+" adres 0x"+String(address,HEX)+" opgeslagen");
  _server.send(ok?200:409,"application/json",ok?"{\"ok\":true}":"{\"ok\":false}");
}
void HMWeb::setFavorite() {
  if(!_gateway||!_server.hasArg("nodeId")||!_server.hasArg("slot")||!_server.hasArg("favorite")) { _server.send(400,"application/json","{\"ok\":false}"); return; }
  uint32_t id=strtoul(_server.arg("nodeId").c_str(),nullptr,10); int slot=_server.arg("slot").toInt(); String value=_server.arg("favorite");
  if(slot<0||slot>=8||(value!="0"&&value!="1")) { _server.send(400,"application/json","{\"ok\":false}"); return; }
  bool ok=_gateway->setFavorite(id,(uint8_t)slot,value=="1");
  _server.send(ok?200:409,"application/json",ok?"{\"ok\":true}":"{\"ok\":false}");
}
void HMWeb::setName() {
  if(!_gateway||!_server.hasArg("nodeId")||!_server.hasArg("name")) { _server.send(400,"application/json","{\"ok\":false}"); return; }
  uint32_t id=strtoul(_server.arg("nodeId").c_str(),nullptr,10);
  bool ok=_gateway->setName(id,_server.arg("name"));
  _server.send(ok?200:409,"application/json",ok?"{\"ok\":true}":"{\"ok\":false}");
}
void HMWeb::setOutputMode() {
  if(!_gateway||!_server.hasArg("nodeId")||!_server.hasArg("index")||!_server.hasArg("mode")||!_server.hasArg("duration")) { _server.send(400,"application/json","{\"ok\":false}"); return; }
  uint32_t id=strtoul(_server.arg("nodeId").c_str(),nullptr,10);
  long index=_server.arg("index").toInt(), duration=_server.arg("duration").toInt();
  String mode=_server.arg("mode");
  if(index<0||index>=4||duration<100||duration>60000||(mode!="latching"&&mode!="momentary")) { _server.send(400,"application/json","{\"ok\":false}"); return; }
  bool ok=_gateway->setOutputMode(id,(uint8_t)index,mode=="momentary",(uint16_t)duration);
  _server.send(ok?200:409,"application/json",ok?"{\"ok\":true}":"{\"ok\":false}");
}
void HMWeb::removeNode() {
  if(!_gateway||!_server.hasArg("nodeId")){_server.send(400,"application/json","{\"ok\":false}");return;}
  uint32_t id=strtoul(_server.arg("nodeId").c_str(),nullptr,10);
  HMGateway::NodeRecord node;
  if(!_gateway->getNodeById(id,node)){_server.send(404,"application/json","{\"ok\":false}");return;}
  bool final=node.revoked;
  bool ok=final?_gateway->forgetRevokedNode(id):_gateway->revokeNode(id);
  log(String("Node verwijderen ")+id+(ok?(final?" voltooid":" gestart"):" mislukt"));
  _server.send(ok?200:409,"application/json",ok?(final?"{\"ok\":true,\"pending\":false}":"{\"ok\":true,\"pending\":true}"):"{\"ok\":false}");
}
