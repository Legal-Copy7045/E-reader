#include "updater.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <Update.h>
#include <WiFi.h>

#include "board.h"
#include "dashcore.h"
#include "display.h"

namespace updater {

static String latest_version, ota_path, ota_md5, last_status = "Not checked yet";
static uint32_t last_check = 0;
static bool want_check = false, want_install = false, checked_once = false;
static int installed_day = -1;

static String manifest_url() { return String(UPDATE_BASE_URL) + EPD_VARIANT + "/manifest.json"; }

static bool check() {
    NetworkClientSecure client;
    client.useBuiltinCACertBundle();
    HTTPClient http;
    http.setTimeout(10000);
    if (!http.begin(client, manifest_url())) return false;
    const int code = http.GET();
    if (code != 200) {
        last_status = "Update check failed (HTTP " + String(code) + ")";
        http.end();
        return false;
    }
    JsonDocument doc;
    DeserializationError e = deserializeJson(doc, http.getStream());
    http.end();
    if (e) {
        last_status = "Update check failed (bad manifest)";
        return false;
    }
    latest_version = doc["version"] | "";
    ota_path = doc["builds"][0]["ota"]["path"] | "";
    ota_md5 = doc["builds"][0]["ota"]["md5"] | "";
    if (latest_version.isEmpty() || ota_path.isEmpty() || ota_md5.length() != 32 || ota_path.indexOf("..") >= 0) {
        last_status = "Update check failed (incomplete manifest)";
        latest_version = "";
        return false;
    }
    last_status = available() ? "Version " + latest_version + " is available" : "Up to date";
    checked_once = true;
    return true;
}

static void install() {
    if (!available()) return;
    display::show_message("Updating", "to version " + latest_version);
    while (display::busy()) delay(100);
    NetworkClientSecure client;
    client.useBuiltinCACertBundle();
    HTTPClient http;
    http.setTimeout(20000);
    const String url = String(UPDATE_BASE_URL) + EPD_VARIANT + "/" + ota_path;
    if (!http.begin(client, url) || http.GET() != 200) {
        last_status = "Update download failed";
        http.end();
        return;
    }
    const int len = http.getSize();
    if (len < 100000 || !Update.begin(len, U_FLASH) || !Update.setMD5(ota_md5.c_str())) {
        last_status = "Update failed to start";
        http.end();
        return;
    }
    const size_t written = Update.writeStream(*http.getStreamPtr());
    http.end();
    if (written != static_cast<size_t>(len) || !Update.end() || Update.hasError()) {
        Update.abort();
        last_status = "Update failed: download incomplete or checksum wrong; firmware not changed";
        Serial.printf("[update] %s\n", last_status.c_str());
        return;
    }
    display::show_message("Updated", "Restarting with version " + latest_version);
    while (display::busy()) delay(100);
    ESP.restart();
}

void loop(bool auto_update, uint8_t hour) {
    if (!WiFi.isConnected()) return;
    const uint32_t now = millis();
    // First check two minutes after start, then every six hours.
    if (want_check || (!checked_once && now > 120000 && now - last_check > 600000) ||
        (checked_once && now - last_check > 6UL * 3600 * 1000)) {
        want_check = false;
        last_check = now;
        check();
    }
    if (want_install) {
        want_install = false;
        install();
        return;
    }
    if (auto_update && available()) {
        time_t t = time(nullptr);
        struct tm tmv;
        localtime_r(&t, &tmv);
        if (t > 1600000000 && tmv.tm_hour == hour && tmv.tm_yday != installed_day) {
            installed_day = tmv.tm_yday;
            install();
        }
    }
}

void check_now() { want_check = true; }
void install_now() { want_install = true; }
bool available() { return !latest_version.isEmpty() && dash::compare_versions(latest_version.c_str(), FW_VERSION) > 0; }
String latest() { return latest_version; }
String status() { return last_status; }

}  // namespace updater
