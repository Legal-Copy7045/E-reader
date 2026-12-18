#include "net.h"

#include <ESPmDNS.h>
#include <WiFi.h>
#include <esp_wifi.h>

namespace net {

static String host, ap_pass, ap_name;
static bool ap = false, mdns = false;
static uint32_t lost_since = 0, connected_since = 0;

bool has_saved_network() {
    wifi_config_t c;
    if (esp_wifi_get_config(WIFI_IF_STA, &c) != ESP_OK) return false;
    return c.sta.ssid[0] != 0;
}

static void start_ap() {
    if (ap) return;
    WiFi.mode(WIFI_AP_STA);
    WiFi.softAP(ap_name.c_str(), ap_pass.c_str());
    ap = true;
    Serial.printf("[net] setup hotspot %s on %s\n", ap_name.c_str(), WiFi.softAPIP().toString().c_str());
}

static void stop_ap() {
    if (!ap) return;
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_STA);
    ap = false;
    Serial.println("[net] setup hotspot off");
}

void begin(const String& hostname, const String& ap_password) {
    host = hostname;
    ap_pass = ap_password;
    ap_name = "EPaper-" + hostname.substring(hostname.length() - 6);
    WiFi.persistent(true);
    WiFi.setHostname(host.c_str());
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    if (has_saved_network()) WiFi.begin();
    else start_ap();
    lost_since = millis();
}

void loop() {
    const uint32_t now = millis();
    if (WiFi.status() == WL_CONNECTED) {
        if (!connected_since) {
            connected_since = now;
            Serial.printf("[net] on %s as %s\n", WiFi.SSID().c_str(), WiFi.localIP().toString().c_str());
            if (!mdns && MDNS.begin(host.c_str())) {
                MDNS.addService("http", "tcp", 80);
                mdns = true;
            }
        }
        lost_since = 0;
        // Keep the hotspot a little longer so a phone on it sees the new address.
        if (ap && now - connected_since > 120000) stop_ap();
    } else {
        connected_since = 0;
        if (!lost_since) lost_since = now;
        if (!ap && now - lost_since > 60000) start_ap();
    }
}

bool join(const String& ssid, const String& pass, uint32_t timeout_ms) {
    WiFi.mode(ap ? WIFI_AP_STA : WIFI_STA);
    WiFi.begin(ssid.c_str(), pass.c_str());
    const uint32_t t0 = millis();
    while (millis() - t0 < timeout_ms) {
        if (WiFi.status() == WL_CONNECTED) return true;
        delay(200);
    }
    return false;
}

bool connected() { return WiFi.status() == WL_CONNECTED; }
String ip() { return connected() ? WiFi.localIP().toString() : String(); }
String ssid() { return WiFi.SSID(); }
bool ap_on() { return ap; }
String ap_ssid() { return ap_name; }
String ap_ip() { return ap ? WiFi.softAPIP().toString() : String(); }
int rssi() { return connected() ? WiFi.RSSI() : 0; }

}  // namespace net
