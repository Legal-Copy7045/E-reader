// The board's own readings: AHT20 temperature and humidity, and the battery.
#pragma once

namespace sensors {
void begin();
void loop();                 // reads every 60 s
bool has_aht();
float temperature_c();
float humidity();
int battery_mv();            // 0 when no battery is connected
int battery_pct();           // -1 when no battery is connected
}
