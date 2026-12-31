// The settings page, served by the device on port 80 (home network and setup hotspot).
//
// Every request needs the 8-digit PIN from the device's setup screen (HTTP Basic auth, user "admin"). Wrong PINs
// are limited as dash::PinGuard describes; a device that entered the right PIN is remembered by a cookie. Every change also needs the page's own per-start form key,
// so another web site can't submit forms through a browser that knows the PIN. The Home Assistant token can be
// replaced but is never shown or sent back.
#pragma once

#include <Arduino.h>

namespace portal {

struct Hooks {
    void (*settings_changed)();   // Wi-Fi/HA/device settings saved
    void (*dashboard_changed)();  // a new dashboard file was saved
    void (*refresh)();            // redraw now
    String (*status_html)();      // extra status rows (already escaped)
    uint32_t (*refresh_minutes)();  // the refresh period in use, in minutes
};

void begin(const Hooks& hooks);
void loop();
void open_door();      // the setup screen is showing: a new device may sign in for 3 minutes with the door code
String door_code();   // the code to show while the door is open ("" when closed); goes in the address as ?door=
String escape(const String& s);

}  // namespace portal
