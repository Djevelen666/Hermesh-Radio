#include "HM_TlsIdentity.h"
#include <Arduino.h>
#include <esp_random.h>
#include <mbedtls/pk.h>
#include <mbedtls/x509_crt.h>
#include <psa/crypto.h>

#ifdef HERMESH_TLS_MIGRATION
// This header exists only in private-security and must never be published.
#include <HM_LegacyTlsIdentity.h>
#endif

namespace {
constexpr const char* certPath = "/hm_tls_cert.pem";
constexpr const char* keyPath = "/hm_tls_key.pem";
String certificate;
String privateKey;

int fillRandom(void*, unsigned char* bytes, size_t length) {
  esp_fill_random(bytes, length);
  return 0;
}

bool readPem(fs::FS& fs, const char* path, size_t limit, const char* marker, String& result) {
  File file = fs.open(path, "r");
  if (!file || file.size() < 80 || file.size() > limit) return false;
  result = file.readString();
  file.close();
  return result.length() >= 80 && result.startsWith(marker) && result.indexOf("-----END ") > 0;
}

bool identityMatches() {
  if(psa_crypto_init()!=PSA_SUCCESS)return false;
  mbedtls_x509_crt cert;mbedtls_x509_crt_init(&cert);
  mbedtls_pk_context key;mbedtls_pk_init(&key);
  int parsed=mbedtls_x509_crt_parse(&cert,(const unsigned char*)certificate.c_str(),certificate.length()+1);
  if(!parsed)parsed=mbedtls_pk_parse_key(&key,(const unsigned char*)privateKey.c_str(),
                                        privateKey.length()+1,nullptr,0,
                                        fillRandom,nullptr);
  const bool matched=!parsed && mbedtls_pk_check_pair(&cert.pk,&key,
                                      fillRandom,nullptr)==0;
  mbedtls_pk_free(&key);mbedtls_x509_crt_free(&cert);
  return matched;
}

#ifdef HERMESH_TLS_MIGRATION
bool storeIfMissing(fs::FS& fs, const char* path, const char* content, size_t length) {
  if (fs.exists(path)) return true;
  const String temp = String(path) + ".tmp";
  File file = fs.open(temp, "w");
  if (!file) return false;
  const bool written = file.write((const uint8_t*)content, length) == length;
  file.flush(); file.close();
  if (!written || !fs.rename(temp, path)) { fs.remove(temp); return false; }
  return true;
}
#endif
}

bool loadHermeshTlsIdentity(fs::FS& fs) {
#ifdef HERMESH_TLS_MIGRATION
  if (!storeIfMissing(fs, certPath, HM_TLS_CERT, sizeof(HM_TLS_CERT) - 1) ||
      !storeIfMissing(fs, keyPath, HM_TLS_KEY, sizeof(HM_TLS_KEY) - 1)) return false;
  Serial.println(F("TLS-identiteit naar priveopslag gemigreerd"));
#endif
  certificate = ""; privateKey = "";
  if (!readPem(fs, certPath, 4096, "-----BEGIN CERTIFICATE-----", certificate) ||
      !readPem(fs, keyPath, 4096, "-----BEGIN PRIVATE KEY-----", privateKey) ||
      !identityMatches()) {
    certificate = ""; privateKey = "";
    Serial.println(F("TLS-identiteit ontbreekt of is ongeldig; HTTPS blijft uit"));
    return false;
  }
  return true;
}

const char* hermeshTlsCertificate() { return certificate.c_str(); }
const char* hermeshTlsPrivateKey() { return privateKey.c_str(); }
size_t hermeshTlsCertificateSize() { return certificate.length() + 1; }
size_t hermeshTlsPrivateKeySize() { return privateKey.length() + 1; }
