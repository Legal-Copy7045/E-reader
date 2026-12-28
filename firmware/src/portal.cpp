#include "portal.h"

#include <Preferences.h>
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
static dash::PinGuard guard;  // the wrong-PIN limit (rules in dashcore.h)

// Devices that have entered the right PIN: random keys, sent back by their browsers as a cookie and kept in NVS so
// they survive restarts. Up to 8, newest first.
static String devices[8];

static String random_hex(int bytes) {
    String s;
    char b[3];
    for (int i = 0; i < bytes; ++i) snprintf(b, sizeof b, "%02x", static_cast<unsigned>(esp_random() & 0xff)), s += b;
    return s;
}

static void load_devices() {
    Preferences p;
    p.begin("epd", true);
    const String all = p.getString("devices", "");
    p.end();
    int from = 0;
    for (String& d : devices) {
        const int comma = all.indexOf(',', from);
        d = all.substring(from, comma < 0 ? all.length() : comma);
        if (d.length() != 32) d = "";
        if (comma < 0) break;
        from = comma + 1;
    }
}

static void save_devices() {
    String all;
    for (const String& d : devices)
        if (!d.isEmpty()) all += (all.isEmpty() ? "" : ",") + d;
    Preferences p;
    p.begin("epd", false);
    p.putString("devices", all);
    p.end();
}

// This request's device key from its cookie, if it is one the board gave out.
static bool remembered() {
    const String c = server.header("Cookie");
    const int at = c.indexOf("epd_dev=");
    if (at < 0) return false;
    const String key = c.substring(at + 8, at + 8 + 32);
    if (key.length() != 32) return false;
    for (const String& d : devices) {
        if (d.length() != 32) continue;
        uint8_t diff = 0;  // compare every character, so timing doesn't reveal a partial match
        for (int i = 0; i < 32; ++i) diff |= d[i] ^ key[i];
        if (diff == 0) return true;
    }
    return false;
}

// The one-time door code on the setup screen while USER's door is open (see dash::PinGuard); empty otherwise.
static String door;

static bool same(const String& a, const String& b) {
    if (a.length() != b.length() || a.isEmpty()) return false;
    uint8_t diff = 0;  // every character, so timing doesn't reveal a partial match
    for (size_t i = 0; i < a.length(); ++i) diff |= a[i] ^ b[i];
    return diff == 0;
}

static dash::PinGuard::Who who(uint32_t now) {
    using Who = dash::PinGuard::Who;
    if (remembered()) return Who::Remembered;
    if (guard.door_open(now) && same(server.arg("door"), door)) return Who::Door;
    return Who::Other;
}

static void remember_device() {
    const String key = random_hex(16);
    for (int i = 7; i > 0; --i) devices[i] = devices[i - 1];
    devices[0] = key;
    save_devices();
    server.sendHeader("Set-Cookie", "epd_dev=" + key + "; Max-Age=31536000; Path=/; HttpOnly; SameSite=Strict");
}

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
                      "default-src 'none'; style-src 'unsafe-inline'; img-src data:; form-action 'self'; frame-ancestors 'none'");
}

// The PIN on every request, with a lockout after repeated wrong ones.
static bool allowed() {
    const uint32_t now = millis();
    const dash::PinGuard::Who w = who(now);
    if (!guard.may_try(w, now)) {
        headers();
        server.send(429, "text/plain", "Too many wrong PINs. Try again in a few minutes.");
        return false;
    }
    const Settings s = settings::get();
    if (server.authenticate("admin", s.pin.c_str())) {
        if (w != dash::PinGuard::Who::Remembered) remember_device();
        return true;
    }
    if (server.hasHeader("Authorization")) guard.result(w, now, false);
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
    ".update{position:relative;border:1px solid #ccc;border-radius:12px;margin:1.2rem 0;padding:.2rem 7rem 1rem 1rem}"
    ".update h2{border:0;margin:.8rem 0 .2rem}.update p{margin:0}"
    ".goose{position:absolute;right:1rem;bottom:0;width:85px;height:80px}"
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

// The goose in the update box: a picture inside the page, because the page may load nothing from anywhere
// (Content-Security-Policy: pictures only from the page's own text).
static const char kGoose[] =
    "<img class=goose alt='' width=85 height=80 src='"
    "data:image/webp;base64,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"
    "AA="
    "'>";

static void h_root() {
    if (!allowed()) return;
    const Settings s = settings::get();
    String b = "<h1>" + escape(s.name) + "</h1><table>";
    auto row = [&](const char* k, const String& v) { b += "<tr><td>" + String(k) + "</td><td>" + v + "</td></tr>"; };
    row("Version", escape(FW_VERSION));
    row("Screen", escape(EPD_PANEL_NAME));
    row("Wi-Fi", net::connected() ? escape(net::ssid() + " (" + net::ip() + ")") : "not connected");
    row("Home Assistant", escape(ha::status()));
    if (hooks.status_html) b += hooks.status_html();
    b += "</table>";

    b += form_start("/action") + "<div class=row>"
         "<button name=do value=refresh>Refresh the screen</button>"
         "<button name=do value=restart>Restart</button></div></form>";

    // Updates, with the goose peeking over the box's edge unless the last check or install failed.
    const String update = updater::status();
    b += "<section class=update><h2>Updates</h2><p>" + escape(update) + "</p>" + form_start("/action") +
         "<div class=row><button name=do value=check>Check for updates</button>";
    if (updater::available()) b += "<button name=do value=install>Install " + escape(updater::latest()) + "</button>";
    b += "</div></form>";
    if (update.indexOf("failed") < 0) b += kGoose;
    b += "</section>";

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
    form_key = random_hex(16);
    load_devices();
    const char* keep[] = {"Authorization", "Cookie"};
    server.collectHeaders(keep, 2);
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

void loop() {
    if (!door.isEmpty() && !guard.door_open(millis())) door = "";
    server.handleClient();
}

void open_door() {
    static const char kChars[] = "23456789ABCDEFGHJKMNPQRSTUVWXYZ";  // no 0/O, 1/I/L
    door = "";
    for (int i = 0; i < 8; ++i) door += kChars[esp_random() % (sizeof kChars - 1)];  // about 40 bits, 3 minutes
    guard.open_door(millis());
}

String door_code() { return door; }

}  // namespace portal
