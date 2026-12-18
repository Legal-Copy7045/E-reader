// Adapted from github.com/Legal-Copy7045/watchgrapher (same protocol, same parser).
#include "improv.h"

#include <Arduino.h>
#include <WiFi.h>

#include <initializer_list>

#include "board.h"
#include "net.h"
#include "settings.h"

namespace improv {

enum : uint8_t { T_STATE = 0x01, T_ERROR = 0x02, T_RPC = 0x03, T_RESULT = 0x04 };
enum : uint8_t { S_READY = 0x02, S_PROVISIONING = 0x03, S_PROVISIONED = 0x04 };
enum : uint8_t { E_NONE = 0x00, E_INVALID = 0x01, E_UNKNOWN_CMD = 0x02, E_NO_CONNECT = 0x03 };
enum : uint8_t { C_WIFI = 0x01, C_STATE = 0x02, C_INFO = 0x03, C_SCAN = 0x04 };

static uint8_t buf[256];
static size_t n = 0;

static void send(uint8_t type, const uint8_t* data, uint8_t len) {
    uint8_t hdr[9] = {'I', 'M', 'P', 'R', 'O', 'V', 1, type, len};
    uint8_t sum = 0;
    for (uint8_t b : hdr) sum += b;
    for (uint8_t i = 0; i < len; ++i) sum += data[i];
    Serial.write(hdr, 9);
    if (len) Serial.write(data, len);
    Serial.write(sum);
    Serial.write('\n');
    Serial.flush();
}

static void send_byte(uint8_t type, uint8_t v) { send(type, &v, 1); }

static void send_result(uint8_t cmd, std::initializer_list<String> strs) {
    uint8_t d[250];
    size_t k = 2;
    for (const String& x : strs) {
        size_t l = std::min<size_t>(x.length(), 64);
        if (k + 1 + l > sizeof d) break;
        d[k++] = static_cast<uint8_t>(l);
        memcpy(d + k, x.c_str(), l);
        k += l;
    }
    d[0] = cmd;
    d[1] = static_cast<uint8_t>(k - 2);
    send(T_RESULT, d, static_cast<uint8_t>(k));
}

static String url() { return "http://" + WiFi.localIP().toString() + "/"; }

static void handle_rpc(const uint8_t* d, uint8_t len) {
    if (len < 2 || d[1] != len - 2) { send_byte(T_ERROR, E_INVALID); return; }
    const uint8_t cmd = d[0];
    const uint8_t* p = d + 2;
    const uint8_t plen = d[1];
    switch (cmd) {
        case C_WIFI: {
            if (plen < 2 || p[0] + 2 > plen) { send_byte(T_ERROR, E_INVALID); return; }
            String ssid(reinterpret_cast<const char*>(p) + 1, p[0]);
            uint8_t pl = p[1 + p[0]];
            if (2 + p[0] + pl > plen) { send_byte(T_ERROR, E_INVALID); return; }
            String pass(reinterpret_cast<const char*>(p) + 2 + p[0], pl);
            send_byte(T_STATE, S_PROVISIONING);
            if (!net::join(ssid, pass, 20000)) {
                send_byte(T_ERROR, E_NO_CONNECT);
                send_byte(T_STATE, S_READY);
                return;
            }
            send_byte(T_STATE, S_PROVISIONED);
            send_result(C_WIFI, {url()});
            return;
        }
        case C_STATE:
            if (net::connected()) {
                send_byte(T_STATE, S_PROVISIONED);
                send_result(C_STATE, {url()});
            } else {
                send_byte(T_STATE, S_READY);
            }
            return;
        case C_INFO:
            send_result(C_INFO, {"E-Paper Dashboard", FW_VERSION, "ESP32-S3", settings::hostname()});
            return;
        case C_SCAN: {
            int found = WiFi.scanNetworks();
            for (int i = 0; i < found; ++i)
                send_result(C_SCAN, {WiFi.SSID(i), String(WiFi.RSSI(i)),
                                     WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "NO" : "YES"});
            WiFi.scanDelete();
            send_result(C_SCAN, {});
            return;
        }
        default:
            send_byte(T_ERROR, E_UNKNOWN_CMD);
    }
}

// Byte-wise parser: resynchronises on the "IMPROV" header, so log output on the same port is ignored.
static void feed(uint8_t b) {
    static const char H[] = "IMPROV";
    if (n < 6) {
        if (b == static_cast<uint8_t>(H[n])) buf[n++] = b;
        else n = (b == 'I') ? (buf[0] = b, 1) : 0;
        return;
    }
    buf[n++] = b;
    if (n < 9) return;
    const uint8_t len = buf[8];
    if (n < static_cast<size_t>(9) + len + 1) {
        if (n >= sizeof buf) n = 0;
        return;
    }
    uint8_t sum = 0;
    for (size_t i = 0; i < static_cast<size_t>(9) + len; ++i) sum += buf[i];
    const bool ok = sum == buf[9 + len] && buf[6] == 1;
    const uint8_t type = buf[7];
    n = 0;
    if (!ok) { send_byte(T_ERROR, E_INVALID); return; }
    if (type == T_RPC) handle_rpc(buf + 9, len);
}

static void task(void*) {
    for (;;) {
        while (Serial.available() > 0) feed(static_cast<uint8_t>(Serial.read()));
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

void begin() { xTaskCreatePinnedToCore(task, "improv", 4096, nullptr, 2, nullptr, 0); }

}  // namespace improv
