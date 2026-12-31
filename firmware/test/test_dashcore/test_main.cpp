// The dashboard logic on this computer: pio test -e native. Made-up entities and values only.
#include <unity.h>

#include <cstdlib>
#include <cstring>
#include <string>

#include "dashcore.h"

using namespace dash;

static const char* kConfig = R"({
  "title": "Lakeview",
  "weather": "weather.home",
  "temperature_unit": "F",
  "board_sensor": "Kitchen",
  "rooms": [
    {"name": "Hall", "temperature": "sensor.hall_temperature", "humidity": "sensor.hall_humidity",
     "co2": "sensor.hall_co2"}
  ],
  "appliances": [
    {"name": "Washer", "running": "binary_sensor.washer_running", "finish": "sensor.washer_finish",
     "progress": "sensor.washer_progress"}
  ],
  "car": {"name": "Car", "battery": "sensor.car_battery", "range": "sensor.car_range",
          "details": [{"label": "Odometer", "entity": "sensor.car_odometer", "decimals": 0}],
          "notices": [{"label": "Service due", "entity": "binary_sensor.car_service"}]},
  "energy": [{"label": "Today", "entity": "sensor.energy_today", "decimals": 1}],
  "alerts": [
    {"label": "Garage open", "entity": "cover.garage", "when": ["open", "opening"]},
    {"label": "Detergent low", "entity": "binary_sensor.washer_detergent", "level": "warning"},
    {"label": "Leak", "entity": "binary_sensor.sink_leak"}
  ],
  "smoker": {"pit": "sensor.pit", "probes": [{"label": "Brisket", "temp": "sensor.probe1", "target": "sensor.probe1_target"}]}
})";

static const time_t kNow = 1797000000;  // a fixed moment, read in UTC (TZ set in main)

static Config load(const char* json = kConfig) {
    Config c;
    std::string err;
    bool ok = parse_config(json, std::strlen(json), c, err);
    TEST_ASSERT_TRUE_MESSAGE(ok, err.c_str());
    return c;
}

static void apply(StateStore& st, const char* json) {
    JsonDocument doc;
    TEST_ASSERT_FALSE(deserializeJson(doc, json));
    st.apply_event(doc.as<JsonVariantConst>());
}

static StateStore sample_state() {
    StateStore st;
    char buf[2048];
    std::snprintf(buf, sizeof buf, R"({"a": {
      "weather.home": {"s": "partlycloudy", "a": {"temperature": 41.4, "humidity": 80, "friendly_name": "Home"}, "lc": 1},
      "sensor.hall_temperature": {"s": "69.34", "a": {"unit_of_measurement": "°F"}, "lc": 1},
      "sensor.hall_humidity": {"s": "41", "a": {"unit_of_measurement": "%%"}, "lc": 1},
      "sensor.hall_co2": {"s": "1210", "a": {"unit_of_measurement": "ppm"}, "lc": 1},
      "binary_sensor.washer_running": {"s": "on", "lc": %ld},
      "sensor.washer_finish": {"s": "2026-12-11T15:20:00+00:00"},
      "sensor.washer_progress": {"s": "45"},
      "sensor.car_battery": {"s": "18", "a": {"unit_of_measurement": "%%"}},
      "sensor.car_range": {"s": "61.4", "a": {"unit_of_measurement": "mi"}},
      "sensor.car_odometer": {"s": "12034.6", "a": {"unit_of_measurement": "mi"}},
      "binary_sensor.car_service": {"s": "off"},
      "sensor.energy_today": {"s": "23.466", "a": {"unit_of_measurement": "kWh"}},
      "cover.garage": {"s": "closed"},
      "binary_sensor.washer_detergent": {"s": "on"},
      "binary_sensor.sink_leak": {"s": "off"},
      "sensor.pit": {"s": "251.2"},
      "sensor.probe1": {"s": "203"},
      "sensor.probe1_target": {"s": "200"}
    }})",
                  static_cast<long>(kNow - 1800));
    apply(st, buf);
    return st;
}

static Local local_now() {
    Local l;
    l.now = kNow;
    l.has_board = true;
    l.board_c = 20.0f;
    l.board_rh = 45.0f;
    l.battery_pct = 80;
    l.online = true;
    return l;
}

// ---- the dashboard file ----------------------------------------------------------------------------------------

void test_config_parses_and_lists_entities_once() {
    Config c = load();
    TEST_ASSERT_EQUAL_STRING("Lakeview", c.title.c_str());
    TEST_ASSERT_EQUAL_STRING("\xC2\xB0" "F", c.temperature_unit.c_str());
    auto ids = c.entity_ids();
    TEST_ASSERT_EQUAL(18, ids.size());
    TEST_ASSERT_EQUAL_STRING("weather.home", ids[0].c_str());
    TEST_ASSERT_EQUAL(3, pages(c).size());
}

void test_config_rejects_bad_input() {
    struct Case { const char* json; const char* expect; };
    const Case cases[] = {
        {"not json", "not valid JSON"},
        {"[]", "must be an object"},
        {R"({"weather": "Weather Home"})", "is not an entity ID"},
        {R"({"rooms": [{"temperature": "sensor.x"}]})", "rooms[0].name: missing"},
        {R"({"alerts": [{"label": "x", "entity": "binary_sensor.x", "level": "red"}]})", "level"},
        {R"({"refresh_minutes": 0})", "refresh_minutes"},
        {R"({"colour": "red"})", "unknown setting"},
        {R"({"rooms": [{"name":"a"},{"name":"b"},{"name":"c"},{"name":"d"},{"name":"e"}]})", "at most 4"},
    };
    for (const Case& k : cases) {
        Config c;
        std::string err;
        TEST_ASSERT_FALSE_MESSAGE(parse_config(k.json, std::strlen(k.json), c, err), k.json);
        TEST_ASSERT_TRUE_MESSAGE(err.find(k.expect) != std::string::npos, err.c_str());
    }
}

void test_config_defaults() {
    Config c = load("{}");
    TEST_ASSERT_EQUAL_STRING("Home", c.title.c_str());
    TEST_ASSERT_EQUAL(30, c.refresh_minutes);
    TEST_ASSERT_EQUAL(0, c.entity_ids().size());
    TEST_ASSERT_EQUAL(1, pages(c).size());
}

// ---- state -----------------------------------------------------------------------------------------------------

void test_state_changes_and_removals() {
    StateStore st = sample_state();
    uint32_t g = st.generation();
    apply(st, R"({"c": {"cover.garage": {"+": {"s": "open", "lc": 1797000100.5}},
                        "sensor.hall_co2": {"-": {"a": ["unit_of_measurement"]}}},
                  "r": ["sensor.pit"]})");
    TEST_ASSERT_NOT_EQUAL(g, st.generation());
    TEST_ASSERT_EQUAL_STRING("open", st.get("cover.garage")->state.c_str());
    TEST_ASSERT_EQUAL_DOUBLE(1797000100.5, st.get("cover.garage")->last_changed);
    TEST_ASSERT_EQUAL_STRING("", st.get("sensor.hall_co2")->attr("unit_of_measurement").c_str());
    TEST_ASSERT_NULL(st.get("sensor.pit"));
    TEST_ASSERT_EQUAL_STRING("80", st.get("weather.home")->attr("humidity").c_str());
}

void test_forecast() {
    StateStore st = sample_state();
    JsonDocument doc;
    deserializeJson(doc, R"({"weather.home": {"forecast": [
        {"datetime": "2026-12-11T12:00:00+00:00", "condition": "rainy", "temperature": 44.6, "templow": 33.1,
         "precipitation_probability": 40},
        {"datetime": "2026-12-12T12:00:00+00:00", "condition": "sunny", "temperature": 39, "templow": 28}]}})");
    st.apply_forecast("weather.home", doc.as<JsonVariantConst>());
    TEST_ASSERT_EQUAL(2, st.forecast().size());
    View v = build_view(load(), st, local_now());
    TEST_ASSERT_EQUAL_STRING("High 45\xC2\xB0  Low 33\xC2\xB0  Rain 40%", v.weather.today.c_str());
    TEST_ASSERT_EQUAL_STRING("High 39\xC2\xB0  Low 28\xC2\xB0", v.weather.tomorrow.c_str());
}

// ---- the view --------------------------------------------------------------------------------------------------

void test_view_home() {
    View v = build_view(load(), sample_state(), local_now());
    TEST_ASSERT_EQUAL_STRING("Fri 11 Dec", v.date.c_str());
    TEST_ASSERT_EQUAL_STRING("41\xC2\xB0", v.weather.temp.c_str());
    TEST_ASSERT_EQUAL_STRING("Partly cloudy", v.weather.condition.c_str());
    TEST_ASSERT_EQUAL(2, v.rooms.size());
    TEST_ASSERT_EQUAL_STRING("69.3\xC2\xB0", v.rooms[0].temp.c_str());
    TEST_ASSERT_EQUAL_STRING("41%", v.rooms[0].humidity.c_str());
    TEST_ASSERT_EQUAL_STRING("1210 ppm", v.rooms[0].co2.c_str());
    TEST_ASSERT_EQUAL(static_cast<int>(Level::Warning), static_cast<int>(v.rooms[0].co2_level));
    TEST_ASSERT_EQUAL_STRING("Kitchen", v.rooms[1].name.c_str());
    TEST_ASSERT_EQUAL_STRING("68.0\xC2\xB0", v.rooms[1].temp.c_str());  // 20 °C shown in °F
    TEST_ASSERT_EQUAL_STRING("Running, done 15:20", v.appliances[0].status.c_str());
    TEST_ASSERT_EQUAL(45, v.appliances[0].progress);
    TEST_ASSERT_EQUAL_STRING("18%", v.car.battery.c_str());
    TEST_ASSERT_EQUAL(static_cast<int>(Level::Warning), static_cast<int>(v.car.level));  // below 20 %
    TEST_ASSERT_EQUAL_STRING("61 mi", v.car.range.c_str());
    TEST_ASSERT_EQUAL_STRING("12035 mi", v.car.details[0].value.c_str());
    TEST_ASSERT_EQUAL(0, v.car.notices.size());
    TEST_ASSERT_EQUAL_STRING("23.5 kWh", v.energy[0].value.c_str());
    TEST_ASSERT_EQUAL(1, v.alerts.size());
    TEST_ASSERT_EQUAL_STRING("Detergent low", v.alerts[0].text.c_str());
    TEST_ASSERT_EQUAL_STRING("251\xC2\xB0", v.smoker.pit.c_str());
    TEST_ASSERT_TRUE(v.smoker.probes[0].ready);
    TEST_ASSERT_EQUAL(100, v.smoker.probes[0].pct);
}

void test_alerts_order_and_thresholds() {
    const char* cfg = R"({"alerts": [
        {"label": "Warm", "entity": "sensor.t", "above": 30, "level": "warning"},
        {"label": "Cold", "entity": "sensor.t", "below": 5},
        {"label": "Door", "entity": "binary_sensor.door"}]})";
    StateStore st;
    apply(st, R"({"a": {"sensor.t": {"s": "31"}, "binary_sensor.door": {"s": "on"}}})");
    View v = build_view(load(cfg), st, local_now());
    TEST_ASSERT_EQUAL(2, v.alerts.size());
    TEST_ASSERT_EQUAL_STRING("Door", v.alerts[0].text.c_str());   // red first
    TEST_ASSERT_EQUAL_STRING("Warm", v.alerts[1].text.c_str());
    apply(st, R"({"c": {"sensor.t": {"+": {"s": "unavailable"}}}})");
    v = build_view(load(cfg), st, local_now());
    TEST_ASSERT_EQUAL(1, v.alerts.size());  // an unavailable sensor raises nothing
}

void test_appliance_finished_then_off() {
    const char* cfg = R"({"appliances": [{"name": "Dryer", "running": "sensor.dryer_state",
                                          "running_states": ["run"]}]})";
    StateStore st;
    char buf[256];
    std::snprintf(buf, sizeof buf, R"({"a": {"sensor.dryer_state": {"s": "stop", "lc": %ld}}})",
                  static_cast<long>(kNow - 600));
    apply(st, buf);
    View v = build_view(load(cfg), st, local_now());
    // Stopped when first seen (a Home Assistant restart resets last_changed): not "Finished".
    TEST_ASSERT_EQUAL_STRING("Off", v.appliances[0].status.c_str());
    apply(st, R"({"c": {"sensor.dryer_state": {"+": {"s": "run"}}}})");
    std::snprintf(buf, sizeof buf, R"({"c": {"sensor.dryer_state": {"+": {"s": "stop", "lc": %ld}}}})",
                  static_cast<long>(kNow - 600));
    apply(st, buf);
    v = build_view(load(cfg), st, local_now());
    TEST_ASSERT_EQUAL(static_cast<int>(Level::Warning), static_cast<int>(v.appliances[0].level));
    TEST_ASSERT_EQUAL_STRING(("Finished " + format_hhmm(kNow - 600)).c_str(), v.appliances[0].status.c_str());
    Local later = local_now();
    later.now += 3600;
    v = build_view(load(cfg), st, later);
    TEST_ASSERT_EQUAL_STRING("Off", v.appliances[0].status.c_str());
    // A resubscribe with the same state keeps what was seen.
    std::snprintf(buf, sizeof buf, R"({"a": {"sensor.dryer_state": {"s": "stop", "lc": %ld}}})",
                  static_cast<long>(kNow - 600));
    apply(st, buf);
    v = build_view(load(cfg), st, local_now());
    TEST_ASSERT_EQUAL(static_cast<int>(Level::Warning), static_cast<int>(v.appliances[0].level));
}

void test_snapshot_prunes_and_null_attribute_clears() {
    StateStore st;
    apply(st, R"({"a": {"sensor.a": {"s": "1", "a": {"unit_of_measurement": "W"}}, "sensor.b": {"s": "2"}}})");
    apply(st, R"({"c": {"sensor.a": {"+": {"a": {"unit_of_measurement": null}}}}})");
    TEST_ASSERT_EQUAL_STRING("", st.get("sensor.a")->attr("unit_of_measurement").c_str());
    JsonDocument d;
    deserializeJson(d, R"({"a": {"sensor.a": {"s": "3"}}})");
    st.apply_event(d.as<JsonVariantConst>(), true);  // first event after a reconnect: sensor.b is gone
    TEST_ASSERT_NOT_NULL(st.get("sensor.a"));
    TEST_ASSERT_NULL(st.get("sensor.b"));
}

using Who = PinGuard::Who;

// Wrong PINs from anyone not remembered, over `seconds`, one try every `gap_ms`: how many were checked.
static int attack(PinGuard& g, uint32_t& now, int seconds, uint32_t gap_ms) {
    int checked = 0;
    for (const uint32_t end = now + seconds * 1000u; now != end && now - (end - seconds * 1000u) < seconds * 1000u;
         now += gap_ms)
        if (g.may_try(Who::Other, now)) ++checked, g.result(Who::Other, now, false);
    return checked;
}

void test_pin_guard_limits_guesses() {
    PinGuard g;
    uint32_t now = 1000;
    // An hour of guessing every 50 ms, from any number of addresses: the burst plus one per 10 s.
    const int checked = attack(g, now, 3600, 50);
    TEST_ASSERT_LESS_OR_EQUAL(PinGuard::kBurst + 3600 / 10 + 1, checked);
    // Fixed-window edges don't double it: 5 minutes from a full allowance allows at most 30 + 30.
    PinGuard h;
    uint32_t t = 5000;
    TEST_ASSERT_LESS_OR_EQUAL(PinGuard::kBurst + 31, attack(h, t, 300, 10));
}

void test_pin_guard_remembered_and_door() {
    PinGuard g;
    uint32_t now = 0xFFFF0000u;  // millis() wraps during the test
    attack(g, now, 600, 50);
    while (g.may_try(Who::Other, now)) g.result(Who::Other, now, false);  // the attacker takes what's left
    TEST_ASSERT_FALSE(g.may_try(Who::Other, now));     // a new device waits while the allowance is used up
    TEST_ASSERT_TRUE(g.may_try(Who::Remembered, now));  // a remembered device always gets in
    TEST_ASSERT_FALSE(g.may_try(Who::Door, now));       // no door until someone holds USER
    g.open_door(now);                                   // someone holds USER at the board
    // The attacker, without the code on the screen, can't spend the door's tries.
    for (int i = 0; i < 100; ++i) {
        TEST_ASSERT_FALSE(g.may_try(Who::Other, now));
        g.result(Who::Other, now, false);
    }
    int door = 0;
    for (int i = 0; i < 20; ++i)
        if (g.may_try(Who::Door, now)) ++door, g.result(Who::Door, now, false);
    TEST_ASSERT_EQUAL(PinGuard::kDoorTries, door);  // the door has its own 10 tries
    TEST_ASSERT_FALSE(g.may_try(Who::Door, now));
    g.open_door(now);                               // holding USER again shows a new code with 10 more
    TEST_ASSERT_TRUE(g.may_try(Who::Door, now));
    // The door closes after 3 minutes and stays closed, however long the board runs (tick() runs every loop).
    for (uint32_t i = 0; i < 60u * 24 * 60; ++i) g.tick(now += 60000);  // 60 days, past 2^32 ms
    TEST_ASSERT_FALSE(g.door_open(now));
    PinGuard fresh;
    fresh.open_door(now);
    for (int i = 0; i < 4; ++i) fresh.tick(now += 60000);
    TEST_ASSERT_FALSE(fresh.door_open(now));
    TEST_ASSERT_TRUE(fresh.may_try(Who::Door, now));  // a closed door's code counts as anyone else
    for (int i = 0; i < PinGuard::kBurst; ++i) fresh.result(Who::Door, now, false);
    TEST_ASSERT_FALSE(fresh.may_try(Who::Door, now));
    TEST_ASSERT_FALSE(fresh.may_try(Who::Other, now));
}

void test_missing_entities_show_dashes() {
    View v = build_view(load(), StateStore(), local_now());
    TEST_ASSERT_EQUAL_STRING("--", v.weather.temp.c_str());
    TEST_ASSERT_EQUAL_STRING("--", v.rooms[0].temp.c_str());
    TEST_ASSERT_EQUAL_STRING("--", v.appliances[0].status.c_str());
    TEST_ASSERT_EQUAL_STRING("--", v.car.battery.c_str());
    TEST_ASSERT_FALSE(v.smoker.on);
    TEST_ASSERT_EQUAL(0, v.alerts.size());
}

// ---- refreshing ------------------------------------------------------------------------------------------------

void test_fingerprints() {
    Config c = load();
    StateStore st = sample_state();
    Local l = local_now();
    View a = build_view(c, st, l);
    l.now += 60;  // only the clock moved, to the next minute
    View b = build_view(c, st, l);
    TEST_ASSERT_TRUE(fingerprint(a, Page::Home) != fingerprint(b, Page::Home));
    TEST_ASSERT_EQUAL_STRING(urgent_fingerprint(a).c_str(), urgent_fingerprint(b).c_str());  // the clock is not urgent
    // A moving finish estimate changes the page but is not urgent.
    apply(st, R"({"c": {"sensor.washer_finish": {"+": {"s": "2026-12-11T15:25:00+00:00"}}}})");
    View c2 = build_view(c, st, local_now());
    TEST_ASSERT_EQUAL_STRING(urgent_fingerprint(a).c_str(), urgent_fingerprint(c2).c_str());
    TEST_ASSERT_TRUE(fingerprint(a, Page::Home) != fingerprint(c2, Page::Home));
    // A door opening is urgent.
    apply(st, R"({"c": {"cover.garage": {"+": {"s": "open"}}}})");
    View d = build_view(c, st, local_now());
    TEST_ASSERT_TRUE(urgent_fingerprint(a) != urgent_fingerprint(d));
}

void test_decide_redraw() {
    RedrawState last;
    TEST_ASSERT_EQUAL(static_cast<int>(Reason::First), static_cast<int>(decide_redraw(last, 0, "a", "u", 300, 45)));
    last.drawn = true;
    last.at = 1000;
    last.fp = "a";
    last.urgent = "u";
    TEST_ASSERT_EQUAL(static_cast<int>(Reason::None), static_cast<int>(decide_redraw(last, 5000, "a", "u", 300, 45)));
    TEST_ASSERT_EQUAL(static_cast<int>(Reason::None), static_cast<int>(decide_redraw(last, 1100, "b", "u", 300, 45)));
    TEST_ASSERT_EQUAL(static_cast<int>(Reason::Periodic),
                      static_cast<int>(decide_redraw(last, 1300, "b", "u", 300, 45)));
    TEST_ASSERT_EQUAL(static_cast<int>(Reason::None), static_cast<int>(decide_redraw(last, 1030, "b", "v", 300, 45)));
    TEST_ASSERT_EQUAL(static_cast<int>(Reason::Urgent),
                      static_cast<int>(decide_redraw(last, 1045, "b", "v", 300, 45)));
}

// ---- helpers ---------------------------------------------------------------------------------------------------

void test_iso8601() {
    time_t t;
    TEST_ASSERT_TRUE(parse_iso8601("1970-01-01T00:00:00Z", t));
    TEST_ASSERT_EQUAL(0, t);
    TEST_ASSERT_TRUE(parse_iso8601("2026-12-11T15:20:00+00:00", t));
    TEST_ASSERT_TRUE(parse_iso8601("2026-12-12T10:20:00.123456-05:00", t));
    time_t u;
    TEST_ASSERT_TRUE(parse_iso8601("2026-12-12T15:20:00Z", u));
    TEST_ASSERT_EQUAL(u, t);
    TEST_ASSERT_TRUE(parse_iso8601("2024-02-29", t));
    TEST_ASSERT_FALSE(parse_iso8601("unknown", t));
    TEST_ASSERT_FALSE(parse_iso8601("2026-13-01T00:00:00Z", t));
    TEST_ASSERT_FALSE(parse_iso8601("2026-12-11T15:20:00 junk", t));
}

void test_versions() {
    TEST_ASSERT_TRUE(compare_versions("0.1.0", "0.2.0") < 0);
    TEST_ASSERT_TRUE(compare_versions("1.10.0", "1.9.9") > 0);
    TEST_ASSERT_TRUE(compare_versions("v1.2.3", "1.2.3") == 0);
    TEST_ASSERT_TRUE(compare_versions("1.0.0-beta.1", "1.0.0") < 0);
    TEST_ASSERT_TRUE(compare_versions("1.0.0", "1.0.0-beta.2") > 0);
}

void test_numbers_and_battery() {
    TEST_ASSERT_EQUAL_STRING("0", format_number(-0.2, 0).c_str());
    TEST_ASSERT_EQUAL_STRING("0.0", format_number(-0.04, 1).c_str());
    TEST_ASSERT_EQUAL_STRING("23.5", format_number(23.466, 1).c_str());
    TEST_ASSERT_TRUE(is_number("1e3"));
    TEST_ASSERT_FALSE(is_number("12abc"));
    TEST_ASSERT_FALSE(is_number("nan"));
    TEST_ASSERT_EQUAL(-1, battery_percent(0));
    TEST_ASSERT_EQUAL(0, battery_percent(3200));
    TEST_ASSERT_EQUAL(50, battery_percent(3800));
    TEST_ASSERT_EQUAL(100, battery_percent(4200));
    TEST_ASSERT_EQUAL_STRING("kitchen_display", slugify("Kitchen display!").c_str());
    TEST_ASSERT_EQUAL_STRING("epaper_dashboard", slugify("!!").c_str());
}

void setUp() {}
void tearDown() {}

int main(int, char**) {
    setenv("TZ", "UTC0", 1);
    tzset();
    UNITY_BEGIN();
    RUN_TEST(test_config_parses_and_lists_entities_once);
    RUN_TEST(test_config_rejects_bad_input);
    RUN_TEST(test_config_defaults);
    RUN_TEST(test_state_changes_and_removals);
    RUN_TEST(test_forecast);
    RUN_TEST(test_view_home);
    RUN_TEST(test_alerts_order_and_thresholds);
    RUN_TEST(test_appliance_finished_then_off);
    RUN_TEST(test_snapshot_prunes_and_null_attribute_clears);
    RUN_TEST(test_pin_guard_limits_guesses);
    RUN_TEST(test_pin_guard_remembered_and_door);
    RUN_TEST(test_missing_entities_show_dashes);
    RUN_TEST(test_fingerprints);
    RUN_TEST(test_decide_redraw);
    RUN_TEST(test_iso8601);
    RUN_TEST(test_versions);
    RUN_TEST(test_numbers_and_battery);
    return UNITY_END();
}
