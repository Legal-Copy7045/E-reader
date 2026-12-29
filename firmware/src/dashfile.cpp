#include "dashfile.h"

#include <LittleFS.h>

namespace dashfile {

static const char* kPath = "/dashboard.json";
static constexpr size_t kMax = 16 * 1024;

// LittleFS looks for a partition named "spiffs" unless told otherwise; the partition table names it "littlefs".
bool begin() { return LittleFS.begin(true, "/littlefs", 10, "littlefs"); }

String read() {
    File f = LittleFS.open(kPath, "r");
    if (!f) return "";
    String s = f.readString();
    f.close();
    return s;
}

bool load(dash::Config& out, String& err) {
    String s = read();
    if (s.isEmpty()) {
        err = "No dashboard file yet";
        return false;
    }
    std::string e;
    if (!dash::parse_config(s.c_str(), s.length(), out, e)) {
        err = e.c_str();
        return false;
    }
    return true;
}

bool save(const String& json, dash::Config& out, String& err) {
    if (json.length() > kMax) {
        err = "The file is larger than 16 KB";
        return false;
    }
    std::string e;
    dash::Config c;
    if (!dash::parse_config(json.c_str(), json.length(), c, e)) {
        err = e.c_str();
        return false;
    }
    File f = LittleFS.open("/dashboard.tmp", "w");
    if (!f || f.print(json) != json.length()) {
        if (f) f.close();
        LittleFS.remove("/dashboard.tmp");
        err = "Couldn't write the file";
        return false;
    }
    f.close();
    // LittleFS replaces the old file in one step, so a power cut leaves either the old file or the new one; if it
    // fails, the old file stays.
    if (!LittleFS.rename("/dashboard.tmp", kPath)) {
        LittleFS.remove("/dashboard.tmp");
        err = "Couldn't save the file";
        return false;
    }
    out = std::move(c);
    return true;
}

}  // namespace dashfile
