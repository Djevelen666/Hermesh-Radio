#include "HM_WifiSetup.h"
#include "HM_TlsIdentity.h"
#include <Arduino.h>
#include <BLEDevice.h>
#include <WiFi.h>
#include <esp_tls.h>
#include <esp_wifi.h>
#include <lwip/inet.h>
#include <lwip/sockets.h>
#include <mbedtls/platform_util.h>

namespace {
constexpr char serviceUuid[] = "27663c92-1932-4c06-9fd8-ef510667490c";
constexpr uint16_t setupPort = 8443;
constexpr uint32_t setupDuration = 180000;

struct Credentials {
  char ssid[33] = {};
  char password[65] = {};
  ~Credentials() { mbedtls_platform_zeroize(password, sizeof(password)); }
};

bool readExact(esp_tls_t* tls, void* output, size_t length) {
  auto* bytes = static_cast<uint8_t*>(output);
  while (length) {
    const int count = esp_tls_conn_read(tls, bytes, length);
    if (count <= 0) return false;
    bytes += count;
    length -= count;
  }
  return true;
}

bool receiveCredentials(int socketFd, Credentials& credentials) {
  timeval timeout = {5, 0};
  setsockopt(socketFd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
  setsockopt(socketFd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
  esp_tls_t* tls = esp_tls_init();
  if (!tls) { close(socketFd); return false; }

  esp_tls_cfg_server_t config = {};
  config.servercert_buf = reinterpret_cast<const unsigned char*>(hermeshTlsCertificate());
  config.servercert_bytes = hermeshTlsCertificateSize();
  config.serverkey_buf = reinterpret_cast<const unsigned char*>(hermeshTlsPrivateKey());
  config.serverkey_bytes = hermeshTlsPrivateKeySize();
  config.tls_handshake_timeout_ms = 5000;

  uint8_t header[6] = {};
  bool received = false;
  if (esp_tls_server_session_create(&config, socketFd, tls) == 0 &&
      readExact(tls, header, sizeof(header)) &&
      memcmp(header, "HMW1", 4) == 0 &&
      header[4] > 0 && header[4] <= 32 && header[5] <= 64 &&
      readExact(tls, credentials.ssid, header[4]) &&
      readExact(tls, credentials.password, header[5]) &&
      strlen(credentials.ssid) == header[4] && strlen(credentials.password) == header[5]) {
    const uint8_t accepted = 1;
    received = esp_tls_conn_write(tls, &accepted, sizeof(accepted)) == sizeof(accepted);
  }
  esp_tls_server_session_delete(tls);
  close(socketFd);
  return received;
}

bool tryCredentials(const Credentials& credentials, uint32_t start) {
  if (esp_wifi_set_storage(WIFI_STORAGE_RAM) != ESP_OK) return false;
  WiFi.begin(credentials.ssid, credentials.password);
  const uint32_t attempt = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - attempt < 18000 &&
         millis() - start < setupDuration) delay(100);

  wifi_config_t config = {};
  const bool saved = WiFi.status() == WL_CONNECTED &&
    esp_wifi_get_config(WIFI_IF_STA, &config) == ESP_OK &&
    esp_wifi_set_storage(WIFI_STORAGE_FLASH) == ESP_OK &&
    esp_wifi_set_config(WIFI_IF_STA, &config) == ESP_OK;
  mbedtls_platform_zeroize(&config, sizeof(config));
  if (!saved) WiFi.disconnect();
  return saved;
}

bool runWifiSetup() {
  char name[24];
  const auto id = static_cast<unsigned>(ESP.getEfuseMac() >> 24) & 0xFFFFFF;
  snprintf(name, sizeof(name), "Hermesh-%06X", id);
  WiFi.mode(WIFI_AP_STA);
  WiFi.setAutoReconnect(false);
  if (!WiFi.softAP(name, nullptr, 1, false, 1)) {
    WiFi.mode(WIFI_STA);
    return false;
  }

  const int listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  sockaddr_in address = {};
  address.sin_family = AF_INET;
  address.sin_port = htons(setupPort);
  address.sin_addr.s_addr = static_cast<uint32_t>(WiFi.softAPIP());
  bool connected = false;
  if (listener >= 0 && bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0 &&
      listen(listener, 1) == 0) {
    BLEAdvertising* advertising = nullptr;
    if (BLEDevice::init(name)) {
      advertising = BLEDevice::getAdvertising();
      BLEAdvertisementData advertisement;
      advertisement.setFlags(0x06);
      advertisement.setCompleteServices(BLEUUID(serviceUuid));
      // UUID en de zes tekens van het apparaat passen in één BLE-advertentie.
      advertisement.setName(name + strlen("Hermesh-"));
      advertising->setAdvertisementData(advertisement);
      advertising->setScanResponse(false);
      advertising->start();
    }

    Serial.println(F("Wifi-installatie via de Hermesh-app is beschikbaar."));
    const uint32_t start = millis();
    while (!connected && millis() - start < setupDuration) {
      fd_set sockets;
      FD_ZERO(&sockets);
      FD_SET(listener, &sockets);
      timeval wait = {0, 250000};
      const int ready = select(listener + 1, &sockets, nullptr, nullptr, &wait);
      if (ready < 0) break;
      if (!ready) continue;
      const int client = accept(listener, nullptr, nullptr);
      if (client < 0) continue;
      Credentials credentials;
      if (receiveCredentials(client, credentials)) connected = tryCredentials(credentials, start);
    }
    if (advertising) {
      advertising->stop();
      BLEDevice::deinit(true);
    }
  }
  if (listener >= 0) close(listener);
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  return connected;
}
}

void connectHermeshWifi() {
  WiFi.mode(WIFI_STA);
  wifi_config_t saved = {};
  if (esp_wifi_get_config(WIFI_IF_STA, &saved) != ESP_OK) {
    Serial.println(F("Opgeslagen wifi-instellingen konden niet worden gelezen."));
    return;
  }
  const bool configured = saved.sta.ssid[0] != 0;
  mbedtls_platform_zeroize(&saved, sizeof(saved));
  if (configured) {
    WiFi.setAutoReconnect(true);
    WiFi.begin();
    const uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) delay(100);
  } else {
    runWifiSetup();
  }
  if (WiFi.status() == WL_CONNECTED) {
    Serial.print(F("Wifi verbonden. IP-adres: "));
    Serial.println(WiFi.localIP());
  } else {
    Serial.println(F("Gateway start zonder wifi."));
  }
}
