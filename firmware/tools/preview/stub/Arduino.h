// Just enough of the Arduino API for Adafruit GFX and U8g2_for_Adafruit_GFX to build on a computer (preview only).
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include "Print.h"
#ifndef PROGMEM
#define PROGMEM
#endif
#define pgm_read_byte_near(a) (*(const uint8_t*)(a))
typedef bool boolean;
inline float radians(float d) { return d * 0.0174532925f; }
class __FlashStringHelper;
class String {
public:
    const char* c_str() const { return ""; }
    unsigned length() const { return 0; }
};
