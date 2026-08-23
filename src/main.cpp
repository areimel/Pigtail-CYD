#include <Arduino.h>
#include <SPIFFS.h>

#include "BoardConfig.h"
#include "Display.h"
#include "Audio.h"
#include "DeviceTracker.h"
#include "UIGrid.h"
#include "Logo.h"
#include "Colors.h"

#define VERSION "2.0.0-cyd"

// Round-2 telemetry showed loopTask (Arduino-ESP32's default 8192 B stack)
// only ever uses ~2.2 KB (hiwater=5,992 B free). Shrink it, keeping ~2.9 KB margin.
SET_LOOP_TASK_STACK_SIZE(5120);

static DeviceTracker g_tracker;
static UIGrid g_ui(VERSION);

static const uint32_t UI_FRAME_MS = 66; // ~15 Hz; a full 320x240 sprite push can't sustain 30 Hz over SPI.

// Total time the splash should be visible (includes init work you do after drawing it)
static constexpr uint32_t SPLASH_MS = 3000;

static constexpr uint8_t BACKLIGHT = 200;

// If your nibble order is wrong (colors look "scrambled"), flip this.
// Common conventions vary; this makes it easy to correct.
static constexpr bool LOGO_HIGH_NIBBLE_FIRST = true; // even-x pixel uses high nibble

// Prefer explicit caps queries. MALLOC_CAP_DEFAULT is "whatever malloc() uses"
// and can span multiple regions; it is useful but not the whole story.
// When trk is non-null, also appends DeviceTracker's internal task stack
// high-water marks (dt_proc/dt_hop) so the periodic log line can be used to
// decide whether g_proc_stack/g_hop_stack in DeviceTracker.cpp can shrink.
static inline void PrintHeapTelemetry(const char* tag = nullptr, DeviceTracker* trk = nullptr)
{
    // 8-bit addressable heap (most general allocations land here)
    const size_t free_8   = heap_caps_get_free_size(MALLOC_CAP_8BIT);
    const size_t large_8  = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
    const size_t min_8    = heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT);

    // Internal RAM (excludes PSRAM). Good proxy for "real" headroom on non-PSRAM boards.
    const size_t free_int  = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    const size_t large_int = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
    const size_t min_int   = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);

    // DMA-capable internal RAM (critical for some peripherals / drivers / sprites depending on libs)
    const size_t free_dma  = heap_caps_get_free_size(MALLOC_CAP_DMA);
    const size_t large_dma = heap_caps_get_largest_free_block(MALLOC_CAP_DMA);
    const size_t min_dma   = heap_caps_get_minimum_free_size(MALLOC_CAP_DMA);

    // PSRAM/SPIRAM heap (0 if not present / not enabled)
    const size_t free_psram  = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    const size_t large_psram = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
    const size_t min_psram   = heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM);

    // Default heap (what malloc/new will normally use)
    const size_t free_def  = heap_caps_get_free_size(MALLOC_CAP_DEFAULT);
    const size_t large_def = heap_caps_get_largest_free_block(MALLOC_CAP_DEFAULT);
    const size_t min_def   = heap_caps_get_minimum_free_size(MALLOC_CAP_DEFAULT);

    // Stack high-water mark (words -> bytes)
    const UBaseType_t stack_words = uxTaskGetStackHighWaterMark(nullptr);
    const size_t stack_bytes = (size_t)stack_words * sizeof(StackType_t);

    if (tag && *tag) {
        Serial.printf("[%s] ", tag);
    } else {
        Serial.print("[heap] ");
    }

    // Keep it single-line to make log scanning easy.
    Serial.printf("def free=%u largest=%u min=%u | "
                  "int free=%u largest=%u min=%u | "
                  "dma free=%u largest=%u min=%u | "
                  "8bit free=%u largest=%u min=%u | "
                  "psram free=%u largest=%u min=%u | "
                  "stack_hiwater=%u bytes\n",
                  (unsigned)free_def,  (unsigned)large_def,  (unsigned)min_def,
                  (unsigned)free_int,  (unsigned)large_int,  (unsigned)min_int,
                  (unsigned)free_dma,  (unsigned)large_dma,  (unsigned)min_dma,
                  (unsigned)free_8,    (unsigned)large_8,    (unsigned)min_8,
                  (unsigned)free_psram,(unsigned)large_psram,(unsigned)min_psram,
                  (unsigned)stack_bytes);

    if (trk) {
        size_t proc_hiwater = 0, hop_hiwater = 0;
        if (DeviceTracker::taskStackHighWater(proc_hiwater, hop_hiwater)) {
            Serial.printf("[%s] dt_proc stack_hiwater=%u bytes | dt_hop stack_hiwater=%u bytes\n",
                          (tag && *tag) ? tag : "heap",
                          (unsigned)proc_hiwater, (unsigned)hop_hiwater);
        }
    }
}

// Call this from loop() to throttle printing.
static inline void PrintHeapTelemetryEvery(uint32_t intervalMs, const char* tag = nullptr, DeviceTracker* trk = nullptr)
{
    static uint32_t last = 0;
    const uint32_t now = millis();
    if ((uint32_t)(now - last) >= intervalMs) {
        last = now;
        PrintHeapTelemetry(tag, trk);
    }
}

// RGB LED is common-anode / active-low: park it off (HIGH) so it doesn't glow.
// SD CS is parked HIGH (deselected) too — no SD card is attached this session
// (SD bring-up is Phase 5), but leaving CS floating/low can upset the bus.
static void initBoardGpio()
{
    pinMode(board::led::R, OUTPUT);
    pinMode(board::led::G, OUTPUT);
    pinMode(board::led::B, OUTPUT);
    digitalWrite(board::led::R, HIGH);
    digitalWrite(board::led::G, HIGH);
    digitalWrite(board::led::B, HIGH);

    pinMode(board::sd::CS, OUTPUT);
    digitalWrite(board::sd::CS, HIGH);
}

static inline uint8_t logoPixelIndex32x32(int x, int y)
{
    // packed: 2 pixels per byte
    const int bytesPerRow = 32 / 2; // 16
    const int idx = y * bytesPerRow + (x >> 1);
    const uint8_t b = Logo::PigtailLogo[idx];

    if (LOGO_HIGH_NIBBLE_FIRST) {
        // x even => high nibble, x odd => low nibble
        return (x & 1) ? (uint8_t)(b & 0x0F) : (uint8_t)((b >> 4) & 0x0F);
    } else {
        // x even => low nibble, x odd => high nibble
        return (x & 1) ? (uint8_t)((b >> 4) & 0x0F) : (uint8_t)(b & 0x0F);
    }
}

static void drawSplashScreen()
{
    const int W = lcd.width();   // 320 (rotation 1)
    const int H = lcd.height();  // 240

    // Logo: 32x32 -> 4x => 128x128
    constexpr int logoSrcW = 32;
    constexpr int logoSrcH = 32;
    constexpr int scale    = 4;
    constexpr int logoW    = logoSrcW * scale; // 128
    constexpr int logoH    = logoSrcH * scale; // 128

    const int x0 = (W - logoW) / 2;      // (320-128)/2 = 96
    const int y0 = (H - logoH) / 2 - 8;  // (240-128)/2 - 8 = 48

    lcd.startWrite();
    lcd.fillScreen(Colors::Pico8Colors[C_BLACK].raw);

    // Draw logo as scaled blocks (fast enough at boot, and simplest).
    for (int y = 0; y < logoSrcH; ++y) {
        for (int x = 0; x < logoSrcW; ++x) {
            const uint8_t pi = logoPixelIndex32x32(x, y);
            const lgfx::rgb565_t c = Colors::C64Colors[pi]; // your palette is RGB565 values
            lcd.fillRect(x0 + x * scale, y0 + y * scale, scale, scale, c);
        }
    }

    // Footer text
    lcd.setTextSize(1);
    lcd.setTextColor(Colors::Pico8Colors[C_WHITE].raw, Colors::Pico8Colors[C_BLACK].raw);

    const char* right = "benbaker76";

    const int footerY = H - 10; // gives a bit of breathing room

    // Left: version
    lcd.setCursor(0, footerY);
    lcd.print(VERSION);

    // Right: author (right-justified)
    const int rightW = lcd.textWidth(right);
    lcd.setCursor(W - rightW, footerY);
    lcd.print(right);

    lcd.endWrite();
}

void setup() {
  Serial.begin(115200);
  delay(100);

  initBoardGpio();

  if (!lcd.init()) {
    Serial.println("[lcd] init failed");
  }
  lcd.setRotation(1);
  lcd.setColorDepth(16);
  lcd.setBrightness(BACKLIGHT);

  const uint32_t t0 = millis();

  // Draw splash immediately
  drawSplashScreen();

  if (!SPIFFS.begin(true)) {
    Serial.println("[fs] SPIFFS mount failed");
  }

  // UI sprite must be allocated before Wi-Fi/BLE init grabs the rest of the heap.
  g_ui.begin(&g_tracker);
  PrintHeapTelemetry("post-ui");

  // audio::playStartupSound() lazily spins up Arduino-ESP32's tone task the
  // first time it's called (~14 KB task stack + a queue), so it must run
  // AFTER the UI sprite is allocated, not before — otherwise it competes
  // with the sprite for the same contiguous heap. It's non-blocking (see
  // Audio.h), so it plays in the background while g_tracker.begin() and the
  // splash hold below run; the splash hold still covers its ~330 ms runtime.
  audio::playStartupSound();

  if (!g_tracker.begin()) {
    Serial.println("DeviceTracker.begin failed");
  }
  PrintHeapTelemetry("post-tracker");

  const uint32_t elapsed = millis() - t0;
  if (elapsed < SPLASH_MS) {
      delay(SPLASH_MS - elapsed);
  }
}

void loop() {
  const uint32_t now_ms = millis();

  g_ui.handleTouch(now_ms);

  static uint32_t last_ms = 0;
  if (now_ms - last_ms >= UI_FRAME_MS) {
    last_ms = now_ms;
    g_ui.update();
  }

#ifdef PIGTAIL_HEAP_TELEMETRY
  PrintHeapTelemetryEvery(10000, "main", &g_tracker);
#endif

  delay(1);
}
