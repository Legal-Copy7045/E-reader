// Wi-Fi: joins the saved network; without one (or when it can't be reached for a minute) it also opens a setup
// hotspot, "EPaper-xxxxxx", whose password is the 8-digit PIN on the setup screen. The hotspot closes again once
// the device is on the home network.
#pragma once

#include <Arduino.h>

namespace net {
void begin(const String& hostname, const String& ap_password);
void loop();
bool join(const String& ssid, const String& pass, uint32_t timeout_ms);  // saves the network on success
bool connected();
bool has_saved_network();
String ip();          // "" when not on the home network
String ssid();        // the home network's name
bool ap_on();
String ap_ssid();
String ap_ip();
int rssi();
}
