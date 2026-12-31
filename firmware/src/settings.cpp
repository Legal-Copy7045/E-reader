#include "settings.h"

#include <Preferences.h>
#include <WiFi.h>
#include <esp_mac.h>
#include <bootloader_random.h>
#include <esp_random.h>

namespace settings {

static Settings g;
static SemaphoreHandle_t mtx;

// Runs before Wi-Fi starts, so the hardware entropy source is switched on for it.
static String new_pin() {
    char buf[9];
    bootloader_random_enable();
    for (int i = 0; i < 8; ++i) buf[i] = '0' + (esp_random() % 10);
    bootloader_random_disable();
    buf[8] = 0;
    return buf;
}

// The setup hotspot's password: 12 characters without look-alikes (0/O, 1/I/L), about 59 bits, so a captured
// handshake can't be cracked offline the way an 8-digit number can.
static String new_ap_pass() {
    static const char kSet[] = "23456789ABCDEFGHJKMNPQRSTUVWXYZ";
    char buf[13];
    bootloader_random_enable();
    for (int i = 0; i < 12; ++i) buf[i] = kSet[esp_random() % (sizeof kSet - 1)];
    bootloader_random_disable();
    buf[12] = 0;
    return buf;
}

void begin() {
    mtx = xSemaphoreCreateMutex();
    Preferences p;
    p.begin("epd", false);
    g.name = p.getString("name", g.name);
    g.ha_url = p.getString("ha_url", "");
    g.ha_token = p.getString("ha_token", "");
    g.tz = p.getString("tz", g.tz);
    g.push_sensors = p.getBool("push", true);
    g.auto_update = p.getBool("auto_upd", true);
    g.update_hour = p.getUChar("upd_hour", 3);
    g.refresh_minutes = p.getUShort("refresh_min", 0);
    g.pin = p.getString("pin", "");
    if (g.pin.length() != 8) {
        g.pin = new_pin();
        p.putString("pin", g.pin);
    }
    g.ap_pass = p.getString("ap_pass", "");
    if (g.ap_pass.length() != 12) {
        g.ap_pass = new_ap_pass();
        p.putString("ap_pass", g.ap_pass);
    }
    p.end();
}

Settings get() {
    xSemaphoreTake(mtx, portMAX_DELAY);
    Settings s = g;
    xSemaphoreGive(mtx);
    return s;
}

void save(const Settings& s) {
    xSemaphoreTake(mtx, portMAX_DELAY);
    g = s;
    Preferences p;
    p.begin("epd", false);
    p.putString("name", s.name);
    p.putString("ha_url", s.ha_url);
    p.putString("ha_token", s.ha_token);
    p.putString("tz", s.tz);
    p.putBool("push", s.push_sensors);
    p.putBool("auto_upd", s.auto_update);
    p.putUChar("upd_hour", s.update_hour);
    p.putUShort("refresh_min", s.refresh_minutes);
    p.putString("pin", s.pin);
    p.end();
    xSemaphoreGive(mtx);
}

void forget_wifi() { WiFi.disconnect(true, true); }

String hostname() {
    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    char buf[16];
    snprintf(buf, sizeof buf, "epaper-%02x%02x%02x", mac[3], mac[4], mac[5]);
    return buf;
}

}  // namespace settings
