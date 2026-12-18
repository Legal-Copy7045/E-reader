// The e-paper screen. Drawing runs in its own task: a colour refresh takes up to ~30 s, and Wi-Fi and Home
// Assistant keep running meanwhile. show_*() hands over a screen and returns at once; a newer screen replaces one
// that hasn't started drawing yet.
#pragma once

#include <Arduino.h>

#include "dashcore.h"

namespace display {

struct SetupInfo {
    String name, version, panel;
    String wifi;        // "Home network (192.168.1.20)" or "Not set up"
    String hotspot;     // "EPaper-a1b2c3" when the setup hotspot is on
    String hotspot_pass;  // its Wi-Fi password, shown only while it is on
    String address;     // the settings page
    String door;        // its one-time sign-in address while USER's door is open
    String pin;
    String ha;          // Home Assistant status line
};

void begin();
void show_dashboard(const dash::View& v, dash::Page page, int index, int count);
void show_setup(const SetupInfo& info);
void show_message(const String& title, const String& line);
bool busy();            // drawing, or a screen is waiting to be drawn
uint32_t last_refresh_ms();

}  // namespace display
