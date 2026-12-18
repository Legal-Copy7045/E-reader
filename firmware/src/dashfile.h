// The dashboard file (dashboard.json) in the device's flash (LittleFS).
#pragma once

#include <Arduino.h>

#include "dashcore.h"

namespace dashfile {
bool begin();                                   // mounts the file system (formats it on first start)
bool load(dash::Config& out, String& err);      // false when missing or invalid
String read();                                  // the saved text, "" when none
bool save(const String& json, dash::Config& out, String& err);  // checks before saving
}
