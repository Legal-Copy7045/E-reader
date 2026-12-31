// The dashboard's logic, independent of the board: the dashboard file, the Home Assistant state it reads, the
// view each page shows, when to refresh the screen, and small helpers (numbers, times, versions, battery).
// Everything here builds and is tested on a computer (pio test -e native); the board code only draws a View and
// moves data in and out.
#pragma once

#include <ArduinoJson.h>

#include <cstdint>
#include <ctime>
#include <map>
#include <string>
#include <vector>

namespace dash {

// ---- the dashboard file (dashboard.json, uploaded on the device's settings page) --------------------------------

enum class Level : uint8_t { Normal = 0, Warning = 1, Alert = 2 };

struct Room {
    std::string name, temperature, humidity, co2;
};

struct Appliance {
    std::string name, running, finish, progress;
    std::vector<std::string> running_states{"on", "run", "running"};
};

struct Labelled {
    std::string label, entity;
    int decimals = -1;  // -1: as Home Assistant sends it
};

struct Condition {
    std::string label, entity;
    std::vector<std::string> when;  // states that make it true
    bool has_above = false, has_below = false;
    double above = 0, below = 0;
    Level level = Level::Alert;
};

struct Car {
    std::string name, battery, range, charging;
    std::vector<Labelled> details;
    std::vector<Condition> notices;
    double low_battery = 20;
};

struct Probe {
    std::string label, temp, target;
};

struct Smoker {
    std::string name, pit, pit_target;
    std::vector<Probe> probes;
};

struct Config {
    std::string title = "Home";
    std::string weather;
    std::string temperature_unit = "\xC2\xB0" "C";  // the board's own sensor is shown in this unit
    std::string board_sensor_name;                  // "" = don't show the board's own reading as a room
    std::vector<Room> rooms;
    std::vector<Appliance> appliances;
    bool has_car = false;
    Car car;
    std::vector<Labelled> energy;
    std::vector<Condition> alerts;
    bool has_smoker = false;
    Smoker smoker;
    double co2_warning = 1000, co2_alert = 1500;
    uint32_t refresh_minutes = 30;
    uint32_t min_gap_seconds = 45;
    uint32_t finished_hold_minutes = 60;

    std::vector<std::string> entity_ids() const;  // every entity the dashboard reads, each once
};

constexpr size_t kMaxEntities = 64;
constexpr size_t kMaxRooms = 4, kMaxAppliances = 4, kMaxEnergy = 8, kMaxAlerts = 16, kMaxProbes = 6, kMaxDetails = 6;

// Parses and checks a dashboard file. On failure returns false and a one-line reason in `err`.
bool parse_config(const char* json, size_t len, Config& out, std::string& err);

// ---- Home Assistant state ----------------------------------------------------------------------------------------

struct EntityState {
    std::string state;
    double last_changed = 0;                      // UNIX seconds
    std::string previous_state;                   // state before the last change this device saw, "" if none
    std::map<std::string, std::string> attrs;     // scalar attributes only
    std::string attr(const char* k) const;
};

struct ForecastDay {
    time_t day = 0;
    std::string condition;
    bool has_high = false, has_low = false, has_rain = false;
    double high = 0, low = 0, rain = 0;
};

class StateStore {
public:
    // A subscribe_entities event body ({"a": ...} additions, {"c": ...} changes, {"r": [...]} removals).
    // snapshot: the event is the first after (re)subscribing, so entities it doesn't name are dropped.
    void apply_event(JsonVariantConst event, bool snapshot = false);
    // A weather.get_forecasts response ({"<entity>": {"forecast": [...]}}).
    void apply_forecast(const std::string& weather_entity, JsonVariantConst response);
    const EntityState* get(const std::string& id) const;
    const std::vector<ForecastDay>& forecast() const { return forecast_; }
    size_t size() const { return states_.size(); }
    void clear() { states_.clear(); forecast_.clear(); }
    uint32_t generation() const { return generation_; }  // changes whenever anything is applied

private:
    static void merge_attrs(EntityState& st, JsonObjectConst attrs);
    std::map<std::string, EntityState> states_;
    std::vector<ForecastDay> forecast_;
    uint32_t generation_ = 0;
};

// ---- the view: what each page shows, already formatted ----------------------------------------------------------

struct WeatherView {
    bool present = false;
    std::string temp, condition_key, condition, humidity;
    std::string today, tomorrow;  // "High 9° Low 2° Rain 40%"
};

struct RoomRow {
    std::string name, temp, humidity, co2;
    Level co2_level = Level::Normal;
};

struct ApplianceRow {
    std::string name, status;
    Level level = Level::Normal;
    int progress = -1;  // 0..100 while running, -1 otherwise
};

struct Pair {
    std::string label, value;
};

struct Note {
    std::string text;
    Level level = Level::Alert;
};

struct CarView {
    bool present = false;
    std::string name, battery, range;
    int battery_pct = -1;
    bool charging = false;
    Level level = Level::Normal;
    std::vector<Pair> details;
    std::vector<Note> notices;
};

struct ProbeRow {
    std::string label, temp, target;
    int pct = -1;
    bool ready = false;
};

struct SmokerView {
    bool present = false, on = false;
    std::string name, pit, pit_target;
    std::vector<ProbeRow> probes;
};

struct Local {
    time_t now = 0;
    bool has_board = false;
    float board_c = 0, board_rh = 0;
    int battery_pct = -1;  // -1: no battery
    bool online = false;
    bool update_available = false;
};

struct View {
    std::string title, date, time;
    WeatherView weather;
    std::vector<RoomRow> rooms;
    std::vector<ApplianceRow> appliances;
    CarView car;
    std::vector<Pair> energy;
    std::vector<Note> alerts;  // active only; empty = all clear
    SmokerView smoker;
    int battery_pct = -1;
    bool online = false, update_available = false;
};

enum class Page : uint8_t { Home = 0, Energy = 1, Smoker = 2 };

View build_view(const Config& cfg, const StateStore& st, const Local& local);
std::vector<Page> pages(const Config& cfg);

// What a page would show: a change means the screen is out of date. The header's clock is included, so its minute
// change is an ordinary change (the refresh_minutes setting sets how stale it may get).
std::string fingerprint(const View& v, Page p);
// What must reach the screen soon: active alerts, appliance status and car notices.
std::string urgent_fingerprint(const View& v);

// ---- when to refresh ---------------------------------------------------------------------------------------------

enum class Reason : uint8_t { None, First, Urgent, Periodic };

struct RedrawState {
    bool drawn = false;
    uint32_t at = 0;  // seconds (monotonic)
    std::string fp, urgent;
};

// interval_s: an ordinary change waits until this long after the last refresh.
// min_gap_s: even an urgent change waits this long (a colour panel takes ~30 s per refresh).
Reason decide_redraw(const RedrawState& last, uint32_t now_s, const std::string& fp, const std::string& urgent,
                     uint32_t interval_s, uint32_t min_gap_s);

// ---- helpers -----------------------------------------------------------------------------------------------------

bool is_number(const std::string& s, double* out = nullptr);
bool is_unavailable(const std::string& s);  // "", unknown, unavailable
std::string format_number(double v, int decimals);
std::string format_value(const EntityState* e, int decimals = -1, bool with_unit = true);
bool parse_iso8601(const std::string& s, time_t& out);
std::string format_hhmm(time_t t);
std::string condition_text(const std::string& key);
int compare_versions(const std::string& a, const std::string& b);  // <0, 0, >0; pre-releases sort before releases
int battery_percent(int millivolts);                                // -1 when no battery is connected
std::string slugify(const std::string& s);

// The settings page's wrong-PIN limit. A device that has entered the right PIN is remembered (by a random cookie
// the page sets, kept across restarts) and is never limited; it still needs the PIN on every request. Every other
// request shares one allowance: 30 wrong PINs, refilled at one every 10 seconds, so no number of network addresses
// buys extra guesses (at most 30 + 6 a minute, about 10^8 / 2 / 8640 = 16 years on average for an 8-digit PIN).
// Holding USER (the setup screen) opens a door for 3 minutes: the screen shows an address with a fresh one-time door
// code, and requests carrying that code get 10 tries of their own that nobody else can spend, so a new device can
// always be signed in by someone at the board, even while someone else uses up the allowance. Times are millis():
// only unsigned differences are used, and tick() runs every loop, so wrap-around can't revive a closed door.
class PinGuard {
public:
    enum class Who { Remembered, Door, Other };  // Door: the request carries the door code shown on the screen
    bool may_try(Who who, uint32_t now);              // false: refuse the request (429)
    void result(Who who, uint32_t now, bool right);   // after a request that carried a PIN
    void open_door(uint32_t now);                     // the setup screen is showing a new door code
    bool door_open(uint32_t now);
    void tick(uint32_t now);

    static constexpr int kBurst = 30, kDoorTries = 10;
    static constexpr uint32_t kRefillMs = 10000, kDoorMs = 180000;

private:
    void refill(uint32_t now);
    bool started_ = false;
    int tokens_ = kBurst;
    uint32_t last_ = 0;
    bool door_ = false;
    uint32_t door_start_ = 0;
    int door_tries_ = 0;
};

}  // namespace dash
