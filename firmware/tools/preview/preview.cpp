// Draws every screen into PPM images on a computer: preview <dashboard.json> <states.json> <out-dir>.
// states.json: {"now": <unix seconds>, "tz": "<POSIX TZ>", "entities": {<subscribe_entities "a" format, plus "was">},
//               "forecast": {<weather.get_forecasts response>}, "board": {"c": 21.5, "rh": 44, "battery": 76}}
#include <Adafruit_GFX.h>
#include <U8g2_for_Adafruit_GFX.h>

#include <cstdio>
#include <fstream>
#include <sstream>
#include <vector>

#include "dashcore.h"
#include "screens.h"

class Canvas : public Adafruit_GFX {
public:
    Canvas() : Adafruit_GFX(400, 300), px(400 * 300, 0xFFFF) {}
    void drawPixel(int16_t x, int16_t y, uint16_t c) override {
        if (x < 0 || y < 0 || x >= 400 || y >= 300) {
            ++outside;
            return;
        }
        px[y * 400 + x] = c;
    }
    bool save(const std::string& path) const {
        FILE* f = std::fopen(path.c_str(), "wb");
        if (!f) return false;
        std::fprintf(f, "P6 400 300 255\n");
        for (uint16_t c : px) {
            unsigned char rgb[3] = {static_cast<unsigned char>((c >> 11) * 255 / 31),
                                    static_cast<unsigned char>(((c >> 5) & 63) * 255 / 63),
                                    static_cast<unsigned char>((c & 31) * 255 / 31)};
            std::fwrite(rgb, 1, 3, f);
        }
        std::fclose(f);
        return true;
    }
    std::vector<uint16_t> px;
    long outside = 0;
};

static std::string slurp(const char* path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

int main(int argc, char** argv) {
    if (argc != 4) {
        std::fprintf(stderr, "usage: preview <dashboard.json> <states.json> <out-dir>\n");
        return 2;
    }
    const std::string cfg_text = slurp(argv[1]), st_text = slurp(argv[2]), out = argv[3];
    dash::Config cfg;
    std::string err;
    if (!dash::parse_config(cfg_text.c_str(), cfg_text.size(), cfg, err)) {
        std::fprintf(stderr, "dashboard: %s\n", err.c_str());
        return 1;
    }
    JsonDocument doc;
    if (deserializeJson(doc, st_text)) {
        std::fprintf(stderr, "states: not valid JSON\n");
        return 1;
    }
    setenv("TZ", doc["tz"] | "UTC0", 1);
    tzset();
    dash::StateStore store;
    // An entity with "was" is first seen in that state, so a change (an appliance just finished) shows.
    JsonDocument before;
    for (JsonPairConst kv : doc["entities"].as<JsonObjectConst>())
        if (!kv.value()["was"].isNull()) before["a"][kv.key()]["s"] = kv.value()["was"];
    if (!before["a"].isNull()) store.apply_event(before.as<JsonVariantConst>());
    JsonDocument ev;
    ev["a"] = doc["entities"];
    store.apply_event(ev.as<JsonVariantConst>());
    store.apply_forecast(cfg.weather, doc["forecast"]);
    dash::Local l;
    l.now = doc["now"] | 0L;
    l.has_board = !doc["board"].isNull();
    l.board_c = doc["board"]["c"] | 0.0f;
    l.board_rh = doc["board"]["rh"] | 0.0f;
    l.battery_pct = doc["board"]["battery"] | -1;
    l.online = true;
    const dash::View v = dash::build_view(cfg, store, l);
    const auto pages = dash::pages(cfg);

    struct P {
        const char* name;
        screens::Palette pal;
    } palettes[] = {{"4c", screens::kFourColour}, {"3c", screens::kThreeColour}, {"bw", screens::kBlackWhite}};
    const char* page_names[] = {"home", "energy", "smoker"};
    int bad = 0;
    for (const P& p : palettes) {
        auto shot = [&](const std::string& name, auto&& draw) {
            Canvas c;
            U8G2_FOR_ADAFRUIT_GFX u8;
            u8.begin(c);
            draw(c, u8);
            const std::string path = out + "/" + p.name + "-" + name + ".ppm";
            if (!c.save(path)) {
                std::fprintf(stderr, "can't write %s\n", path.c_str());
                ++bad;
            }
            if (c.outside) {
                std::fprintf(stderr, "%s: %ld pixels drawn off the screen\n", path.c_str(), c.outside);
                ++bad;
            }
            std::printf("%s\n", path.c_str());
        };
        for (size_t i = 0; i < pages.size(); ++i)
            shot(page_names[static_cast<int>(pages[i])], [&](Canvas& c, U8G2_FOR_ADAFRUIT_GFX& u8) {
                screens::dashboard(c, u8, p.pal, v, pages[i], static_cast<int>(i), static_cast<int>(pages.size()));
            });
        dash::View calm = v;
        calm.alerts.clear();
        shot("home-all-clear", [&](Canvas& c, U8G2_FOR_ADAFRUIT_GFX& u8) {
            screens::dashboard(c, u8, p.pal, calm, dash::Page::Home, 0, static_cast<int>(pages.size()));
        });
        shot("setup", [&](Canvas& c, U8G2_FOR_ADAFRUIT_GFX& u8) {
            screens::setup(c, u8, p.pal,
                           {"Kitchen display", "v0.1.0", "4-colour (GDEY0420F51)", "Not set up", "EPaper-a1b2c3",
                            "K7PX9MRT4QWZ", "http://192.168.4.1/ (on the hotspot)", "", "12345678", "Not set up"});
        });
        shot("setup-door", [&](Canvas& c, U8G2_FOR_ADAFRUIT_GFX& u8) {
            screens::setup(c, u8, p.pal,
                           {"Kitchen display", "v0.1.1", "4-colour (GDEY0420F51)", "Lakeview Home (192.168.100.200)",
                            "", "", "http://192.168.100.200/", "http://192.168.100.200/?door=Q4W8HJ2N", "12345678",
                            "Connected"});
        });
    }
    return bad ? 1 : 0;
}
