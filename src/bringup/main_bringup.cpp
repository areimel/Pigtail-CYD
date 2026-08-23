// src/bringup/main_bringup.cpp
//
// Minimal display + touch bring-up sketch for the CYD panel/touch lottery.
// Built standalone via `pio run -e cyd-bringup` (Display.cpp + this file
// only — the rest of src/ is excluded). Flash this FIRST to confirm panel
// polarity/color-order/rotation and touch axis mapping before the full
// firmware (which depends on sibling workstreams) is buildable.
//
// See the "Fix table" in the WS-A brief / BoardConfig.h comments for what to
// flip (-DCYD_INVERT, -DCYD_BGR, -DCYD_ROT_OFFSET, -DCYD_PANEL_ILI9341,
// -DCYD_TOUCH_* / -DCYD_TOUCH_ROT) based on what you see on hardware.

#include <Arduino.h>

#include "BoardConfig.h"
#include "Display.h"
#include "Colors.h"
#include "Logo.h"

// No local VERSION here: CI greps `#define VERSION "x.y.z"` only from src/main.cpp, so this
// bring-up sketch (built by a separate [env:cyd-bringup], never released) just labels itself
// "bring-up" instead of duplicating (and risking drifting from) main.cpp's version string.

static constexpr bool LOGO_HIGH_NIBBLE_FIRST = true;
static constexpr uint8_t BACKLIGHT = 200;

static inline uint8_t logoPixelIndex32x32(int x, int y)
{
    const int bytesPerRow = 32 / 2; // 16
    const int idx = y * bytesPerRow + (x >> 1);
    const uint8_t b = Logo::PigtailLogo[idx];

    if (LOGO_HIGH_NIBBLE_FIRST) {
        return (x & 1) ? (uint8_t)(b & 0x0F) : (uint8_t)((b >> 4) & 0x0F);
    } else {
        return (x & 1) ? (uint8_t)((b >> 4) & 0x0F) : (uint8_t)(b & 0x0F);
    }
}

static void drawLogo(int x0, int y0, int scale)
{
    for (int y = 0; y < 32; ++y) {
        for (int x = 0; x < 32; ++x) {
            const uint8_t pi = logoPixelIndex32x32(x, y);
            const lgfx::rgb565_t c = Colors::C64Colors[pi];
            lcd.fillRect(x0 + x * scale, y0 + y * scale, scale, scale, c);
        }
    }
}

static void drawCornerSquares()
{
    constexpr int SZ = 24;
    const int W = lcd.width();
    const int H = lcd.height();

    struct Corner { int x, y; lgfx::rgb565_t color; char label; };
    const Corner corners[4] = {
        { 0,        0,        lgfx::rgb565_t(255, 0,   0),   'R' }, // top-left, red
        { W - SZ,   0,        lgfx::rgb565_t(0,   255, 0),   'G' }, // top-right, green
        { 0,        H - SZ,   lgfx::rgb565_t(0,   0,   255), 'B' }, // bottom-left, blue
        { W - SZ,   H - SZ,   lgfx::rgb565_t(255, 255, 255), 'W' }, // bottom-right, white
    };

    for (const auto& c : corners) {
        lcd.fillRect(c.x, c.y, SZ, SZ, c.color);
        lcd.setTextColor(Colors::Pico8Colors[C_BLACK].raw);
        lcd.setCursor(c.x + SZ / 2 - 3, c.y + SZ / 2 - 4);
        lcd.print(c.label);
    }
}

static void drawTouchDot(int16_t x, int16_t y)
{
    constexpr int R = 5;
    lcd.fillCircle(x, y, R, Colors::Pico8Colors[C_RED].raw);
}

void setup()
{
    Serial.begin(115200);
    delay(200);

    if (!lcd.init()) {
        Serial.println("[lcd] init failed");
    }
    lcd.setRotation(1);
    lcd.setColorDepth(16);
    lcd.setBrightness(BACKLIGHT);

    lcd.startWrite();
    lcd.fillScreen(Colors::Pico8Colors[C_BLACK].raw);

    // Logo: 32x32 -> 3x => 96x96, centered.
    constexpr int scale = 3;
    constexpr int logoW = 32 * scale;
    constexpr int logoH = 32 * scale;
    const int x0 = (lcd.width() - logoW) / 2;
    const int y0 = (lcd.height() - logoH) / 2 - 10;
    drawLogo(x0, y0, scale);

    drawCornerSquares();

    lcd.setTextSize(1);
    lcd.setTextColor(Colors::Pico8Colors[C_WHITE].raw, Colors::Pico8Colors[C_BLACK].raw);
    lcd.setTextDatum(textdatum_t::middle_center);
    lcd.drawString("Pigtail CYD bring-up", lcd.width() / 2, lcd.height() - 24);
    lcd.drawString("(bring-up)", lcd.width() / 2, lcd.height() - 12);
    lcd.setTextDatum(textdatum_t::top_left);

    lcd.endWrite();

    Serial.println("[bringup] display init complete");
    Serial.printf("[bringup] panel=%s invert=%d bgr=%d rot_offset=%d\n",
#if defined(CYD_PANEL_ILI9341)
                  "ILI9341",
#else
                  "ST7789",
#endif
                  (int)CYD_INVERT, (int)CYD_BGR, (int)CYD_ROT_OFFSET);
}

void loop()
{
    int16_t x = 0, y = 0;
    if (display::readTouch(x, y)) {
        drawTouchDot(x, y);
        Serial.printf("[touch] mapped=(%d,%d)\n", x, y);
    }

    static uint32_t last_alive_ms = 0;
    const uint32_t now = millis();
    if (now - last_alive_ms >= 2000) {
        last_alive_ms = now;
        Serial.printf("alive heap_free=%u\n", (unsigned)esp_get_free_heap_size());
    }

    delay(10);
}
