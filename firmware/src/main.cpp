// E-Paper Dashboard: a Home Assistant dashboard on the RockBase NM-EPD-420.
//
//   USER        next page (Home, Energy, Smoker - whichever the dashboard file has); with one page, refresh now
//   hold USER   the setup screen: Wi-Fi, the settings page's address and its PIN
//   BOOT        refresh now
#include <Arduino.h>
#include <WiFi.h>
#include <esp_sntp.h>

#include "board.h"
#include "dashcore.h"
#include "dashfile.h"
#include "display.h"
#include "ha.h"
#include "improv.h"
#include "net.h"
#include "portal.h"
#include "sensors.h"
#include "settings.h"
#include "updater.h"

static dash::Config cfg;
static bool cfg_ok = false;
static String cfg_error;
static std::vector<dash::Page> page_list{dash::Page::Home};
static size_t page_index = 0;

static dash::RedrawState last;
static bool force = false;
static uint32_t setup_until = 0;      // showing the setup screen until then (0 = only while setup is needed)
static String setup_shown;            // what the setup screen showed, to redraw it when it changes
static uint32_t setup_drawn_at = 0;
static uint32_t boot_ms = 0, last_publish = 0, last_eval = 0;
static uint32_t wait_since = 0;       // since when the first picture has waited for Home Assistant

static uint32_t now_s() { return millis() / 1000; }

static void load_dashboard() {
    String err;
    dash::Config c;
    cfg_ok = dashfile::load(c, err);
    cfg_error = cfg_ok ? "" : err;
    if (cfg_ok) cfg = std::move(c);
    page_list = dash::pages(cfg);
    if (page_index >= page_list.size()) page_index = 0;
}

// The settings page's "Refresh every" value; until it is saved, the dashboard file's refresh_minutes (or 30).
static uint32_t effective_refresh_minutes() {
    const Settings s = settings::get();
    return s.refresh_minutes ? s.refresh_minutes : cfg.refresh_minutes;
}

static void apply_settings() {
    const Settings s = settings::get();
    configTzTime(s.tz.c_str(), "pool.ntp.org", "time.google.com");
    const bool kept = ha::configure(s.ha_url, s.ha_token, cfg_ok ? cfg.entity_ids() : std::vector<std::string>{},
                                    cfg.weather);
    if (kept) {
        force = true;  // same connection: redraw with the state already there
    } else {
        // A new login or entity list starts with fresh state: wait for Home Assistant before the next picture,
        // so it is not drawn empty.
        last = dash::RedrawState();
        force = false;
        wait_since = millis();
    }
}

static void on_dashboard_changed() {
    load_dashboard();
    apply_settings();
}

static void on_refresh() { force = true; }

static String status_rows() {
    String r;
    auto row = [&](const char* k, const String& v) {
        r += "<tr><td>" + String(k) + "</td><td>" + portal::escape(v) + "</td></tr>";
    };
    if (!cfg_ok) row("Dashboard file", cfg_error);
    if (sensors::has_aht())
        row("This board", String(sensors::temperature_c(), 1) + " \xC2\xB0" "C, " + String(sensors::humidity(), 0) + "%");
    const int pct = sensors::battery_pct();
    row("Battery", pct < 0 ? String("none (USB power)") : String(pct) + "% (" + String(sensors::battery_mv()) + " mV)");
    if (display::last_refresh_ms())
        row("Last refresh", String((millis() - display::last_refresh_ms()) / 60000) + " minutes ago");
    return r;
}

static bool needs_setup() {
    const Settings s = settings::get();
    return !net::has_saved_network() || s.ha_url.isEmpty() || s.ha_token.isEmpty() || !cfg_ok;
}

static display::SetupInfo setup_info() {
    const Settings s = settings::get();
    display::SetupInfo i;
    i.name = s.name;
    i.version = "v" FW_VERSION;
    i.panel = EPD_PANEL_NAME;
    i.wifi = net::connected() ? net::ssid() : String(net::has_saved_network() ? "Not connected" : "Not set up");
    if (net::ap_on()) i.hotspot = net::ap_ssid(), i.hotspot_pass = s.ap_pass;
    if (net::connected()) i.address = "http://" + net::ip() + "/";
    else if (net::ap_on()) i.address = "http://" + net::ap_ip() + "/ (on the hotspot)";
    const String code = portal::door_code();
    const String ip = net::connected() ? net::ip() : net::ap_on() ? net::ap_ip() : String();
    if (!code.isEmpty() && !ip.isEmpty()) i.door = "http://" + ip + "/?door=" + code;
    i.pin = s.pin;
    i.ha = !cfg_ok ? "Dashboard file: " + cfg_error : ha::status();
    return i;
}

static void show_setup_if_changed() {
    display::SetupInfo i = setup_info();
    // The Home Assistant line changes often while connecting; redraw for it at most every 5 minutes.
    const String key = i.wifi + i.hotspot + i.hotspot_pass + i.address + i.door + i.pin + i.name + (cfg_ok ? "" : cfg_error);
    const bool changed = key != setup_shown;
    const bool stale_ha = now_s() - setup_drawn_at > 300;
    if ((changed || stale_ha || force) && !display::busy()) {
        setup_shown = key;
        setup_drawn_at = now_s();
        force = false;
        display::show_setup(i);
        last = dash::RedrawState();  // the dashboard is drawn fresh after setup
    }
}

static dash::Local local_info() {
    dash::Local l;
    l.now = time(nullptr);
    if (l.now < 1600000000) l.now = 0;  // no clock yet
    l.has_board = sensors::has_aht();
    l.board_c = sensors::temperature_c();
    l.board_rh = sensors::humidity();
    l.battery_pct = sensors::battery_pct();
    l.online = ha::connected();
    l.update_available = updater::available();
    return l;
}

static void dashboard_tick() {
    // Before the first picture (after start-up, a new login or a new dashboard file), wait for Home Assistant so
    // it is not drawn empty. After 90 s without it, draw anyway and show "offline".
    if (!last.drawn && !ha::connected() && millis() - wait_since < 90000) return;
    if (display::busy()) return;
    const dash::View v = dash::build_view(cfg, ha::store(), local_info());
    const dash::Page page = page_list[page_index];
    const std::string fp = dash::fingerprint(v, page), urgent = dash::urgent_fingerprint(v);
    dash::Reason r = dash::decide_redraw(last, now_s(), fp, urgent, effective_refresh_minutes() * 60, cfg.min_gap_seconds);
    // The clock in the fingerprint already redraws at refresh_minutes; this also covers a high refresh_minutes.
    if (r == dash::Reason::None && last.drawn && now_s() - last.at >= 3600) r = dash::Reason::Periodic;
    if (force) r = dash::Reason::Periodic;
    if (r == dash::Reason::None) return;
    force = false;
    display::show_dashboard(v, page, static_cast<int>(page_index), static_cast<int>(page_list.size()));
    last.drawn = true;
    last.at = now_s();
    last.fp = fp;
    last.urgent = urgent;
}

// ---- buttons ----------------------------------------------------------------------------------------------------

struct Button {
    int pin;
    bool down = false, long_fired = false;
    uint32_t since = 0;
};
static Button user_btn{PIN_USER_BTN}, boot_btn{PIN_BOOT_BTN};

// Returns 1 for a short press (on release), 2 for a long press (after 2 s), 0 otherwise.
static int poll(Button& b) {
    const bool pressed = digitalRead(b.pin) == LOW;
    const uint32_t now = millis();
    if (pressed && !b.down) {
        b.down = true;
        b.long_fired = false;
        b.since = now;
    } else if (pressed && b.down && !b.long_fired && now - b.since > 2000) {
        b.long_fired = true;
        return 2;
    } else if (!pressed && b.down) {
        b.down = false;
        if (!b.long_fired && now - b.since > 40) return 1;
    }
    return 0;
}

static void buttons() {
    const int u = poll(user_btn), k = poll(boot_btn);
    if (u == 2) {
        setup_until = millis() + 180000;
        portal::open_door();
        setup_shown = "";
        force = true;
        Serial.println("[btn] USER long: setup screen");
    } else if (u == 1) {
        if (setup_until) {
            setup_until = 0;  // back to the dashboard
            force = true;
            Serial.println("[btn] USER short: back to the dashboard");
        } else if (page_list.size() > 1) {
            page_index = (page_index + 1) % page_list.size();
            force = true;
            Serial.printf("[btn] USER short: page %u of %u\n", static_cast<unsigned>(page_index + 1),
                          static_cast<unsigned>(page_list.size()));
        } else {
            force = true;  // one page only: refresh now, so a short press still does something
            Serial.println("[btn] USER short: refresh now (the dashboard has one page)");
        }
    }
    if (k == 1) {
        force = true;
        Serial.println("[btn] BOOT: refresh now");
    }
}

// ---- start and loop ---------------------------------------------------------------------------------------------

void setup() {
    Serial.begin(115200);
    boot_ms = millis();
    wait_since = boot_ms;
    // Audio and LoRa off: the dashboard doesn't use them.
    for (int p : {PIN_CODEC_EN, PIN_PA_CTRL, PIN_LORA_EN}) {
        pinMode(p, OUTPUT);
        digitalWrite(p, LOW);
    }
    pinMode(PIN_USER_BTN, INPUT_PULLUP);
    pinMode(PIN_BOOT_BTN, INPUT_PULLUP);
    Serial.printf("\n[main] E-Paper Dashboard %s, %s screen\n", FW_VERSION, EPD_PANEL_NAME);

    settings::begin();
    if (!dashfile::begin()) Serial.println("[main] file system unavailable");
    load_dashboard();
    sensors::begin();
    display::begin();
    net::begin(settings::hostname(), settings::get().ap_pass);
    improv::begin();
    portal::begin({apply_settings, on_dashboard_changed, on_refresh, status_rows, effective_refresh_minutes});
    apply_settings();
    force = false;
}

void loop() {
    net::loop();
    ha::loop();
    portal::loop();
    sensors::loop();
    buttons();

    const Settings s = settings::get();
    updater::loop(s.auto_update, s.update_hour);

    if (s.push_sensors && ha::connected() && millis() - last_publish > 300000) {
        last_publish = millis();
        ha::publish_board(dash::slugify(s.name.c_str()).c_str(), s.name, sensors::has_aht(), sensors::temperature_c(),
                          sensors::humidity(), sensors::battery_pct());
    }

    if (setup_until && static_cast<int32_t>(setup_until - millis()) <= 0) {
        setup_until = 0;
        force = true;
    }
    if (millis() - last_eval >= 1000) {
        last_eval = millis();
        if (setup_until || needs_setup()) show_setup_if_changed();
        else dashboard_tick();
    }
    delay(5);
}
