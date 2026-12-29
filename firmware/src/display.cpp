#include "display.h"

#include <GxEPD2_GFX.h>
#include <SPI.h>
#include <U8g2_for_Adafruit_GFX.h>

#include "board.h"
#include "screens.h"

#if defined(EPD_PANEL_4C)
#include <GxEPD2_4C.h>
#include <epd4c/GxEPD2_420c_GDEY0420F51.h>
static GxEPD2_4C<GxEPD2_420c_GDEY0420F51, GxEPD2_420c_GDEY0420F51::HEIGHT> epd(
    GxEPD2_420c_GDEY0420F51(PIN_EPD_CS, PIN_EPD_DC, PIN_EPD_RST, PIN_EPD_BUSY));
#elif defined(EPD_PANEL_3C)
#include <GxEPD2_3C.h>
#include <gdey3c/GxEPD2_420c_GDEY042Z98.h>
static GxEPD2_3C<GxEPD2_420c_GDEY042Z98, GxEPD2_420c_GDEY042Z98::HEIGHT> epd(
    GxEPD2_420c_GDEY042Z98(PIN_EPD_CS, PIN_EPD_DC, PIN_EPD_RST, PIN_EPD_BUSY));
#else
#include <GxEPD2_BW.h>
#include <other/GxEPD2_420_GYE042A87.h>
static GxEPD2_BW<GxEPD2_420_GYE042A87, GxEPD2_420_GYE042A87::HEIGHT> epd(
    GxEPD2_420_GYE042A87(PIN_EPD_CS, PIN_EPD_DC, PIN_EPD_RST, PIN_EPD_BUSY));
#endif

namespace display {

#if defined(EPD_PANEL_4C)
static constexpr screens::Palette kPalette = screens::kFourColour;
#elif defined(EPD_PANEL_3C)
static constexpr screens::Palette kPalette = screens::kThreeColour;
#else
static constexpr screens::Palette kPalette = screens::kBlackWhite;
#endif

static U8G2_FOR_ADAFRUIT_GFX u8;

// ---- the drawing task -------------------------------------------------------------------------------------------

enum class Kind { Dashboard, Setup, Message };
struct Job {
    Kind kind = Kind::Message;
    dash::View view;
    dash::Page page = dash::Page::Home;
    int index = 0, count = 1;
    SetupInfo setup;
    String title, line;
};

static SemaphoreHandle_t mtx;
static TaskHandle_t task_handle;
static Job pending;
static bool has_pending = false, drawing = false;
static uint32_t last_ms = 0;

static void draw(const Job& j) {
    // A fresh init (reset pulse and the panel's registers) before every picture, as RockBase's own firmware does
    // between its screens. No hibernate() after the picture: the panel went into deep sleep and did not come back
    // on a 4-colour board (every later refresh ended in ~0.2 s with the panel never busy, and the screen kept the
    // old picture). nextPage() already powers the panel off after the refresh, which keeps the picture.
    epd.init(115200, true, 2, false);
    epd.setFullWindow();
    epd.firstPage();
    do {
        switch (j.kind) {
            case Kind::Dashboard:
                screens::dashboard(epd, u8, kPalette, j.view, j.page, j.index, j.count);
                break;
            case Kind::Setup: {
                const SetupInfo& s = j.setup;
                screens::setup(epd, u8, kPalette,
                               {s.name.c_str(), s.version.c_str(), s.panel.c_str(), s.wifi.c_str(), s.hotspot.c_str(),
                                s.hotspot_pass.c_str(), s.address.c_str(), s.door.c_str(), s.pin.c_str(), s.ha.c_str()});
                break;
            }
            case Kind::Message:
                screens::message(epd, u8, kPalette, j.title.c_str(), j.line.c_str());
                break;
        }
    } while (epd.nextPage());
}

static void task(void*) {
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        for (;;) {
            Job j;
            xSemaphoreTake(mtx, portMAX_DELAY);
            if (!has_pending) {
                drawing = false;
                xSemaphoreGive(mtx);
                break;
            }
            j = std::move(pending);
            has_pending = false;
            drawing = true;
            xSemaphoreGive(mtx);
            const uint32_t t0 = millis();
            draw(j);
            last_ms = millis();
            Serial.printf("[display] refresh took %lu ms\n", static_cast<unsigned long>(last_ms - t0));
        }
    }
}

static void submit(Job&& j) {
    xSemaphoreTake(mtx, portMAX_DELAY);
    pending = std::move(j);
    has_pending = true;
    xSemaphoreGive(mtx);
    xTaskNotifyGive(task_handle);
}

void begin() {
    mtx = xSemaphoreCreateMutex();
    SPI.begin(PIN_EPD_SCK, -1, PIN_EPD_MOSI, PIN_EPD_CS);
    epd.init(115200, true, 2, false);
#if defined(EPD_PANEL_BW)
    epd.epd2.selectFastFullUpdate(true);
#endif
    epd.setRotation(0);
    u8.begin(epd);
    xTaskCreatePinnedToCore(task, "display", 8192, nullptr, 1, &task_handle, 1);
}

void show_dashboard(const dash::View& v, dash::Page page, int index, int count) {
    Job j;
    j.kind = Kind::Dashboard;
    j.view = v;
    j.page = page;
    j.index = index;
    j.count = count;
    submit(std::move(j));
}

void show_setup(const SetupInfo& info) {
    Job j;
    j.kind = Kind::Setup;
    j.setup = info;
    submit(std::move(j));
}

void show_message(const String& title, const String& line) {
    Job j;
    j.kind = Kind::Message;
    j.title = title;
    j.line = line;
    submit(std::move(j));
}

bool busy() {
    xSemaphoreTake(mtx, portMAX_DELAY);
    const bool b = drawing || has_pending;
    xSemaphoreGive(mtx);
    return b;
}

uint32_t last_refresh_ms() { return last_ms; }

}  // namespace display
