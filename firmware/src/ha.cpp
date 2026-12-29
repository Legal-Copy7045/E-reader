#include "ha.h"

#include <ArduinoJson.h>
#include <ESPmDNS.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <WebSocketsClient.h>
#include <WiFi.h>

extern const uint8_t ca_bundle_start[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t ca_bundle_end[] asm("_binary_x509_crt_bundle_end");

namespace ha {

enum class St { Off, NoEntities, Waiting, Connecting, Auth, Ready, Refused, BadUrl };

static WebSocketsClient ws;
static dash::StateStore states;
static String base_url, token, host;
static uint16_t port = 0;
static bool tls = false, started = false;
static std::vector<std::string> ids;
static std::string weather;
static St st = St::Off;
static uint32_t next_id = 1, forecast_id = 0, subscribe_id = 0, last_forecast = 0, resolve_at = 0;
static String last_error;

static bool parse_url(const String& url, bool& secure, String& h, uint16_t& p) {
    String u = url;
    u.trim();
    if (u.startsWith("https://")) secure = true, u = u.substring(8);
    else if (u.startsWith("http://")) secure = false, u = u.substring(7);
    else return false;
    int slash = u.indexOf('/');
    if (slash >= 0) u = u.substring(0, slash);
    int colon = u.lastIndexOf(':');
    if (colon > 0) {
        long v = u.substring(colon + 1).toInt();
        if (v <= 0 || v > 65535) return false;
        p = static_cast<uint16_t>(v);
        h = u.substring(0, colon);
    } else {
        p = secure ? 443 : 80;
        h = u;
    }
    return h.length() > 0;
}

// homeassistant.local etc.: the core's resolver doesn't do mDNS, so look it up here.
static String resolve(const String& h) {
    if (!h.endsWith(".local")) return h;
    IPAddress ip = MDNS.queryHost(h.substring(0, h.length() - 6).c_str(), 2000);
    return ip == IPAddress() ? String() : ip.toString();
}

static void send(JsonDocument& doc) {
    String out;
    serializeJson(doc, out);
    ws.sendTXT(out);
}

static void request_forecast() {
    if (weather.empty() || st != St::Ready) return;
    JsonDocument d;
    forecast_id = next_id++;
    d["id"] = forecast_id;
    d["type"] = "call_service";
    d["domain"] = "weather";
    d["service"] = "get_forecasts";
    d["target"]["entity_id"] = weather;
    d["service_data"]["type"] = "daily";
    d["return_response"] = true;
    send(d);
    last_forecast = millis();
}

// Sends subscribe_entities for the current entity list. The first event after it holds every entity that exists.
static void subscribe() {
    JsonDocument d;
    subscribe_id = next_id++;
    d["id"] = subscribe_id;
    d["type"] = "subscribe_entities";
    JsonArray a = d["entity_ids"].to<JsonArray>();
    for (const auto& id : ids) a.add(id);
    send(d);
}

static void on_text(const uint8_t* data, size_t len) {
    JsonDocument doc;
    if (deserializeJson(doc, data, len)) return;
    const char* type = doc["type"] | "";
    if (!strcmp(type, "auth_required")) {
        JsonDocument d;
        d["type"] = "auth";
        d["access_token"] = token;
        send(d);
        st = St::Auth;
    } else if (!strcmp(type, "auth_invalid")) {
        // Don't keep retrying a refused token: Home Assistant may ban the address after repeated failures.
        st = St::Refused;
        last_error = "Home Assistant refused the token";
        ws.disconnect();
    } else if (!strcmp(type, "auth_ok")) {
        last_error = "";  // an error from before a reconnect doesn't describe this sign-in
        // Not cleared on a reconnect: the store keeps each entity's state from before the drop, so a change
        // missed while offline (an appliance that finished) still shows. A changed login clears it.
        subscribe();
    } else if (!strcmp(type, "event") && doc["id"] == subscribe_id) {
        // The first event after (re)subscribing holds every entity that exists: drop the ones it doesn't.
        states.apply_event(doc["event"], st != St::Ready);
        if (st != St::Ready) {
            st = St::Ready;
            last_error = "";
            request_forecast();
        }
    } else if (!strcmp(type, "result")) {
        const bool ok = doc["success"] | false;
        if (doc["id"] == forecast_id && ok) {
            states.apply_forecast(weather, doc["result"]["response"]);
        } else if (!ok) {
            last_error = String("Home Assistant: ") + (doc["error"]["message"] | "request failed");
            Serial.printf("[ha] %s\n", last_error.c_str());
        }
    }
}

static void on_event(WStype_t type, uint8_t* payload, size_t length) {
    switch (type) {
        case WStype_CONNECTED:
            st = St::Connecting;
            Serial.println("[ha] connected");
            break;
        case WStype_DISCONNECTED:
            if (st != St::Refused) st = St::Connecting;
            break;
        case WStype_TEXT:
            on_text(payload, length);
            break;
        default:
            break;
    }
}

// A TLS certificate names the host, so only a plain http:// address is swapped for its mDNS lookup.
static String address() { return tls ? host : resolve(host); }

static void start() {
    String addr = address();
    if (addr.isEmpty()) {
        last_error = "Can't find " + host;
        resolve_at = millis() + 30000;
        st = St::Waiting;
        return;
    }
    if (tls) ws.beginSslWithBundle(addr.c_str(), port, "/api/websocket", ca_bundle_start, ca_bundle_end - ca_bundle_start, "");
    else ws.begin(addr.c_str(), port, "/api/websocket", "");
    ws.onEvent(on_event);
    ws.setReconnectInterval(15000);
    ws.enableHeartbeat(30000, 10000, 2);
    started = true;
    st = St::Connecting;
}

bool configure(const String& url, const String& tok, const std::vector<std::string>& entities,
               const std::string& weather_entity) {
    // A refused token isn't tried again until a different address or token is saved.
    if (st == St::Refused && url == base_url && tok == token) {
        ids = entities;
        weather = weather_entity;
        return false;
    }
    // Same address and token as the running connection: keep the connection and the state it holds, so saving
    // settings or the dashboard file does not blank the screen. A new entity list only subscribes again.
    if (url == base_url && tok == token && !url.isEmpty() && !tok.isEmpty() && st != St::Off && st != St::BadUrl) {
        const bool changed = ids != entities || weather != weather_entity;
        ids = entities;
        weather = weather_entity;
        if (entities.empty()) return false;  // no dashboard yet; the setup screen shows instead
        if (st == St::NoEntities) {
            st = St::Waiting;  // the first valid dashboard file: connect now
            resolve_at = 0;
            return false;
        }
        if (changed && (st == St::Ready || st == St::Auth)) {
            st = St::Auth;  // the first event after this subscribe is a snapshot
            subscribe();
            return false;
        }
        return st == St::Ready && !changed;
    }
    if (started) ws.disconnect();
    started = false;
    states.clear();
    ids = entities;
    weather = weather_entity;
    token = tok;
    base_url = url;
    last_error = "";
    if (url.isEmpty() || tok.isEmpty()) {
        st = St::Off;
        return false;
    }
    if (!parse_url(url, tls, host, port)) {
        st = St::BadUrl;
        return false;
    }
    // An empty entity_ids list would ask Home Assistant for every entity in the home.
    if (entities.empty()) {
        st = St::NoEntities;
        return false;
    }
    st = St::Waiting;
    resolve_at = 0;
    return false;
}

void loop() {
    if (st == St::Off || st == St::NoEntities || st == St::BadUrl || st == St::Refused) return;
    if (!WiFi.isConnected()) return;
    if (st == St::Waiting && !started) {
        if (millis() >= resolve_at) start();
        return;
    }
    ws.loop();
    if (st == St::Ready && millis() - last_forecast > 30UL * 60 * 1000) request_forecast();
}

bool connected() { return st == St::Ready; }

String status() {
    switch (st) {
        case St::Off: return "Not set up";
        case St::NoEntities: return "Waiting for a dashboard file that names entities";
        case St::BadUrl: return "Address should start with http:// or https://";
        case St::Refused: return "Token refused: save a new one in settings";
        case St::Waiting: return last_error.isEmpty() ? "Waiting for Wi-Fi" : last_error;
        case St::Connecting: return "Connecting to " + host;
        case St::Auth: return last_error.isEmpty() ? String("Signing in") : last_error;
        case St::Ready: return "Connected, " + String(states.size()) + " of " + String(ids.size()) + " entities";
    }
    return "";
}

const dash::StateStore& store() { return states; }
uint32_t generation() { return states.generation(); }

static void post_state(const String& entity, const String& value, const char* unit, const char* device_class,
                       const String& friendly) {
    String addr = address();
    if (addr.isEmpty()) return;
    String url = String(tls ? "https://" : "http://") + addr + ":" + port + "/api/states/" + entity;
    JsonDocument d;
    d["state"] = value;
    d["attributes"]["unit_of_measurement"] = unit;
    d["attributes"]["device_class"] = device_class;
    d["attributes"]["state_class"] = "measurement";
    d["attributes"]["friendly_name"] = friendly;
    String body;
    serializeJson(d, body);
    HTTPClient http;
    NetworkClientSecure sec;
    WiFiClient plain;
    if (tls) {
        sec.useBuiltinCACertBundle();
        http.begin(sec, url);
    } else {
        http.begin(plain, url);
    }
    http.setTimeout(5000);
    http.addHeader("Authorization", "Bearer " + token);
    http.addHeader("Content-Type", "application/json");
    const int code = http.POST(body);
    if (code != 200 && code != 201) Serial.printf("[ha] publishing %s: HTTP %d\n", entity.c_str(), code);
    http.end();
}

void publish_board(const String& prefix, const String& name, bool has_aht, float temp_c, float rh, int battery_pct) {
    if (st != St::Ready) return;
    if (has_aht) {
        post_state("sensor." + prefix + "_temperature", String(temp_c, 1), "\xC2\xB0" "C", "temperature",
                   name + " temperature");
        post_state("sensor." + prefix + "_humidity", String(rh, 0), "%", "humidity", name + " humidity");
    }
    if (battery_pct >= 0)
        post_state("sensor." + prefix + "_battery", String(battery_pct), "%", "battery", name + " battery");
}

}  // namespace ha
