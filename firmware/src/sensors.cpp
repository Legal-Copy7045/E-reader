#include "sensors.h"

#include <Adafruit_AHTX0.h>
#include <Arduino.h>
#include <Wire.h>

#include "board.h"
#include "dashcore.h"

namespace sensors {

static Adafruit_AHTX0 aht;
static bool aht_ok = false;
static float t_c = 0, rh = 0;
static int mv = 0;
static uint32_t last = 0;

static void read_battery() {
    digitalWrite(PIN_ADC_EN, HIGH);
    delay(80);
    uint32_t sum = 0;
    for (int i = 0; i < 16; ++i) sum += analogReadMilliVolts(PIN_BATT_ADC);
    digitalWrite(PIN_ADC_EN, LOW);
    mv = static_cast<int>(sum / 16) * BATT_DIVIDER;
    if (mv < 300) mv = 0;
}

static void read_all() {
    if (aht_ok) {
        sensors_event_t h, t;
        if (aht.getEvent(&h, &t)) {
            t_c = t.temperature;
            rh = h.relative_humidity;
        }
    }
    read_battery();
    last = millis();
}

void begin() {
    pinMode(PIN_TEMP_CTL, OUTPUT);
    digitalWrite(PIN_TEMP_CTL, HIGH);
    pinMode(PIN_ADC_EN, OUTPUT);
    digitalWrite(PIN_ADC_EN, LOW);
    analogSetPinAttenuation(PIN_BATT_ADC, ADC_11db);
    delay(20);
    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
    aht_ok = aht.begin(&Wire);
    Serial.printf("[sensors] AHT20 %s\n", aht_ok ? "found" : "not found");
    read_all();
}

void loop() {
    if (millis() - last > 60000) read_all();
}

bool has_aht() { return aht_ok; }
float temperature_c() { return t_c; }
float humidity() { return rh; }
int battery_mv() { return mv; }
int battery_pct() { return dash::battery_percent(mv); }

}  // namespace sensors
