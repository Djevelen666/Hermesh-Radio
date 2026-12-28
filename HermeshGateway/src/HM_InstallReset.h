#pragma once
#include <FS.h>

namespace HMInstall {
String newToken();
String identity(fs::FS& fs);
bool armReset(fs::FS& fs);
bool finishReset(fs::FS& fs);
}
