// RockBase NM-EPD-420 pin map, from the vendor's own config.h (github.com/RockBase-lab/NM-EPD-420, MIT).
#pragma once

// E-paper (write-only SPI)
constexpr int PIN_EPD_SCK = 2, PIN_EPD_MOSI = 1, PIN_EPD_CS = 46, PIN_EPD_DC = 4, PIN_EPD_RST = 5, PIN_EPD_BUSY = 6;

// I2C: AHT20 (0x38) and the ES8311 codec (0x18)
constexpr int PIN_I2C_SDA = 39, PIN_I2C_SCL = 38;

// Buttons, pressed = LOW (external pull-ups; the firmware turns on the internal pull-ups too).
// BOOT is also the boot-mode strap: read it only after start-up.
constexpr int PIN_USER_BTN = 45, PIN_BOOT_BTN = 0;

// Battery: GPIO3 through a 2:1 divider, measured only while ADC_EN is high.
constexpr int PIN_BATT_ADC = 3, PIN_ADC_EN = 43, BATT_DIVIDER = 2;

// Power switches (HIGH = on). The dashboard uses the AHT20 only; audio and LoRa stay off.
constexpr int PIN_TEMP_CTL = 40, PIN_CODEC_EN = 44, PIN_PA_CTRL = 41, PIN_LORA_EN = 47;

#if defined(EPD_PANEL_4C)
#define EPD_PANEL_NAME "4-colour (GDEY0420F51)"
#elif defined(EPD_PANEL_3C)
#define EPD_PANEL_NAME "3-colour (GDEY042Z98)"
#elif defined(EPD_PANEL_BW)
#define EPD_PANEL_NAME "black and white (GYE042A87)"
#else
#error "Build with one of EPD_PANEL_4C, EPD_PANEL_3C or EPD_PANEL_BW (pick the PlatformIO env for your panel)"
#endif

#ifndef FW_VERSION
#define FW_VERSION "0.0.0-dev"
#endif

// Where released firmware is published (the project's own address in front of GitHub Pages, which only the release path writes).
#define UPDATE_BASE_URL "https://ereader.suspicious-goose.com/"
