#include "dashcore.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <set>

namespace dash {

static const char* kDeg = "\xC2\xB0";

// ---- helpers -----------------------------------------------------------------------------------------------------

bool is_unavailable(const std::string& s) { return s.empty() || s == "unknown" || s == "unavailable"; }

bool is_number(const std::string& s, double* out) {
    if (s.empty()) return false;
    char* end = nullptr;
    double v = std::strtod(s.c_str(), &end);
    if (end == s.c_str() || *end != '\0' || !std::isfinite(v)) return false;
    if (out) *out = v;
    return true;
}

std::string format_number(double v, int decimals) {
    if (decimals < 0) decimals = 0;
    if (decimals > 3) decimals = 3;
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.*f", decimals, v);
    if (std::strcmp(buf, "-0") == 0) return "0";  // -0.2 rounded
    if (decimals > 0) {
        std::string z = std::string("-0.") + std::string(decimals, '0');
        if (z == buf) return z.substr(1);
    }
    return buf;
}

std::string EntityState::attr(const char* k) const {
    auto it = attrs.find(k);
    return it == attrs.end() ? std::string() : it->second;
}

std::string format_value(const EntityState* e, int decimals, bool with_unit) {
    if (!e || is_unavailable(e->state)) return "--";
    double v;
    std::string s = e->state;
    if (is_number(s, &v) && decimals >= 0) s = format_number(v, decimals);
    if (!with_unit) return s;
    std::string unit = e->attr("unit_of_measurement");
    if (unit.empty()) return s;
    if (unit == "%" || unit.rfind(kDeg, 0) == 0) return s + unit;  // 41%, 21.5°C
    return s + " " + unit;
}

// Days since 1970-01-01 for a civil date (Howard Hinnant's algorithm), so no time zone is involved.
static int64_t days_from_civil(int64_t y, unsigned m, unsigned d) {
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

bool parse_iso8601(const std::string& s, time_t& out) {
    int Y, M, D, h = 0, m = 0, sec = 0;
    if (std::sscanf(s.c_str(), "%4d-%2d-%2d", &Y, &M, &D) != 3) return false;
    if (M < 1 || M > 12 || D < 1 || D > 31) return false;
    size_t i = 10;
    long offset = 0;
    if (s.size() > i && (s[i] == 'T' || s[i] == ' ')) {
        if (std::sscanf(s.c_str() + i + 1, "%2d:%2d", &h, &m) != 2) return false;
        i += 6;
        if (s.size() > i && s[i] == ':') {
            if (std::sscanf(s.c_str() + i + 1, "%2d", &sec) != 1) return false;
            i += 3;
        }
        if (s.size() > i && s[i] == '.') {
            ++i;
            while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) ++i;
        }
        if (i < s.size()) {
            if (s[i] == 'Z') {
                ++i;
            } else if (s[i] == '+' || s[i] == '-') {
                int oh = 0, om = 0;
                const char* p = s.c_str() + i + 1;
                if (std::sscanf(p, "%2d:%2d", &oh, &om) != 2 && std::sscanf(p, "%2d%2d", &oh, &om) != 2) return false;
                offset = (oh * 3600L + om * 60L) * (s[i] == '-' ? -1 : 1);
                i = s.size();
            } else {
                return false;
            }
        }
        if (h > 23 || m > 59 || sec > 60) return false;
    }
    const int64_t days = days_from_civil(Y, static_cast<unsigned>(M), static_cast<unsigned>(D));
    out = static_cast<time_t>(days * 86400 + h * 3600 + m * 60 + sec - offset);
    return true;
}

std::string format_hhmm(time_t t) {
    struct tm tmv;
    localtime_r(&t, &tmv);
    char buf[8];
    std::snprintf(buf, sizeof buf, "%02d:%02d", tmv.tm_hour, tmv.tm_min);
    return buf;
}

std::string condition_text(const std::string& key) {
    static const std::map<std::string, std::string> names = {
        {"clear-night", "Clear"},  {"cloudy", "Cloudy"},          {"exceptional", "Warning"},
        {"fog", "Fog"},            {"hail", "Hail"},              {"lightning", "Thunder"},
        {"lightning-rainy", "Thunderstorms"}, {"partlycloudy", "Partly cloudy"}, {"pouring", "Heavy rain"},
        {"rainy", "Rain"},         {"snowy", "Snow"},             {"snowy-rainy", "Sleet"},
        {"sunny", "Sunny"},        {"windy", "Windy"},            {"windy-variant", "Windy"},
    };
    auto it = names.find(key);
    if (it != names.end()) return it->second;
    if (is_unavailable(key)) return "--";
    std::string s = key;
    if (!s.empty()) s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
    return s;
}

int compare_versions(const std::string& a, const std::string& b) {
    auto split = [](const std::string& v, long n[3], std::string& pre) {
        n[0] = n[1] = n[2] = 0;
        std::string s = v;
        if (!s.empty() && (s[0] == 'v' || s[0] == 'V')) s = s.substr(1);
        size_t dash = s.find('-');
        pre = dash == std::string::npos ? "" : s.substr(dash + 1);
        std::sscanf(s.c_str(), "%ld.%ld.%ld", &n[0], &n[1], &n[2]);
    };
    long x[3], y[3];
    std::string px, py;
    split(a, x, px);
    split(b, y, py);
    for (int i = 0; i < 3; ++i)
        if (x[i] != y[i]) return x[i] < y[i] ? -1 : 1;
    if (px == py) return 0;
    if (px.empty()) return 1;   // 1.0.0 > 1.0.0-beta.1
    if (py.empty()) return -1;
    return px < py ? -1 : 1;
}

int battery_percent(int mv) {
    if (mv < 2500) return -1;  // nothing connected (the divider reads ~0)
    // A single Li-Po cell at rest: 3.30 V empty .. 4.15 V full, roughly piecewise linear.
    static const int pts[][2] = {{3300, 0}, {3600, 10}, {3700, 25}, {3800, 50}, {3950, 75}, {4150, 100}};
    if (mv <= pts[0][0]) return 0;
    for (size_t i = 1; i < sizeof pts / sizeof pts[0]; ++i) {
        if (mv <= pts[i][0]) {
            const int x0 = pts[i - 1][0], y0 = pts[i - 1][1], x1 = pts[i][0], y1 = pts[i][1];
            return y0 + (mv - x0) * (y1 - y0) / (x1 - x0);
        }
    }
    return 100;
}

std::string slugify(const std::string& s) {
    std::string out;
    for (unsigned char c : s) {
        if (std::isalnum(c)) out += static_cast<char>(std::tolower(c));
        else if (!out.empty() && out.back() != '_') out += '_';
    }
    while (!out.empty() && out.back() == '_') out.pop_back();
    return out.empty() ? "epaper_dashboard" : out.substr(0, 40);
}

// ---- the dashboard file ------------------------------------------------------------------------------------------

static bool valid_entity_id(const std::string& id) {
    // domain.object_id, lower case letters, digits and underscores
    size_t dot = id.find('.');
    if (id.size() > 255 || dot == std::string::npos || dot == 0 || dot == id.size() - 1) return false;
    if (id.find('.', dot + 1) != std::string::npos) return false;
    for (char c : id)
        if (!(std::islower(static_cast<unsigned char>(c)) || std::isdigit(static_cast<unsigned char>(c)) || c == '_' ||
              c == '.'))
            return false;
    return true;
}

namespace {
struct Reader {
    std::string err;
    bool ok() const { return err.empty(); }
    void fail(const std::string& path, const std::string& msg) {
        if (err.empty()) err = path + ": " + msg;
    }
    std::string text(JsonObjectConst o, const char* k, const std::string& path, bool required = false,
                     size_t max = 40) {
        JsonVariantConst v = o[k];
        if (v.isNull()) {
            if (required) fail(path + "." + k, "missing");
            return "";
        }
        if (!v.is<const char*>()) {
            fail(path + "." + k, "must be text");
            return "";
        }
        std::string s = v.as<const char*>();
        if (s.size() > max) fail(path + "." + k, "longer than " + std::to_string(max) + " characters");
        return s;
    }
    std::string entity(JsonObjectConst o, const char* k, const std::string& path, bool required = false) {
        std::string s = text(o, k, path, required, 255);
        if (!s.empty() && !valid_entity_id(s)) fail(path + "." + k, "\"" + s + "\" is not an entity ID");
        return s;
    }
    double number(JsonObjectConst o, const char* k, const std::string& path, double def) {
        JsonVariantConst v = o[k];
        if (v.isNull()) return def;
        if (!v.is<double>() && !v.is<long>()) {
            fail(path + "." + k, "must be a number");
            return def;
        }
        return v.as<double>();
    }
    std::vector<std::string> strings(JsonObjectConst o, const char* k, const std::string& path,
                                     std::vector<std::string> def) {
        JsonVariantConst v = o[k];
        if (v.isNull()) return def;
        if (!v.is<JsonArrayConst>()) {
            fail(path + "." + k, "must be a list");
            return def;
        }
        std::vector<std::string> out;
        for (JsonVariantConst x : v.as<JsonArrayConst>()) {
            if (!x.is<const char*>()) {
                fail(path + "." + k, "must be a list of text");
                return def;
            }
            out.emplace_back(x.as<const char*>());
        }
        return out;
    }
    JsonArrayConst list(JsonObjectConst o, const char* k, const std::string& path, size_t max) {
        JsonVariantConst v = o[k];
        if (v.isNull()) return JsonArrayConst();
        if (!v.is<JsonArrayConst>()) {
            fail(path + "." + k, "must be a list");
            return JsonArrayConst();
        }
        if (v.size() > max) fail(path + "." + k, "at most " + std::to_string(max) + " entries");
        return v.as<JsonArrayConst>();
    }
    JsonObjectConst object(JsonVariantConst v, const std::string& path) {
        if (!v.is<JsonObjectConst>()) fail(path, "must be an object");
        return v.as<JsonObjectConst>();
    }
    Level level(JsonObjectConst o, const std::string& path, Level def) {
        std::string s = text(o, "level", path);
        if (s.empty()) return def;
        if (s == "alert") return Level::Alert;
        if (s == "warning") return Level::Warning;
        fail(path + ".level", "must be \"alert\" or \"warning\"");
        return def;
    }
    Labelled labelled(JsonObjectConst o, const std::string& path) {
        Labelled l;
        l.label = text(o, "label", path, true, 24);
        l.entity = entity(o, "entity", path, true);
        l.decimals = static_cast<int>(number(o, "decimals", path, -1));
        return l;
    }
    Condition condition(JsonObjectConst o, const std::string& path, Level def) {
        Condition c;
        c.label = text(o, "label", path, true, 32);
        c.entity = entity(o, "entity", path, true);
        c.when = strings(o, "when", path, {});
        if (!o["above"].isNull()) c.has_above = true, c.above = number(o, "above", path, 0);
        if (!o["below"].isNull()) c.has_below = true, c.below = number(o, "below", path, 0);
        if (c.when.empty() && !c.has_above && !c.has_below) c.when = {"on"};
        c.level = level(o, path, def);
        return c;
    }
};
}  // namespace

bool parse_config(const char* json, size_t len, Config& out, std::string& err) {
    JsonDocument doc;
    DeserializationError de = deserializeJson(doc, json, len);
    if (de) {
        err = std::string("not valid JSON (") + de.c_str() + ")";
        return false;
    }
    Reader r;
    JsonObjectConst root = r.object(doc.as<JsonVariantConst>(), "dashboard");
    if (!r.ok()) {
        err = r.err;
        return false;
    }
    Config c;
    std::string t = r.text(root, "title", "dashboard", false, 24);
    if (!t.empty()) c.title = t;
    c.weather = r.entity(root, "weather", "dashboard");
    std::string unit = r.text(root, "temperature_unit", "dashboard", false, 4);
    if (!unit.empty()) {
        if (unit == "C" || unit == "\xC2\xB0" "C") c.temperature_unit = "\xC2\xB0" "C";
        else if (unit == "F" || unit == "\xC2\xB0" "F") c.temperature_unit = "\xC2\xB0" "F";
        else r.fail("dashboard.temperature_unit", "must be \"C\" or \"F\"");
    }
    c.board_sensor_name = r.text(root, "board_sensor", "dashboard", false, 16);
    c.co2_warning = r.number(root, "co2_warning", "dashboard", c.co2_warning);
    c.co2_alert = r.number(root, "co2_alert", "dashboard", c.co2_alert);
    double rm = r.number(root, "refresh_minutes", "dashboard", c.refresh_minutes);
    double gap = r.number(root, "min_gap_seconds", "dashboard", c.min_gap_seconds);
    double hold = r.number(root, "finished_hold_minutes", "dashboard", c.finished_hold_minutes);
    if (rm < 1 || rm > 240) r.fail("dashboard.refresh_minutes", "must be 1 to 240");
    if (gap < 10 || gap > 3600) r.fail("dashboard.min_gap_seconds", "must be 10 to 3600");
    if (hold < 0 || hold > 1440) r.fail("dashboard.finished_hold_minutes", "must be 0 to 1440");
    c.refresh_minutes = static_cast<uint32_t>(rm);
    c.min_gap_seconds = static_cast<uint32_t>(gap);
    c.finished_hold_minutes = static_cast<uint32_t>(hold);

    size_t i = 0;
    for (JsonVariantConst v : r.list(root, "rooms", "dashboard", kMaxRooms)) {
        std::string p = "rooms[" + std::to_string(i++) + "]";
        JsonObjectConst o = r.object(v, p);
        Room rm2;
        rm2.name = r.text(o, "name", p, true, 16);
        rm2.temperature = r.entity(o, "temperature", p);
        rm2.humidity = r.entity(o, "humidity", p);
        rm2.co2 = r.entity(o, "co2", p);
        c.rooms.push_back(rm2);
    }
    i = 0;
    for (JsonVariantConst v : r.list(root, "appliances", "dashboard", kMaxAppliances)) {
        std::string p = "appliances[" + std::to_string(i++) + "]";
        JsonObjectConst o = r.object(v, p);
        Appliance a;
        a.name = r.text(o, "name", p, true, 16);
        a.running = r.entity(o, "running", p, true);
        a.finish = r.entity(o, "finish", p);
        a.progress = r.entity(o, "progress", p);
        a.running_states = r.strings(o, "running_states", p, a.running_states);
        c.appliances.push_back(a);
    }
    if (!root["car"].isNull()) {
        JsonObjectConst o = r.object(root["car"], "car");
        c.has_car = true;
        c.car.name = r.text(o, "name", "car", false, 16);
        if (c.car.name.empty()) c.car.name = "Car";
        c.car.battery = r.entity(o, "battery", "car", true);
        c.car.range = r.entity(o, "range", "car");
        c.car.charging = r.entity(o, "charging", "car");
        c.car.low_battery = r.number(o, "low_battery", "car", c.car.low_battery);
        i = 0;
        for (JsonVariantConst v : r.list(o, "details", "car", kMaxDetails)) {
            std::string p = "car.details[" + std::to_string(i++) + "]";
            c.car.details.push_back(r.labelled(r.object(v, p), p));
        }
        i = 0;
        for (JsonVariantConst v : r.list(o, "notices", "car", kMaxDetails)) {
            std::string p = "car.notices[" + std::to_string(i++) + "]";
            c.car.notices.push_back(r.condition(r.object(v, p), p, Level::Warning));
        }
    }
    i = 0;
    for (JsonVariantConst v : r.list(root, "energy", "dashboard", kMaxEnergy)) {
        std::string p = "energy[" + std::to_string(i++) + "]";
        c.energy.push_back(r.labelled(r.object(v, p), p));
    }
    i = 0;
    for (JsonVariantConst v : r.list(root, "alerts", "dashboard", kMaxAlerts)) {
        std::string p = "alerts[" + std::to_string(i++) + "]";
        c.alerts.push_back(r.condition(r.object(v, p), p, Level::Alert));
    }
    if (!root["smoker"].isNull()) {
        JsonObjectConst o = r.object(root["smoker"], "smoker");
        c.has_smoker = true;
        c.smoker.name = r.text(o, "name", "smoker", false, 16);
        if (c.smoker.name.empty()) c.smoker.name = "Smoker";
        c.smoker.pit = r.entity(o, "pit", "smoker", true);
        c.smoker.pit_target = r.entity(o, "pit_target", "smoker");
        i = 0;
        for (JsonVariantConst v : r.list(o, "probes", "smoker", kMaxProbes)) {
            std::string p = "smoker.probes[" + std::to_string(i++) + "]";
            JsonObjectConst po = r.object(v, p);
            Probe pr;
            pr.label = r.text(po, "label", p, true, 12);
            pr.temp = r.entity(po, "temp", p, true);
            pr.target = r.entity(po, "target", p);
            c.smoker.probes.push_back(pr);
        }
    }
    for (JsonPairConst kv : root) {
        static const std::set<std::string> known = {
            "title", "weather", "temperature_unit", "board_sensor", "co2_warning", "co2_alert", "refresh_minutes",
            "min_gap_seconds", "finished_hold_minutes", "rooms", "appliances", "car", "energy", "alerts", "smoker",
            "$comment"};
        if (!known.count(kv.key().c_str())) r.fail(std::string("dashboard.") + kv.key().c_str(), "unknown setting");
    }
    if (r.ok() && c.entity_ids().size() > kMaxEntities)
        r.fail("dashboard", "uses more than " + std::to_string(kMaxEntities) + " entities");
    if (!r.ok()) {
        err = r.err;
        return false;
    }
    out = std::move(c);
    err.clear();
    return true;
}

std::vector<std::string> Config::entity_ids() const {
    std::vector<std::string> ids;
    std::set<std::string> seen;
    auto add = [&](const std::string& id) {
        if (!id.empty() && seen.insert(id).second) ids.push_back(id);
    };
    add(weather);
    for (const auto& r : rooms) add(r.temperature), add(r.humidity), add(r.co2);
    for (const auto& a : appliances) add(a.running), add(a.finish), add(a.progress);
    if (has_car) {
        add(car.battery), add(car.range), add(car.charging);
        for (const auto& d : car.details) add(d.entity);
        for (const auto& n : car.notices) add(n.entity);
    }
    for (const auto& e : energy) add(e.entity);
    for (const auto& a : alerts) add(a.entity);
    if (has_smoker) {
        add(smoker.pit), add(smoker.pit_target);
        for (const auto& p : smoker.probes) add(p.temp), add(p.target);
    }
    return ids;
}

// ---- Home Assistant state ----------------------------------------------------------------------------------------

void StateStore::merge_attrs(EntityState& st, JsonObjectConst attrs) {
    static const std::set<std::string> keep = {"unit_of_measurement", "device_class", "temperature",
                                               "temperature_unit", "humidity", "friendly_name"};
    for (JsonPairConst kv : attrs) {
        if (!keep.count(kv.key().c_str())) continue;
        JsonVariantConst v = kv.value();
        if (v.isNull()) {
            st.attrs.erase(kv.key().c_str());
            continue;
        }
        if (v.is<const char*>()) st.attrs[kv.key().c_str()] = v.as<const char*>();
        else if (v.is<long>()) st.attrs[kv.key().c_str()] = std::to_string(v.as<long>());
        else if (v.is<double>()) st.attrs[kv.key().c_str()] = format_number(v.as<double>(), 2);
        else if (v.is<bool>()) st.attrs[kv.key().c_str()] = v.as<bool>() ? "true" : "false";
        else st.attrs.erase(kv.key().c_str());
    }
}

void StateStore::apply_event(JsonVariantConst ev, bool snapshot) {
    if (snapshot && ev["a"].is<JsonObjectConst>()) {
        JsonObjectConst adds = ev["a"].as<JsonObjectConst>();
        for (auto it = states_.begin(); it != states_.end();)
            it = adds[it->first.c_str()].isNull() ? states_.erase(it) : std::next(it);
    }
    for (JsonPairConst kv : ev["a"].as<JsonObjectConst>()) {
        EntityState st;
        JsonObjectConst o = kv.value().as<JsonObjectConst>();
        st.state = o["s"] | "";
        st.last_changed = o["lc"] | 0.0;
        merge_attrs(st, o["a"].as<JsonObjectConst>());
        // A resubscribe after a reconnect sends every entity again: keep what this device saw before.
        auto old = states_.find(kv.key().c_str());
        if (old != states_.end())
            st.previous_state = old->second.state != st.state ? old->second.state : old->second.previous_state;
        states_[kv.key().c_str()] = std::move(st);
    }
    for (JsonPairConst kv : ev["c"].as<JsonObjectConst>()) {
        EntityState& st = states_[kv.key().c_str()];
        JsonObjectConst plus = kv.value()["+"].as<JsonObjectConst>();
        if (!plus["s"].isNull()) {
            std::string now_state = plus["s"] | "";
            if (now_state != st.state) st.previous_state = st.state;
            st.state = now_state;
        }
        if (!plus["lc"].isNull()) st.last_changed = plus["lc"] | 0.0;
        merge_attrs(st, plus["a"].as<JsonObjectConst>());
        for (JsonVariantConst k : kv.value()["-"]["a"].as<JsonArrayConst>()) st.attrs.erase(k.as<const char*>());
    }
    for (JsonVariantConst k : ev["r"].as<JsonArrayConst>()) states_.erase(k.as<const char*>());
    ++generation_;
}

void StateStore::apply_forecast(const std::string& entity, JsonVariantConst response) {
    forecast_.clear();
    for (JsonVariantConst f : response[entity]["forecast"].as<JsonArrayConst>()) {
        ForecastDay d;
        time_t t;
        if (!parse_iso8601(f["datetime"] | "", t)) continue;
        d.day = t;
        d.condition = f["condition"] | "";
        if (f["temperature"].is<double>()) d.has_high = true, d.high = f["temperature"].as<double>();
        if (f["templow"].is<double>()) d.has_low = true, d.low = f["templow"].as<double>();
        if (f["precipitation_probability"].is<double>())
            d.has_rain = true, d.rain = f["precipitation_probability"].as<double>();
        forecast_.push_back(d);
        if (forecast_.size() >= 3) break;
    }
    ++generation_;
}

const EntityState* StateStore::get(const std::string& id) const {
    if (id.empty()) return nullptr;
    auto it = states_.find(id);
    return it == states_.end() ? nullptr : &it->second;
}

// ---- the view ----------------------------------------------------------------------------------------------------

static bool state_in(const EntityState* e, const std::vector<std::string>& list) {
    if (!e) return false;
    for (const auto& s : list)
        if (e->state == s) return true;
    return false;
}

static bool condition_true(const Condition& c, const StateStore& st) {
    const EntityState* e = st.get(c.entity);
    if (!e || is_unavailable(e->state)) return false;
    if (state_in(e, c.when)) return true;
    double v;
    if ((c.has_above || c.has_below) && is_number(e->state, &v)) {
        if (c.has_above && v > c.above) return true;
        if (c.has_below && v < c.below) return true;
    }
    return false;
}

static std::string temp_text(double v) { return format_number(v, 0) + kDeg; }

static std::string forecast_line(const ForecastDay& d) {
    std::string s;
    if (d.has_high) s += "High " + temp_text(d.high);
    if (d.has_low) s += std::string(s.empty() ? "" : "  ") + "Low " + temp_text(d.low);
    if (d.has_rain) s += std::string(s.empty() ? "" : "  ") + "Rain " + format_number(d.rain, 0) + "%";
    return s;
}

static int local_day(time_t t) {
    struct tm tmv;
    localtime_r(&t, &tmv);
    return tmv.tm_year * 400 + tmv.tm_yday;
}

View build_view(const Config& cfg, const StateStore& st, const Local& local) {
    View v;
    v.title = cfg.title;
    v.battery_pct = local.battery_pct;
    v.online = local.online;
    v.update_available = local.update_available;
    if (local.now > 1600000000) {
        struct tm tmv;
        localtime_r(&local.now, &tmv);
        char buf[24];
        std::strftime(buf, sizeof buf, "%a %d %b", &tmv);
        v.date = buf;
        v.time = format_hhmm(local.now);
    }

    // Weather: now from the entity, today and tomorrow from the forecast.
    if (!cfg.weather.empty()) {
        const EntityState* w = st.get(cfg.weather);
        v.weather.present = true;
        if (w) {
            v.weather.condition_key = w->state;
            v.weather.condition = condition_text(w->state);
            double t;
            if (is_number(w->attr("temperature"), &t)) v.weather.temp = temp_text(t);
            double h;
            if (is_number(w->attr("humidity"), &h)) v.weather.humidity = format_number(h, 0) + "%";
        } else {
            v.weather.condition = "--";
        }
        if (v.weather.temp.empty()) v.weather.temp = "--";
        const int today = local.now ? local_day(local.now) : 0;
        for (const ForecastDay& d : st.forecast()) {
            int day = local_day(d.day);
            if (v.weather.today.empty() && (day == today || !local.now)) v.weather.today = forecast_line(d);
            else if (v.weather.tomorrow.empty() && day > today) v.weather.tomorrow = forecast_line(d);
        }
    }

    // Rooms, then the board's own sensor as the last row.
    for (const Room& r : cfg.rooms) {
        RoomRow row;
        row.name = r.name;
        const EntityState* t = st.get(r.temperature);
        double x;
        row.temp = (t && is_number(t->state, &x)) ? format_number(x, 1) + kDeg : (r.temperature.empty() ? "" : "--");
        row.humidity = r.humidity.empty() ? "" : format_value(st.get(r.humidity), 0);
        if (!r.co2.empty()) {
            const EntityState* c = st.get(r.co2);
            row.co2 = format_value(c, 0, false);
            if (c && is_number(c->state, &x)) {
                row.co2 += " ppm";
                row.co2_level = x >= cfg.co2_alert ? Level::Alert : x >= cfg.co2_warning ? Level::Warning : Level::Normal;
            }
        }
        v.rooms.push_back(row);
    }
    if (!cfg.board_sensor_name.empty() && local.has_board) {
        RoomRow row;
        row.name = cfg.board_sensor_name;
        double t = local.board_c;
        if (cfg.temperature_unit == "\xC2\xB0" "F") t = t * 9.0 / 5.0 + 32.0;
        row.temp = format_number(t, 1) + kDeg;
        row.humidity = format_number(local.board_rh, 0) + "%";
        v.rooms.push_back(row);
    }

    // Appliances: running (with finish time and progress), just finished, or off. "Finished" needs a change from
    // running seen by this device: a Home Assistant restart resets last_changed on every entity.
    for (const Appliance& a : cfg.appliances) {
        ApplianceRow row;
        row.name = a.name;
        const EntityState* run = st.get(a.running);
        if (!run || is_unavailable(run->state)) {
            row.status = "--";
        } else if (state_in(run, a.running_states)) {
            row.status = "Running";
            const EntityState* f = st.get(a.finish);
            time_t ft;
            if (f && parse_iso8601(f->state, ft)) row.status += ", done " + format_hhmm(ft);
            const EntityState* p = st.get(a.progress);
            double pct;
            if (p && is_number(p->state, &pct)) row.progress = std::max(0, std::min(100, static_cast<int>(pct + 0.5)));
        } else if (std::find(a.running_states.begin(), a.running_states.end(), run->previous_state) !=
                       a.running_states.end() &&
                   run->last_changed > 0 && local.now > 0 &&
                   local.now - static_cast<time_t>(run->last_changed) <
                       static_cast<time_t>(cfg.finished_hold_minutes) * 60 &&
                   local.now >= static_cast<time_t>(run->last_changed)) {
            row.status = "Finished " + format_hhmm(static_cast<time_t>(run->last_changed));
            row.level = Level::Warning;
        } else {
            row.status = "Off";
        }
        v.appliances.push_back(row);
    }

    // Car.
    if (cfg.has_car) {
        CarView& c = v.car;
        c.present = true;
        c.name = cfg.car.name;
        const EntityState* b = st.get(cfg.car.battery);
        double pct;
        if (b && is_number(b->state, &pct)) {
            c.battery_pct = std::max(0, std::min(100, static_cast<int>(pct + 0.5)));
            c.battery = std::to_string(c.battery_pct) + "%";
            if (pct < cfg.car.low_battery) c.level = Level::Warning;
        } else {
            c.battery = "--";
        }
        c.range = cfg.car.range.empty() ? "" : format_value(st.get(cfg.car.range), 0);
        const EntityState* ch = st.get(cfg.car.charging);
        c.charging = ch && (ch->state == "on" || ch->state == "charging" || ch->state == "true");
        for (const Labelled& d : cfg.car.details) c.details.push_back({d.label, format_value(st.get(d.entity), d.decimals)});
        for (const Condition& n : cfg.car.notices)
            if (condition_true(n, st)) c.notices.push_back({n.label, n.level});
    }

    for (const Labelled& e : cfg.energy) v.energy.push_back({e.label, format_value(st.get(e.entity), e.decimals)});

    // Alerts: red ones first, then warnings, in the file's order.
    for (Level lv : {Level::Alert, Level::Warning})
        for (const Condition& a : cfg.alerts)
            if (a.level == lv && condition_true(a, st)) v.alerts.push_back({a.label, a.level});

    // Smoker.
    if (cfg.has_smoker) {
        SmokerView& s = v.smoker;
        s.present = true;
        s.name = cfg.smoker.name;
        const EntityState* pit = st.get(cfg.smoker.pit);
        double x;
        s.on = pit && is_number(pit->state, &x);
        s.pit = s.on ? format_number(x, 0) + kDeg : "--";
        const EntityState* pt = st.get(cfg.smoker.pit_target);
        if (pt && is_number(pt->state, &x)) s.pit_target = format_number(x, 0) + kDeg;
        for (const Probe& p : cfg.smoker.probes) {
            ProbeRow row;
            row.label = p.label;
            const EntityState* t = st.get(p.temp);
            const EntityState* g = st.get(p.target);
            double tv = 0, gv = 0;
            bool has_t = t && is_number(t->state, &tv), has_g = g && is_number(g->state, &gv);
            row.temp = has_t ? format_number(tv, 0) + kDeg : "--";
            row.target = has_g ? format_number(gv, 0) + kDeg : "";
            if (has_t && has_g && gv > 0) {
                row.pct = std::max(0, std::min(100, static_cast<int>(tv * 100.0 / gv)));
                row.ready = tv >= gv;
            }
            s.probes.push_back(row);
        }
    }
    return v;
}

std::vector<Page> pages(const Config& cfg) {
    std::vector<Page> p{Page::Home};
    if (!cfg.energy.empty() || (cfg.has_car && (!cfg.car.details.empty())))
        p.push_back(Page::Energy);
    if (cfg.has_smoker) p.push_back(Page::Smoker);
    return p;
}

static void put(std::string& out, const std::string& s) {
    out += s;
    out += '\x1f';
}

std::string urgent_fingerprint(const View& v) {
    std::string out;
    for (const Note& a : v.alerts) put(out, std::to_string(static_cast<int>(a.level)) + a.text);
    put(out, "|");
    // "Running, done 14:20" -> "Running": a moving finish estimate is not urgent, starting or finishing is.
    for (const ApplianceRow& a : v.appliances)
        put(out, std::to_string(static_cast<int>(a.level)) + a.name + a.status.substr(0, a.status.find(',')));
    put(out, "|");
    for (const Note& n : v.car.notices) put(out, n.text);
    return out;
}

std::string fingerprint(const View& v, Page p) {
    std::string out = urgent_fingerprint(v);
    put(out, v.title);
    put(out, v.date);
    put(out, std::to_string(v.battery_pct / 10) + (v.online ? "o" : "x") + (v.update_available ? "u" : ""));
    switch (p) {
        case Page::Home:
            put(out, v.weather.temp + v.weather.condition + v.weather.humidity + v.weather.today + v.weather.tomorrow);
            for (const RoomRow& r : v.rooms) put(out, r.name + r.temp + r.humidity + r.co2);
            for (const ApplianceRow& a : v.appliances) put(out, a.status + std::to_string(a.progress / 5));
            put(out, v.car.battery + v.car.range + (v.car.charging ? "c" : ""));
            break;
        case Page::Energy:
            for (const Pair& e : v.energy) put(out, e.value);
            for (const Pair& d : v.car.details) put(out, d.value);
            put(out, v.car.battery + v.car.range + (v.car.charging ? "c" : ""));
            break;
        case Page::Smoker:
            put(out, v.smoker.pit + v.smoker.pit_target);
            for (const ProbeRow& r : v.smoker.probes) put(out, r.temp + r.target);
            break;
    }
    return out;
}

Reason decide_redraw(const RedrawState& last, uint32_t now_s, const std::string& fp, const std::string& urgent,
                     uint32_t interval_s, uint32_t min_gap_s) {
    if (!last.drawn) return Reason::First;
    const uint32_t since = now_s - last.at;
    if (urgent != last.urgent && since >= min_gap_s) return Reason::Urgent;
    if (fp != last.fp && since >= interval_s) return Reason::Periodic;
    return Reason::None;
}

// ---- Settings page lockout ---------------------------------------------------------------------------------------

bool PinGuard::locked(Client& c, uint32_t now) {
    // Cleared once over, so the signed difference can't turn positive again when millis() has moved 2^31 on.
    if (c.locked_until && static_cast<int32_t>(c.locked_until - now) <= 0) c.locked_until = 0;
    return c.locked_until != 0;
}

PinGuard::Client* PinGuard::find(Client* list, int n, uint32_t ip) {
    for (int i = 0; i < n; ++i)
        if (list[i].ip == ip) return &list[i];
    return nullptr;
}

bool PinGuard::may_try(uint32_t ip, uint32_t now) {
    if (ip == 0) return false;  // an address that can't be read gets no tries
    if (Client* t = find(trusted_, 4, ip)) return !locked(*t, now);
    if (locked(all_others_, now)) return false;
    if (Client* c = find(others_, 8, ip)) return !locked(*c, now);
    // A new address takes an empty slot, or one whose wrong PINs are over: never one still counting, so switching
    // addresses can't reset a count.
    Client* spare = nullptr;
    for (Client& c : others_) {
        const bool idle = c.ip == 0 || (!locked(c, now) && (c.fails == 0 || now - c.window > kLockMs));
        if (idle && (!spare || c.ip == 0 || now - c.seen > now - spare->seen)) spare = &c;
    }
    if (!spare) return false;
    *spare = Client{};
    spare->ip = ip;
    spare->seen = now;
    return true;
}

void PinGuard::result(uint32_t ip, uint32_t now, bool ok) {
    if (ip == 0) return;
    Client* t = find(trusted_, 4, ip);
    Client* c = t ? t : find(others_, 8, ip);
    if (ok) {
        if (!t) {
            Client* slot = &trusted_[0];  // the one seen longest ago
            for (Client& x : trusted_)
                if (slot->ip != 0 && (x.ip == 0 || now - x.seen > now - slot->seen)) slot = &x;
            *slot = Client{};
            slot->ip = ip;
            if (c) *c = Client{};
            t = slot;
        }
        t->seen = now;
        t->fails = 0;
        return;
    }
    if (!c) return;
    c->seen = now;
    if (c->fails == 0 || now - c->window > kLockMs) c->window = now, c->fails = 0;
    if (++c->fails >= kPerAddress) c->locked_until = (now + kLockMs) | 1, c->fails = 0;  // | 1: never 0 while locked
    if (t) return;
    Client& all = all_others_;
    if (all.fails == 0 || now - all.window > kLockMs) all.window = now, all.fails = 0;
    if (++all.fails >= kAllOthers) all.locked_until = (now + kLockMs) | 1, all.fails = 0;
}

}  // namespace dash
