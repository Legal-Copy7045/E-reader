// What each screen looks like, drawn on any Adafruit GFX surface: the e-paper panel on the board, or an image on a
// computer (tools/preview). Colours come from the panel's palette, so one layout serves all three panels.
#pragma once

#include <Adafruit_GFX.h>
#include <U8g2_for_Adafruit_GFX.h>

#include <string>

#include "dashcore.h"

namespace screens {

// GxEPD2's colour values (RGB565), so the panel drivers take them as they are.
constexpr uint16_t BLACK = 0x0000, WHITE = 0xFFFF, RED = 0xF800, YELLOW = 0xFFE0;

struct Palette {
    uint16_t alert, warn, accent, alert_text, warn_text;
    bool warn_outline;  // no yellow ink: a warning gets an outline instead of a yellow patch
    bool yellow_sun;
};

constexpr Palette kFourColour{RED, YELLOW, RED, WHITE, BLACK, false, true};
constexpr Palette kThreeColour{RED, WHITE, RED, WHITE, RED, true, false};
constexpr Palette kBlackWhite{BLACK, WHITE, BLACK, WHITE, BLACK, true, false};

struct SetupText {
    std::string name, version, panel, wifi, hotspot, hotspot_pass, address, door, pin, ha;
};

void dashboard(Adafruit_GFX& g, U8G2_FOR_ADAFRUIT_GFX& u8, const Palette& p, const dash::View& v, dash::Page page,
               int index, int count);
void setup(Adafruit_GFX& g, U8G2_FOR_ADAFRUIT_GFX& u8, const Palette& p, const SetupText& s);
void message(Adafruit_GFX& g, U8G2_FOR_ADAFRUIT_GFX& u8, const Palette& p, const std::string& title,
             const std::string& line);

}  // namespace screens
