// Device settings, kept in flash (NVS). The Home Assistant token is stored here and never sent back out:
// the settings page only says whether one is saved.
#pragma once

#include <Arduino.h>

struct Settings {
    String name = "E-Paper Dashboard";  // shown on the setup screen, and the HA sensor names
    String ha_url;                      // http://homeassistant.local:8123 or https://...
    String ha_token;                    // long-lived access token
    String tz = "GMT0BST,M3.5.0/1,M10.5.0";  // POSIX TZ string
    bool push_sensors = true;           // publish the board's temperature, humidity and battery to HA
    bool auto_update = true;            // install released updates by itself
    uint8_t update_hour = 3;            // local hour for automatic updates
    uint16_t refresh_minutes = 0;       // 0 = use the dashboard file's refresh_minutes (or 30)
    String pin;                         // 8 digits: the settings page password
    String ap_pass;                     // 12 letters and digits: the setup hotspot's Wi-Fi password
};

namespace settings {
void begin();                 // loads, and creates the PIN on first start
Settings get();               // a copy
void save(const Settings& s);
void forget_wifi();
String hostname();            // epaper-xxxxxx (from the MAC address)
}
