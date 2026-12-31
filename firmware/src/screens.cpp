#include "screens.h"

#include <algorithm>
#include <cmath>

namespace screens {

using dash::Level;

static constexpr int W = 400, H = 300, HEADER = 26, FOOTER = 28, MID = 200;
static constexpr float kPi = 3.14159265f;

static Adafruit_GFX* g = nullptr;
static U8G2_FOR_ADAFRUIT_GFX* u8p = nullptr;
static Palette pal;
#define u8 (*u8p)

// ---- drawing helpers --------------------------------------------------------------------------------------------

static int text_w(const std::string& s, const uint8_t* font) {
    u8.setFont(font);
    return u8.getUTF8Width(s.c_str());
}

static void text(int x, int y, const std::string& s, const uint8_t* font, uint16_t fg = BLACK, uint16_t bg = WHITE) {
    u8.setFont(font);
    u8.setForegroundColor(fg);
    u8.setBackgroundColor(bg);
    u8.drawUTF8(x, y, s.c_str());
}

static void text_right(int right, int y, const std::string& s, const uint8_t* font, uint16_t fg = BLACK,
                       uint16_t bg = WHITE) {
    text(right - text_w(s, font), y, s, font, fg, bg);
}

static void text_center(int cx, int y, const std::string& s, const uint8_t* font, uint16_t fg = BLACK) {
    text(cx - text_w(s, font) / 2, y, s, font, fg);
}

// Text cut to fit `max_w`, ending in "..." when it doesn't.
static std::string fit(std::string s, const uint8_t* font, int max_w) {
    if (text_w(s, font) <= max_w) return s;
    while (s.size() > 1 && text_w(s + "...", font) > max_w) {
        s.pop_back();
        while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xC0) == 0x80) s.pop_back();  // whole UTF-8 characters
        if (!s.empty() && static_cast<unsigned char>(s.back()) >= 0xC0) s.pop_back();
    }
    return s + "...";
}

// A label on a coloured patch for a warning or alert; plain text otherwise.
static void badge(int x, int y, const std::string& s, const uint8_t* font, Level lv) {
    const int w = text_w(s, font) + 6;
    if (lv == Level::Alert) {
        g->fillRect(x - 3, y - 11, w, 15, pal.alert);
        text(x, y, s, font, pal.alert_text, pal.alert);
    } else if (lv == Level::Warning) {
        if (pal.warn_outline) g->drawRect(x - 3, y - 11, w, 15, pal.warn_text);
        else g->fillRect(x - 3, y - 11, w, 15, pal.warn);
        text(x, y, s, font, pal.warn_text, pal.warn_outline ? WHITE : pal.warn);
    } else {
        text(x, y, s, font);
    }
}

static void bar(int x, int y, int w, int h, int pct, uint16_t fill) {
    g->drawRect(x, y, w, h, BLACK);
    const int fw = (w - 4) * std::max(0, std::min(100, pct)) / 100;
    if (fw > 0) g->fillRect(x + 2, y + 2, fw, h - 4, fill);
}

// ---- weather icons (drawn, so they work on every panel) ---------------------------------------------------------

static void sun(int cx, int cy, int r) {
    for (int i = 0; i < 8; ++i) {
        const float a = i * kPi / 4;
        g->drawLine(cx + cos(a) * (r + 3), cy + sin(a) * (r + 3), cx + cos(a) * (r + 8), cy + sin(a) * (r + 8), BLACK);
    }
    if (pal.yellow_sun) g->fillCircle(cx, cy, r, pal.warn);
    g->drawCircle(cx, cy, r, BLACK);
}

static void cloud(int x, int y, int w) {  // x,y = bottom-left
    const int r1 = w / 5, r2 = w / 4, r3 = w / 6;
    const int c1x = x + r1 + 1, c2x = x + w / 2, c3x = x + w - r3 - 1;
    const int c1y = y - r1, c2y = y - r2 - r1 / 2, c3y = y - r3;
    g->fillCircle(c1x, c1y, r1 + 1, BLACK);
    g->fillCircle(c2x, c2y, r2 + 1, BLACK);
    g->fillCircle(c3x, c3y, r3 + 1, BLACK);
    g->fillRect(c1x, y - r1, c3x - c1x, r1 + 1, BLACK);
    g->fillCircle(c1x, c1y, r1 - 1, WHITE);
    g->fillCircle(c2x, c2y, r2 - 1, WHITE);
    g->fillCircle(c3x, c3y, r3 - 1, WHITE);
    g->fillRect(c1x, y - r1 + 1, c3x - c1x, r1 - 2, WHITE);
}

static void weather_icon(int x, int y, const std::string& key) {  // a 48x48 box at x,y
    const int cx = x + 24, cy = y + 24;
    if (key == "sunny") {
        sun(cx, cy, 11);
    } else if (key == "clear-night") {
        g->fillCircle(cx, cy, 14, BLACK);
        g->fillCircle(cx + 8, cy - 5, 13, WHITE);
    } else if (key == "partlycloudy") {
        sun(x + 31, y + 16, 8);
        cloud(x + 2, y + 42, 36);
    } else if (key == "fog") {
        for (int i = 0; i < 4; ++i) g->fillRect(x + 6 + (i % 2) * 4, y + 14 + i * 7, 34, 3, BLACK);
    } else if (key == "windy" || key == "windy-variant") {
        for (int i = 0; i < 3; ++i) {
            g->fillRect(x + 4, y + 14 + i * 9, 30 - i * 6, 3, BLACK);
            g->drawCircle(x + 34 - i * 6, y + 12 + i * 9, 3, BLACK);
        }
    } else {
        cloud(x + 4, y + 32, 40);
        if (key == "rainy" || key == "pouring" || key == "lightning-rainy") {
            const int n = key == "pouring" ? 5 : 3;
            for (int i = 0; i < n; ++i) g->drawLine(x + 12 + i * 7, y + 36, x + 8 + i * 7, y + 45, BLACK);
        }
        if (key == "snowy" || key == "snowy-rainy" || key == "hail") {
            for (int i = 0; i < 3; ++i) g->fillCircle(x + 13 + i * 10, y + 40, 2, BLACK);
        }
        if (key == "lightning" || key == "lightning-rainy") {
            g->fillTriangle(x + 26, y + 30, x + 18, y + 42, x + 25, y + 41, pal.accent);
            g->fillTriangle(x + 25, y + 39, x + 30, y + 39, x + 21, y + 48, pal.accent);
        }
    }
}

// ---- frame: header and alert bar --------------------------------------------------------------------------------

static void battery_icon(int x, int y, int pct) {  // 22x10 at x,y
    g->drawRect(x, y, 20, 10, BLACK);
    g->fillRect(x + 20, y + 3, 2, 4, BLACK);
    const int w = 16 * pct / 100;
    if (w > 0) g->fillRect(x + 2, y + 2, w, 6, pct < 15 ? pal.accent : BLACK);
}

static void header(const dash::View& v, const std::string& title) {
    text(6, 19, fit(title, u8g2_font_helvB14_tf, 150), u8g2_font_helvB14_tf);
    int right = W - 6;
    if (v.battery_pct >= 0) {
        battery_icon(right - 22, 8, v.battery_pct);
        right -= 28;
    }
    if (!v.online) {
        badge(right - text_w("offline", u8g2_font_helvB08_tf) - 2, 18, "offline", u8g2_font_helvB08_tf, Level::Alert);
        right -= text_w("offline", u8g2_font_helvB08_tf) + 10;
    }
    if (v.update_available) {
        text_right(right, 18, "update", u8g2_font_helvR08_tf);
        right -= text_w("update", u8g2_font_helvR08_tf) + 8;
    }
    if (!v.date.empty()) {
        std::string when = "Last refreshed: " + v.date;
        if (!v.time.empty()) when += "  " + v.time;
        text_right(right, 18, fit(when, u8g2_font_helvR10_tf, right - 160), u8g2_font_helvR10_tf);
    }
    g->drawFastHLine(0, HEADER, W, BLACK);
}

static void alert_bar(const dash::View& v, int index, int count) {
    const int y = H - FOOTER;
    const std::string pages = count > 1 ? std::to_string(index + 1) + "/" + std::to_string(count) : std::string();
    if (v.alerts.empty()) {
        g->drawFastHLine(0, y, W, BLACK);
        text(6, H - 9, "All clear", u8g2_font_helvR10_tf);
    } else {
        const bool red = v.alerts.front().level == Level::Alert;
        const uint16_t bg = red ? pal.alert : (pal.warn_outline ? WHITE : pal.warn);
        const uint16_t fg = red ? pal.alert_text : pal.warn_text;
        g->fillRect(0, y, W, FOOTER, bg);
        if (!red && pal.warn_outline) g->drawRect(0, y, W, FOOTER, BLACK), g->drawRect(1, y + 1, W - 2, FOOTER - 2, BLACK);
        std::string s;
        for (const auto& a : v.alerts) {
            if (!s.empty()) s += "  \xC2\xB7  ";
            s += a.text;
        }
        const int room = W - 12 - (pages.empty() ? 0 : text_w(pages, u8g2_font_helvR08_tf) + 8);
        text(6, H - 9, fit(s, u8g2_font_helvB10_tf, room), u8g2_font_helvB10_tf, fg, bg);
        if (!pages.empty()) text_right(W - 6, H - 9, pages, u8g2_font_helvR08_tf, fg, bg);
        return;
    }
    if (!pages.empty()) text_right(W - 6, H - 9, pages, u8g2_font_helvR08_tf);
}

// ---- pages ------------------------------------------------------------------------------------------------------

static void home_page(const dash::View& v) {
    // Left: weather, then rooms.
    int y = HEADER + 4;
    if (v.weather.present) {
        weather_icon(4, y, v.weather.condition_key);
        text(60, y + 30, v.weather.temp, u8g2_font_helvB24_tf);
        std::string sub = v.weather.condition;
        if (!v.weather.humidity.empty()) sub += "  " + v.weather.humidity;
        text(60, y + 46, fit(sub, u8g2_font_helvR10_tf, MID - 64), u8g2_font_helvR10_tf);
        y += 52;
        if (!v.weather.today.empty()) {
            text(6, y + 10, "Today", u8g2_font_helvB08_tf);
            text(62, y + 10, fit(v.weather.today, u8g2_font_helvR08_tf, MID - 66), u8g2_font_helvR08_tf);
            y += 13;
        }
        if (!v.weather.tomorrow.empty()) {
            text(6, y + 10, "Tomorrow", u8g2_font_helvB08_tf);
            text(62, y + 10, fit(v.weather.tomorrow, u8g2_font_helvR08_tf, MID - 66), u8g2_font_helvR08_tf);
            y += 13;
        }
        y += 6;
        g->drawFastHLine(6, y, MID - 12, BLACK);
        y += 2;
    }
    const int bottom = H - FOOTER - 2;
    for (const auto& r : v.rooms) {
        const bool two = !r.co2.empty();
        if (y + (two ? 30 : 18) > bottom) break;
        y += 15;
        text(6, y, fit(r.name, u8g2_font_helvB10_tf, 74), u8g2_font_helvB10_tf);
        text(84, y, r.temp, u8g2_font_helvR12_tf);
        text_right(MID - 6, y, r.humidity, u8g2_font_helvR10_tf);
        if (two) {
            y += 13;
            badge(84, y, r.co2, u8g2_font_helvR08_tf, r.co2_level);
        }
        y += 4;
    }
    g->drawFastVLine(MID, HEADER + 4, H - HEADER - FOOTER - 8, BLACK);

    // Right: appliances, then the car.
    const int x = MID + 8, rw = W - x - 6;
    y = HEADER + 4;
    for (const auto& a : v.appliances) {
        y += 15;
        const std::string st = fit(a.status, u8g2_font_helvR08_tf, rw - 70);
        text(x, y, fit(a.name, u8g2_font_helvB10_tf, rw - text_w(st, u8g2_font_helvR08_tf) - 12), u8g2_font_helvB10_tf);
        if (a.level == Level::Normal) text_right(W - 6, y, st, u8g2_font_helvR08_tf);
        else badge(W - 6 - text_w(st, u8g2_font_helvR08_tf) - 3, y, st, u8g2_font_helvR08_tf, a.level);
        if (a.progress >= 0) {
            bar(x, y + 4, rw, 7, a.progress, BLACK);
            y += 9;
        }
        y += 6;
    }
    if (v.car.present) {
        if (!v.appliances.empty()) {
            y += 4;
            g->drawFastHLine(x, y, rw, BLACK);
        }
        y += 18;
        text(x, y, fit(v.car.name, u8g2_font_helvB10_tf, 80), u8g2_font_helvB10_tf);
        text_right(W - 6, y, v.car.range, u8g2_font_helvR10_tf);
        y += 26;
        text(x, y, v.car.battery, u8g2_font_helvB18_tf);
        const int bx = x + 70;
        if (v.car.battery_pct >= 0) {
            bar(bx, y - 16, W - 6 - bx - 4, 16, v.car.battery_pct, v.car.level == Level::Warning ? pal.accent : BLACK);
            g->fillRect(W - 9, y - 11, 3, 6, BLACK);
        }
        if (v.car.charging) text(bx, y + 12, "Charging", u8g2_font_helvR08_tf);
        y += 8;
        for (const auto& n : v.car.notices) {
            if (y + 18 > H - FOOTER - 2) break;
            y += 16;
            badge(x + 3, y, fit(n.text, u8g2_font_helvB08_tf, rw - 6), u8g2_font_helvB08_tf, n.level);
        }
    }
}

static void list(int x, int y, int w, const std::string& heading, const std::vector<dash::Pair>& rows) {
    text(x, y, heading, u8g2_font_helvB12_tf);
    y += 6;
    for (const auto& r : rows) {
        y += 20;
        if (y > H - FOOTER - 4) break;
        text(x, y, fit(r.label, u8g2_font_helvR10_tf, w - 80), u8g2_font_helvR10_tf);
        text_right(x + w, y, r.value, u8g2_font_helvB10_tf);
        g->drawFastHLine(x, y + 5, w, BLACK);
    }
}

static void energy_page(const dash::View& v) {
    if (!v.energy.empty()) list(8, HEADER + 22, MID - 16, "Energy today", v.energy);
    if (v.car.present) {
        std::vector<dash::Pair> rows = v.car.details;
        rows.insert(rows.begin(), {"Battery", v.car.battery});
        if (!v.car.range.empty()) rows.insert(rows.begin() + 1, {"Range", v.car.range});
        list(MID + 8, HEADER + 22, W - MID - 14, v.car.name, rows);
    }
    g->drawFastVLine(MID, HEADER + 4, H - HEADER - FOOTER - 8, BLACK);
}

static void smoker_page(const dash::View& v) {
    const auto& s = v.smoker;
    if (!s.on) {
        text_center(W / 2, 140, s.name + " is off", u8g2_font_helvB18_tf);
        return;
    }
    text(8, HEADER + 24, "Pit", u8g2_font_helvB12_tf);
    text(8, HEADER + 66, s.pit, u8g2_font_helvB24_tf);
    if (!s.pit_target.empty()) text(8, HEADER + 86, "Target " + s.pit_target, u8g2_font_helvR10_tf);
    g->drawFastVLine(112, HEADER + 4, H - HEADER - FOOTER - 8, BLACK);
    const int x = 122, n = static_cast<int>(s.probes.size());
    const int step = n ? std::min(60, (H - HEADER - FOOTER - 8) / n) : 60;
    int y = HEADER + 22;
    for (const auto& p : s.probes) {
        text(x, y, fit(p.label, u8g2_font_helvB12_tf, 120), u8g2_font_helvB12_tf);
        std::string t = p.temp;
        if (!p.target.empty()) t += " / " + p.target;
        if (p.ready) badge(W - 6 - text_w(t, u8g2_font_helvB12_tf) - 3, y, t, u8g2_font_helvB12_tf, Level::Warning);
        else text_right(W - 6, y, t, u8g2_font_helvB12_tf);
        if (p.pct >= 0) bar(x, y + 6, W - x - 6, 12, p.pct, p.ready ? pal.accent : BLACK);
        y += step;
    }
}

// ---- whole screens ------------------------------------------------------------------------------------------------

static void begin_draw(Adafruit_GFX& gfx, U8G2_FOR_ADAFRUIT_GFX& u, const Palette& p) {
    g = &gfx;
    u8p = &u;
    pal = p;
    u8.setFontMode(1);
    g->fillScreen(WHITE);
}

void dashboard(Adafruit_GFX& gfx, U8G2_FOR_ADAFRUIT_GFX& u, const Palette& p, const dash::View& v, dash::Page page,
               int index, int count) {
    begin_draw(gfx, u, p);
    std::string title = v.title;
    if (page == dash::Page::Energy) title = "Energy";
    if (page == dash::Page::Smoker) title = v.smoker.name;
    header(v, title);
    if (page == dash::Page::Home) home_page(v);
    else if (page == dash::Page::Energy) energy_page(v);
    else smoker_page(v);
    alert_bar(v, index, count);
}

void setup(Adafruit_GFX& gfx, U8G2_FOR_ADAFRUIT_GFX& u, const Palette& p, const SetupText& s) {
    begin_draw(gfx, u, p);
    text(8, 24, "Setup", u8g2_font_helvB18_tf);
    text_right(W - 8, 24, s.version, u8g2_font_helvR10_tf);
    g->drawFastHLine(0, 32, W, BLACK);
    int y = 56;
    auto row = [&](const char* k, const std::string& v, bool strong = false) {
        if (v.empty()) return;
        const uint8_t* f = strong ? u8g2_font_helvB12_tf : u8g2_font_helvR10_tf;
        text(8, y, k, u8g2_font_helvB10_tf);
        text(110, y, fit(v, f, W - 118), f);
        y += 24;
    };
    row("Device", s.name);
    row("Screen", s.panel);
    row("Wi-Fi", s.wifi);
    row("Hotspot", s.hotspot);
    row("Hotspot key", s.hotspot_pass, true);
    row("Settings", s.address, true);
    row("New device", s.door);
    row("PIN", s.pin, true);
    row("Home Asst.", s.ha);
    text(8, H - 10, "USER: next page    hold USER: this screen    BOOT: refresh", u8g2_font_helvR08_tf);
}

void message(Adafruit_GFX& gfx, U8G2_FOR_ADAFRUIT_GFX& u, const Palette& p, const std::string& title,
             const std::string& line) {
    begin_draw(gfx, u, p);
    text_center(W / 2, 130, title, u8g2_font_helvB18_tf);
    text_center(W / 2, 160, line, u8g2_font_helvR12_tf);
}

}  // namespace screens
