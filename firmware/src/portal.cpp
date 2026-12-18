#include "portal.h"

#include <WebServer.h>
#include <esp_random.h>

#include "board.h"
#include "dashfile.h"
#include "ha.h"
#include "net.h"
#include "settings.h"
#include "updater.h"

namespace portal {

static WebServer server(80);
static Hooks hooks;
static String form_key;
// Wrong PINs are counted per device on the network, so one device guessing can't lock the owner out.
struct Client {
    uint32_t ip = 0, window = 0, locked_until = 0, seen = 0;
    int fails = 0;
};
static Client clients[8];
static constexpr uint32_t kLockMs = 300000;

struct Zone {
    const char* name;
    const char* posix;
};
static const Zone kZones[] = {
    {"UK (London)", "GMT0BST,M3.5.0/1,M10.5.0"},
    {"Central Europe", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"US Eastern", "EST5EDT,M3.2.0,M11.1.0"},
    {"US Central", "CST6CDT,M3.2.0,M11.1.0"},
    {"US Mountain", "MST7MDT,M3.2.0,M11.1.0"},
    {"US Arizona", "MST7"},
    {"US Pacific", "PST8PDT,M3.2.0,M11.1.0"},
    {"UTC", "UTC0"},
};

String escape(const String& s) {
    String o;
    o.reserve(s.length() + 16);
    for (char c : s) {
        switch (c) {
            case '&': o += "&amp;"; break;
            case '<': o += "&lt;"; break;
            case '>': o += "&gt;"; break;
            case '"': o += "&quot;"; break;
            case '\'': o += "&#39;"; break;
            default: o += c;
        }
    }
    return o;
}

static void headers() {
    server.sendHeader("Cache-Control", "no-store");
    server.sendHeader("X-Frame-Options", "DENY");
    server.sendHeader("X-Content-Type-Options", "nosniff");
    server.sendHeader("Referrer-Policy", "no-referrer");
    server.sendHeader("Content-Security-Policy",
                      "default-src 'none'; style-src 'unsafe-inline'; form-action 'self'; frame-ancestors 'none'");
}

// The PIN on every request, with a lockout after repeated wrong ones.
// The slot for this request's address: its own, else a free or idle one. nullptr when every slot is locked, so
// a device with many addresses gets no more guesses than eight devices would.
static Client* client_slot(uint32_t ip, uint32_t now) {
    Client* spare = nullptr;
    for (Client& c : clients) {
        // Cleared once over, so the signed difference can't turn positive again when millis() has moved 2^31 on.
        if (c.locked_until && static_cast<int32_t>(c.locked_until - now) <= 0) c.locked_until = 0;
        if (c.ip == ip && c.ip) return &c;
        if (!c.locked_until && (!spare || c.ip == 0 || now - c.seen > now - spare->seen)) spare = &c;
    }
    if (spare) *spare = Client{}, spare->ip = ip;
    return spare;
}

static bool allowed() {
    const uint32_t now = millis();
    Client* c = client_slot(static_cast<uint32_t>(server.client().remoteIP()), now);
    if (!c || c->locked_until) {
        headers();
        server.send(429, "text/plain", "Too many wrong PINs. Try again in a few minutes.");
        return false;
    }
    c->seen = now;
    const Settings s = settings::get();
    if (server.authenticate("admin", s.pin.c_str())) return true;
    if (server.hasHeader("Authorization")) {
        if (now - c->window > kLockMs) c->window = now, c->fails = 0;
        if (++c->fails >= 10) c->locked_until = (now + kLockMs) | 1, c->fails = 0;  // | 1: never 0 while locked
    }
    server.requestAuthentication(BASIC_AUTH, "E-Paper Dashboard (PIN on the device's setup screen)");
    return false;
}

static bool form_ok() {
    if (server.method() != HTTP_POST || server.arg("key") != form_key) {
        headers();
        server.send(403, "text/plain", "This form has expired. Reload the settings page and try again.");
        return false;
    }
    return true;
}

static const char kStyle[] =
    "<style>body{font:15px system-ui,sans-serif;max-width:46rem;margin:1rem auto;padding:0 1rem;color:#222}"
    "h1{font-size:1.4rem}h2{font-size:1.1rem;margin-top:1.6rem;border-bottom:1px solid #ccc}"
    "label{display:block;margin:.6rem 0 .2rem}input[type=text],input[type=password],input[type=url],select,textarea"
    "{width:100%;box-sizing:border-box;padding:.5rem;font:inherit}textarea{height:22rem;font:13px monospace}"
    "button{margin-top:.8rem;padding:.6rem 1rem;font:inherit;min-height:44px}table{border-collapse:collapse}"
    "td{padding:.2rem .8rem .2rem 0;vertical-align:top}.note{color:#555;font-size:.9rem}.err{color:#b00}"
    ".row{display:flex;gap:.5rem;flex-wrap:wrap}</style>";

static String form_start(const char* action) {
    return String("<form method=post action=") + action + "><input type=hidden name=key value=" + form_key + ">";
}

static void page(const String& body, int code = 200) {
    headers();
    String html = "<!doctype html><html lang=en><meta charset=utf-8>"
                  "<meta name=viewport content='width=device-width,initial-scale=1'>"
                  "<title>E-Paper Dashboard</title>";
    html += kStyle;
    html += body;
    html += "</html>";
    server.send(code, "text/html; charset=utf-8", html);
}

static void message(const String& title, const String& text, bool error = false) {
    page("<h1>" + escape(title) + "</h1><p" + String(error ? " class=err" : "") + ">" + escape(text) +
         "</p><p><a href=/>Back to settings</a></p>", error ? 400 : 200);
}

static void h_root() {
    if (!allowed()) return;
    const Settings s = settings::get();
    String b = "<h1>" + escape(s.name) + "</h1><table>";
    auto row = [&](const char* k, const String& v) { b += "<tr><td>" + String(k) + "</td><td>" + v + "</td></tr>"; };
    row("Version", escape(FW_VERSION));
    row("Screen", escape(EPD_PANEL_NAME));
    row("Wi-Fi", net::connected() ? escape(net::ssid() + " (" + net::ip() + ")") : "not connected");
    row("Home Assistant", escape(ha::status()));
    row("Updates", escape(updater::status()));
    if (hooks.status_html) b += hooks.status_html();
    b += "</table>";

    b += form_start("/action") + "<div class=row>"
         "<button name=do value=refresh>Refresh the screen</button>"
         "<button name=do value=check>Check for updates</button>";
    if (updater::available()) b += "<button name=do value=install>Install " + escape(updater::latest()) + "</button>";
    b += "<button name=do value=restart>Restart</button></div></form>";

    b += "<h2>Home Assistant</h2>" + form_start("/ha");
    b += "<label for=url>Address</label><input id=url type=url name=url placeholder='http://homeassistant.local:8123' "
         "value='" + escape(s.ha_url) + "'>";
    b += "<label for=token>Long-lived access token</label><input id=token type=password name=token "
         "autocomplete=off placeholder='" + String(s.ha_token.isEmpty() ? "not set" : "saved; leave empty to keep (a new address needs it again)") +
         "'>";
    b += "<p class=note>Create one in Home Assistant under your profile, Security, Long-lived access tokens. "
         "It is stored on this device only and is never shown again. Use an https:// address where you can: "
         "over http:// the token crosses your network unencrypted.</p>";
    b += "<label><input type=checkbox name=push value=1" + String(s.push_sensors ? " checked" : "") +
         "> Publish this board's temperature, humidity and battery to Home Assistant</label>";
    b += "<button>Save</button></form>";

    b += "<h2>Dashboard</h2>" + form_start("/dashboard");
    b += "<p class=note>Which entities each part of the screen shows. Start from <code>examples/dashboard.example.json"
         "</code> in the project, or keep editing this one. It is checked before it is saved.</p>";
    b += "<textarea name=json spellcheck=false>" + escape(dashfile::read()) + "</textarea><button>Save</button></form>";

    b += "<h2>Device</h2>" + form_start("/device");
    b += "<label for=name>Name</label><input id=name type=text name=name maxlength=32 value='" + escape(s.name) + "'>";
    b += "<label for=tz>Time zone</label><select id=tz name=tz>";
    bool known = false;
    for (const Zone& z : kZones) {
        const bool sel = s.tz == z.posix;
        known |= sel;
        b += "<option value='" + escape(z.posix) + "'" + (sel ? " selected" : "") + ">" + z.name + "</option>";
    }
    if (!known) b += "<option value='" + escape(s.tz) + "' selected>" + escape(s.tz) + "</option>";
    b += "</select>";
    b += "<label><input type=checkbox name=auto value=1" + String(s.auto_update ? " checked" : "") +
         "> Install released updates automatically</label>";
    b += "<label for=hour>at this hour</label><select id=hour name=hour>";
    for (int h = 0; h < 24; ++h)
        b += "<option" + String(h == s.update_hour ? " selected" : "") + ">" + String(h) + "</option>";
    b += "</select><button>Save</button></form>";

    b += "<h2>Wi-Fi</h2>" + form_start("/wifi");
    b += "<label for=ssid>Network</label><input id=ssid type=text name=ssid maxlength=32 value='" +
         escape(net::ssid()) + "'>";
    b += "<label for=pass>Password</label><input id=pass type=password name=pass maxlength=64 autocomplete=off>";
    b += "<button>Join</button></form>";
    b += "<p class=note>Settings page password: the PIN on the device's setup screen (hold USER for two seconds).</p>";
    page(b);
}

// "https://host:port" of an address, lower-case; the path is ignored.
static String origin(const String& url) {
    const int start = url.indexOf("//");
    const int end = start < 0 ? -1 : url.indexOf('/', start + 2);
    String o = end < 0 ? url : url.substring(0, end);
    o.toLowerCase();
    return o;
}

static void h_ha() {
    if (!allowed() || !form_ok()) return;
    Settings s = settings::get();
    String url = server.arg("url");
    url.trim();
    while (url.endsWith("/")) url.remove(url.length() - 1);
    if (!url.isEmpty() && !url.startsWith("http://") && !url.startsWith("https://")) {
        message("Not saved", "The address must start with http:// or https://", true);
        return;
    }
    if (url.length() > 128) return message("Not saved", "The address is too long.", true);
    String token = server.arg("token");
    token.trim();
    if (token.length() > 512) return message("Not saved", "That token is too long.", true);
    // The saved token goes only to the server it was entered for: a different scheme, host or port needs it again.
    if (token.isEmpty() && !s.ha_token.isEmpty() && origin(url) != origin(s.ha_url))
        return message("Not saved", "A new address needs the token again, so it isn't sent to another server.", true);
    s.ha_url = url;
    if (!token.isEmpty()) s.ha_token = token;
    s.push_sensors = server.arg("push") == "1";
    settings::save(s);
    if (hooks.settings_changed) hooks.settings_changed();
    message("Saved", "Connecting to Home Assistant. The status line on the settings page shows how it went.");
}

static void h_dashboard() {
    if (!allowed() || !form_ok()) return;
    dash::Config c;
    String err;
    if (!dashfile::save(server.arg("json"), c, err)) {
        message("Not saved", "The dashboard file has a problem: " + err, true);
        return;
    }
    if (hooks.dashboard_changed) hooks.dashboard_changed();
    message("Saved", "The screen will show the new dashboard shortly.");
}

static void h_device() {
    if (!allowed() || !form_ok()) return;
    Settings s = settings::get();
    String name = server.arg("name");
    name.trim();
    if (name.isEmpty() || name.length() > 32) return message("Not saved", "Give the device a name (32 characters at most).", true);
    String tz = server.arg("tz");
    if (tz.isEmpty() || tz.length() > 64) return message("Not saved", "Pick a time zone.", true);
    for (char c : tz)
        if (c < 0x20 || c > 0x7e) return message("Not saved", "That time zone isn't valid.", true);
    const long hour = server.arg("hour").toInt();
    if (hour < 0 || hour > 23) return message("Not saved", "Pick an hour from 0 to 23.", true);
    s.name = name;
    s.tz = tz;
    s.auto_update = server.arg("auto") == "1";
    s.update_hour = static_cast<uint8_t>(hour);
    settings::save(s);
    if (hooks.settings_changed) hooks.settings_changed();
    message("Saved", "Device settings saved.");
}

static void h_wifi() {
    if (!allowed() || !form_ok()) return;
    const String ssid = server.arg("ssid"), pass = server.arg("pass");
    if (ssid.isEmpty() || ssid.length() > 32 || pass.length() > 64)
        return message("Not saved", "Enter the network name (and its password).", true);
    message("Joining", "The device is joining " + ssid + ". If it can't, the setup hotspot comes back within a minute.");
    delay(300);
    net::join(ssid, pass, 20000);
}

static void h_action() {
    if (!allowed() || !form_ok()) return;
    const String what = server.arg("do");
    if (what == "refresh") {
        if (hooks.refresh) hooks.refresh();
        message("Refreshing", "The screen is refreshing (a colour screen takes about half a minute).");
    } else if (what == "check") {
        updater::check_now();
        message("Checking", "Checking for updates. Reload the settings page in a few seconds.");
    } else if (what == "install") {
        updater::install_now();
        message("Updating", "The device is downloading the update and will restart.");
    } else if (what == "restart") {
        message("Restarting", "The device is restarting.");
        delay(500);
        ESP.restart();
    } else {
        message("Unknown action", "Nothing was done.", true);
    }
}

void begin(const Hooks& h) {
    hooks = h;
    char key[33];
    for (int i = 0; i < 16; ++i) snprintf(key + i * 2, 3, "%02x", static_cast<unsigned>(esp_random() & 0xff));
    form_key = key;
    const char* keep[] = {"Authorization"};
    server.collectHeaders(keep, 1);
    server.on("/", HTTP_GET, h_root);
    server.on("/ha", HTTP_POST, h_ha);
    server.on("/dashboard", HTTP_POST, h_dashboard);
    server.on("/device", HTTP_POST, h_device);
    server.on("/wifi", HTTP_POST, h_wifi);
    server.on("/action", HTTP_POST, h_action);
    server.onNotFound([] {
        headers();
        server.send(404, "text/plain", "Not found");
    });
    server.begin();
}

void loop() { server.handleClient(); }

}  // namespace portal
