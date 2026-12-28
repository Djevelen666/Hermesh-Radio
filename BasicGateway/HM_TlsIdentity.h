#pragma once
#include <FS.h>

// Device identity lives in private LittleFS files, never in a public firmware image.
bool loadHermeshTlsIdentity(fs::FS& filesystem);
const char* hermeshTlsCertificate();
const char* hermeshTlsPrivateKey();
size_t hermeshTlsCertificateSize();
size_t hermeshTlsPrivateKeySize();
