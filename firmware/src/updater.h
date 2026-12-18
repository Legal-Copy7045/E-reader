// Over-the-air updates from the released firmware on GitHub Pages (written only by the release path). The device
// checks a few times a day for the manifest of its own panel's build, and installs a newer version itself at the
// hour set in settings (or when asked on the settings page). The download is checked against the manifest's MD5
// over a verified HTTPS connection before it is applied.
#pragma once

#include <Arduino.h>

namespace updater {
void loop(bool auto_update, uint8_t hour);
void check_now();            // on the next loop()
void install_now();          // on the next loop(), if a newer version is known
bool available();
String latest();             // "" until checked
String status();
}
