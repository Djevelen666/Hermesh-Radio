#include <SPI.h>
#include <LittleFS.h>
#include <HM_RadioConfig.h>
#include <HM_Gateway.h>
#include <HM_Web.h>
#include <HM_InstallReset.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <esp_heap_caps.h>
#include <mbedtls/platform.h>
#include "HM_TlsProxy.h"
#include "HM_TlsIdentity.h"
#include "HM_UsbWebUpload.h"
#include "HM_WifiSetup.h"
#include "HM_WebBundle.h"
#include <time.h>
#include <ctype.h>

// ESP32-S3 gateway pinnen
static const int LORA_SCK = 12;
static const int LORA_MISO = 13;
static const int LORA_MOSI = 11;
static const int LORA_SS = 5;
static const int LORA_RESET = 14;
static const int LORA_DIO0 = 2;

HMGateway gateway;
HMWeb web;
HMUpdateManager updates;
HMUsbWebUpload usbWeb;
static bool discoveryActive = false;
static bool httpsReady = false;
static IPAddress discoveryAddress;

// Houd kleine TLS-structuren in intern RAM; plaats de grote handshake- en
// transportbuffers in PSRAM, zodat web en Connexoon elkaar niet verdringen.
static void* hermeshTlsCalloc(size_t count,size_t size) {
  if(size && count>SIZE_MAX/size) return nullptr;
  const size_t bytes=count*size;
  if(bytes>=4096 && psramFound()) {
    void* memory=heap_caps_calloc(count,size,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(memory) return memory;
  }
  void* memory=heap_caps_calloc(count,size,MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
  return memory ? memory : heap_caps_calloc(count,size,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
}
static void hermeshTlsFree(void* memory) { heap_caps_free(memory); }

static void updateGatewayDiscovery() {
  const bool connected = httpsReady && WiFi.status() == WL_CONNECTED;
  const IPAddress address = connected ? WiFi.localIP() : IPAddress();
  if (discoveryActive && (!connected || address != discoveryAddress)) {
    MDNS.end();
    discoveryActive = false;
  }
  if (connected && !discoveryActive && MDNS.begin("smithome")) {
    MDNS.addService("hermesh", "tcp", 443);
    discoveryAddress = address;
    discoveryActive = true;
    Serial.print(F("Gateway vindbaar via mDNS op "));
    Serial.println(address);
  }
}

// Alleen-lezen radiometingen voor diagnose via de USB-seriële monitor.
static void reportRadioHealth() {
  static uint32_t lastReport = 0;
  uint32_t now = millis();
  if ((uint32_t)(now - lastReport) < 15000UL) return;
  lastReport = now;
  const HMRadio::RadioState& s = HMRadio::radioState();
  Serial.printf("Gateway radio t=%lu ver=%02X op=%02X irq=%02X sync=%02X "
                "frf=%02X%02X%02X modem=%02X/%02X rx=%u crc=%u txfail=%u\n",
                (unsigned long)now,
                HMRadio::readRadioRegister(LORA_SS, 0x42),
                HMRadio::readRadioRegister(LORA_SS, 0x01),
                HMRadio::readRadioRegister(LORA_SS, 0x12),
                HMRadio::readRadioRegister(LORA_SS, 0x39),
                HMRadio::readRadioRegister(LORA_SS, 0x06),
                HMRadio::readRadioRegister(LORA_SS, 0x07),
                HMRadio::readRadioRegister(LORA_SS, 0x08),
                HMRadio::readRadioRegister(LORA_SS, 0x1D),
                HMRadio::readRadioRegister(LORA_SS, 0x1E),
                (unsigned)s.rxPackets, (unsigned)s.rxCrcErrors, (unsigned)s.failures);
}


static bool otaBootPendingVerification() {
  const esp_partition_t* running=esp_ota_get_running_partition();
  esp_ota_img_states_t state;
  return running && esp_ota_get_state_partition(running,&state)==ESP_OK &&
    state==ESP_OTA_IMG_PENDING_VERIFY;
}

static void rollbackOtaIfPending(const __FlashStringHelper* reason) {
  if(!otaBootPendingVerification()) return;
  Serial.print(F("OTA bootcontrole mislukt: ")); Serial.println(reason);
  Serial.println(F("Terugrollen naar de vorige firmware..."));
  esp_ota_mark_app_invalid_rollback_and_reboot();
  delay(1000);
}

static void confirmOtaBoot() {
  if(!otaBootPendingVerification()) return;
  esp_err_t result=esp_ota_mark_app_valid_cancel_rollback();
  Serial.println(result==ESP_OK ? F("OTA bootcontrole geslaagd; firmware bevestigd") : F("OTA bevestigen mislukt"));
}

void onPairRequest(uint32_t id, int rssi) {
  Serial.print(F("PAIR REQUEST node=")); Serial.print(id, HEX);
  Serial.print(F(" RSSI=")); Serial.println(rssi);
  Serial.println(F("Typ 'a' om de laatst gemelde node goed te keuren, of 'r' om te weigeren."));
}

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println();
  Serial.println(F("Hermesh Gateway v" HERMESH_GATEWAY_VERSION " boot"));
  if(psramFound()) {
    const int tlsAllocator=mbedtls_platform_set_calloc_free(hermeshTlsCalloc,hermeshTlsFree);
    Serial.printf("TLS grote buffers in PSRAM: %s (%u KB)\n",
      tlsAllocator==0?"actief":"mislukt",(unsigned)(ESP.getPsramSize()/1024));
  }

  Serial.println(F("LittleFS initialisatie..."));
  // Een mislukte mount mag de installatie nooit automatisch formatteren.
  if (!LittleFS.begin(false) || !HMInstall::finishReset(LittleFS)) {
    Serial.println(F("ERROR: LittleFS mount of installatiereset mislukt"));
    rollbackOtaIfPending(F("LittleFS niet beschikbaar"));
    while (true) delay(1000);
  }
#ifndef HERMESH_TLS_MIGRATION
  if (!installHermeshWebBundle(LittleFS)) {
    Serial.println(F("ERROR: OTA-webbestanden konden niet worden geïnstalleerd"));
    rollbackOtaIfPending(F("webbestanden installeren mislukt"));
    while (true) delay(1000);
  }
#endif
  if (!loadHermeshTlsIdentity(LittleFS)) {
    Serial.println(F("ERROR: TLS-identiteit ontbreekt"));
    rollbackOtaIfPending(F("TLS-identiteit ontbreekt"));
    while (true) delay(1000);
  }
  Serial.println(F("WiFi initialisatie..."));
  connectHermeshWifi();

  Serial.println(F("SPI initialisatie..."));
  configTzTime("CET-1CEST,M3.5.0,M10.5.0/3", "pool.ntp.org", "time.google.com");
  SPI.begin(LORA_SCK, LORA_MISO, LORA_MOSI, LORA_SS);

  Serial.println(F("LoRa initialisatie..."));
  if (!HMRadio::begin(LORA_SS, LORA_RESET, LORA_DIO0)) {
    Serial.println(F("ERROR: RFM95 init failed"));
    rollbackOtaIfPending(F("RFM95 initialisatie mislukt"));
    while (true) delay(1000);
  }

  Serial.println(F("Gateway initialisatie..."));
  if (!gateway.begin(LittleFS)) {
    Serial.println(F("ERROR: registry init failed"));
    rollbackOtaIfPending(F("node-register initialisatie mislukt"));
    while (true) delay(1000);
  }
  gateway.setPairRequestCallback(onPairRequest);

  if (!updates.begin(LittleFS,gateway,HERMESH_GATEWAY_VERSION)) {
    Serial.println(F("ERROR: Updater initialisatie mislukt"));
    rollbackOtaIfPending(F("updater initialisatie mislukt"));
    while (true) delay(1000);
  }

  Serial.println(F("Webinterface initialisatie..."));
  if (!web.begin(gateway, LittleFS, true, &updates)) {
    Serial.println(F("ERROR: Webserver/API initialisatie mislukt"));
    rollbackOtaIfPending(F("webserver initialisatie mislukt"));
    while (true) delay(1000);
  }
  httpsReady = startHermeshTls(web);
  if (!httpsReady) {
    Serial.println(F("ERROR: HTTPS kon niet starten"));
    rollbackOtaIfPending(F("HTTPS initialisatie mislukt"));
  } else confirmOtaBoot();
  updateGatewayDiscovery();
  web.log("Gateway boot voltooid");
  web.log("API actief: /api/nodes, /api/pending en POST /api/node/output");

  Serial.println();
  Serial.println(F("================================"));
  Serial.println(F("Hermesh Gateway READY"));
  Serial.print(F("Webinterface IP: "));
  if (WiFi.getMode() & WIFI_AP) Serial.println(WiFi.softAPIP());
  else Serial.println(WiFi.localIP());
  Serial.println(F("API: /api/nodes, /api/node/output, /api/node/config, /api/node/i2c, /api/node/remove"));
  Serial.println(F("Webupdate: open /update"));
  Serial.println(F("Seriele commando's: a/r/l/z (z herstart alleen de radio)"));
  Serial.println(F("================================"));
}

void loop() {
  static uint32_t lastDiscoveryCheck = 0;
  if ((uint32_t)(millis() - lastDiscoveryCheck) >= 3000UL) {
    lastDiscoveryCheck = millis();
    updateGatewayDiscovery();
  }
  gateway.poll();
  web.handleClient();
  updates.poll();
  usbWeb.poll();
  reportRadioHealth();

  static String serialLine;
  while (Serial.available()) {
    char c = Serial.read();
    if(usbWeb.active()){usbWeb.accept((uint8_t)c);continue;}
    if(c=='\r' || c=='\n') {
      if(serialLine.startsWith("webfile ")) {
        usbWeb.start(LittleFS,serialLine);serialLine="";continue;
      }
      if(serialLine=="somfy-caps") {
        Serial.println(web.requestConnexoonCapabilityDiagnostic()?F("SOMFY CAP aangevraagd"):F("SOMFY CAP niet geconfigureerd"));
      }
      if(serialLine=="usb-admin-recover") {
        String newCode;
        if(web.rotateAdminFromUsb(newCode)) {
          Serial.print(F("ADMIN RECOVERY CODE: ")); Serial.println(newCode);
          Serial.println(F("Bewaar deze code; eerder ingelogde beheerderstoestellen moeten opnieuw aanmelden."));
        } else Serial.println(F("ADMIN RECOVERY FAILED"));
        for(unsigned int i=0;i<newCode.length();i++)newCode.setCharAt(i,'0');
        newCode="";
      }
      if(serialLine.length()==22 && serialLine.startsWith("forgetrevoked ")) {
        bool valid=true;
        for(int i=14;i<22;i++)if(!isxdigit((unsigned char)serialLine[i]))valid=false;
        uint32_t id=valid?strtoul(serialLine.c_str()+14,nullptr,16):0;
        Serial.println(valid && id && gateway.forgetRevokedNode(id)?F("FORGET OK"):F("FORGET FAILED"));
      }
      if(serialLine.length()==83 && serialLine.startsWith("securekey ") && serialLine[18]==' ') {
        bool valid=true;uint32_t id=0;uint8_t key[32]={0};
        for(int i=10;i<18;i++) {if(!isxdigit((unsigned char)serialLine[i]))valid=false;else id=(id<<4)|(uint8_t)(isdigit(serialLine[i])?serialLine[i]-'0':tolower(serialLine[i])-'a'+10);}
        for(int i=0;i<32;i++) {
          char a=serialLine[19+2*i],b=serialLine[20+2*i];
          if(!isxdigit((unsigned char)a)||!isxdigit((unsigned char)b)){valid=false;break;}
          key[i]=(uint8_t)strtoul(serialLine.substring(19+2*i,21+2*i).c_str(),nullptr,16);
        }
        bool ok=valid && gateway.provisionKey(id,key);memset(key,0,sizeof(key));
        Serial.println(ok?F("SECUREKEY OK"):F("SECUREKEY FAILED"));
      }
      for(unsigned int i=0;i<serialLine.length();i++)serialLine.setCharAt(i,'0');
      serialLine="";continue;
    }
    if(serialLine.length() || c=='s' || c=='w' || c=='f' || c=='u') {
      if(serialLine.length()<110)serialLine+=c;continue;
    }
    if (c == 'a' || c == 'r') {
      uint32_t id; int rssi;
      if (gateway.getPending(0, id, rssi)) {
        bool ok = (c == 'a') ? gateway.approvePairing(id) : gateway.rejectPairing(id);
        Serial.println(ok ? F("Command accepted") : F("Command failed"));
      } else Serial.println(F("No pending pairing request"));
    } else if (c == 'z') {
      bool ok = HMRadio::begin(LORA_SS, LORA_RESET, LORA_DIO0);
      Serial.println(ok ? F("Gateway radio herstart geslaagd") : F("Gateway radio herstart mislukt"));
    } else if (c == 'l') {
      Serial.print(F("Paired nodes: ")); Serial.println(gateway.pairedCount());
      for (uint8_t i = 0; i < 64; ++i) {
        HMGateway::NodeRecord n;
        if (!gateway.getNode(i, n)) break;
        Serial.print(F("ID=")); Serial.print(n.nodeId, HEX);
        Serial.print(F(" addr=")); Serial.print(n.address);
        Serial.print(F(" paired=")); Serial.print(n.paired);
        Serial.print(F(" revoked=")); Serial.print(n.revoked);
        Serial.print(F(" ageMs="));
        if(n.lastSeen) Serial.print((uint32_t)(millis()-n.lastSeen));
        else Serial.print(F("never"));
        Serial.print(F(" rssi=")); Serial.print(n.lastRssi);
        Serial.print(F(" aht=")); Serial.print(n.ahtValid ? F("ok") : F("geen"));
        Serial.print(F(" i2c=")); Serial.print(n.i2cEnabled);
        Serial.print(F(" count=")); Serial.print(n.i2cCount);
        Serial.print(F(" flags=")); Serial.print(n.i2cFlags,HEX);
        Serial.print(F(" addrs="));
        for(uint8_t j=0;j<n.i2cCount;j++) {if(j) Serial.print(',');Serial.print(n.i2cAddresses[j],HEX);}
        Serial.print(F(" interval=")); Serial.print(n.ahtInterval);
        Serial.print(F(" sample=")); Serial.print(n.ahtSample);
        Serial.print(F(" sensorAgeMs="));
        if(n.sensorSeen) Serial.println((uint32_t)(millis()-n.sensorSeen));
        else Serial.println(F("never"));
      }
    }
  }
}
