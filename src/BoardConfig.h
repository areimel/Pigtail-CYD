// BoardConfig.h
//
// Single source of truth for the target board's pin assignments and dimensions.
// Target: Cheap Yellow Display "ESP32-2432S028R" (2.8" SPI TFT, original ESP32-WROOM).
//
// Keeping every hardware-specific constant here (rather than scattered through
// main.cpp / Display.cpp / DeviceTracker.cpp) keeps the port DRY and makes it
// straightforward to re-target another CYD variant later: change this file only.
//
// Sources: witnessmenow/ESP32-Cheap-Yellow-Display (cyd.md), Random Nerd Tutorials
// CYD pinout, mischianti ESP32-2432S028 pinout. See docs/devices/CYD-ESP32-2432S028R.md.

#pragma once

#include <cstdint>

namespace board {

// ---------------------------------------------------------------------------
// Display panel (SPI TFT) — ESP32-2432S028R
//   The board ships with EITHER an ILI9341 or an ST7789 controller depending on
//   batch. Default is the 2-USB "R2 / CYD2USB" variant (ST7789). Default
//   invert is OFF (CYD_INVERT=0) — verified correct on hardware 2026-08-23;
//   a board that shows a white/blank background instead of the splash
//   colors needs -DCYD_INVERT=1. Select the other panel with
//   -DCYD_PANEL_ILI9341. See Display.h/.cpp.
// ---------------------------------------------------------------------------
namespace tft {
constexpr int SCLK = 14;
constexpr int MOSI = 13;
constexpr int MISO = 12;
constexpr int CS   = 15;
constexpr int DC   = 2;
constexpr int RST  = -1;  // Not wired to a GPIO on this board (tied to EN/reset).
                          // NOTE: GPIO4 is the RGB LED red channel, NOT TFT reset,
                          // despite some community pinouts mislabeling it.
constexpr int BL   = 21;  // Backlight (PWM-capable for brightness).
constexpr int WIDTH  = 320; // landscape (native panel is 240x320 portrait)
constexpr int HEIGHT = 240;
constexpr uint32_t SPI_FREQ_HZ = 40000000; // 40 MHz write clock
constexpr uint8_t BL_PWM_CHANNEL = 7; // Arduino tone() uses LEDC channel 0 — no clash.
}  // namespace tft

// ---------------------------------------------------------------------------
// Touch (XPT2046 resistive) — on its OWN SPI pins, separate from the TFT bus.
//   Configured as a touch panel inside the LovyanGFX device (Display.cpp), so it
//   shares the panel's software/bus handling. Requires one-time calibration.
// ---------------------------------------------------------------------------
namespace touch {
constexpr int CLK  = 25;
constexpr int MOSI = 32;
constexpr int MISO = 39;
constexpr int CS   = 33;
constexpr int IRQ  = 36;  // input-only pin
constexpr uint32_t SPI_FREQ_HZ = 2500000; // 2.5 MHz — XPT2046 is slow

// Raw touch calibration bounds; override via -DCYD_TOUCH_X_MIN etc. at build time.
//
// Verified on hardware (2026-08-23, 2-USB CYD, rotation 1 / landscape) with
// the cyd-bringup sketch: the XPT2046's raw X channel actually runs
// TOP->BOTTOM on this panel (~560 at the top edge, ~3530 at the bottom), and
// its raw Y channel runs LEFT->RIGHT (~405 at the left edge, ~3645 at the
// right) — i.e. the two ADC channels are swapped relative to the panel's
// X/Y axes once you're in landscape. LovyanGFX's x_min/x_max/y_min/y_max
// remap raw ADC counts onto panel-space X/Y respectively (not "whichever
// channel is physically X"), so to land raw-X (top->bottom) onto mapped-Y
// and get correct up/down sense, x_min is intentionally GREATER than
// x_max here — that inversion is what flips the vertical axis. Do not
// "fix" this to x_min < x_max without re-verifying on hardware.
#if !defined(CYD_TOUCH_X_MIN)
#define CYD_TOUCH_X_MIN 3600
#endif
#if !defined(CYD_TOUCH_X_MAX)
#define CYD_TOUCH_X_MAX 480
#endif
#if !defined(CYD_TOUCH_Y_MIN)
#define CYD_TOUCH_Y_MIN 350
#endif
#if !defined(CYD_TOUCH_Y_MAX)
#define CYD_TOUCH_Y_MAX 3700
#endif
#if !defined(CYD_TOUCH_ROT)
#define CYD_TOUCH_ROT 0
#endif
constexpr uint16_t RAW_X_MIN = CYD_TOUCH_X_MIN;
constexpr uint16_t RAW_X_MAX = CYD_TOUCH_X_MAX;
constexpr uint16_t RAW_Y_MIN = CYD_TOUCH_Y_MIN;
constexpr uint16_t RAW_Y_MAX = CYD_TOUCH_Y_MAX;
constexpr uint8_t  OFFSET_ROTATION = CYD_TOUCH_ROT;
}  // namespace touch

// ---------------------------------------------------------------------------
// microSD card — VSPI bus (shared-bus considerations with touch; see docs).
// ---------------------------------------------------------------------------
namespace sd {
constexpr int CS   = 5;
constexpr int MOSI = 23;
constexpr int MISO = 19;
constexpr int SCK  = 18;
constexpr uint32_t FREQ_HZ = 20000000; // 20 MHz
}  // namespace sd

// ---------------------------------------------------------------------------
// Onboard extras.
// ---------------------------------------------------------------------------
namespace led {
// Common-anode RGB LED, ACTIVE LOW (drive pin LOW to light the channel).
constexpr int R = 4;   // shared concern: GPIO4 — see tft::RST note above
constexpr int G = 16;
constexpr int B = 17;
}  // namespace led

constexpr int LDR     = 34;  // ambient light sensor (ADC1, input-only)
constexpr int SPEAKER = 26;  // small speaker via onboard amp (drive with LEDC tone)
constexpr int BOOT_BTN = 0;  // BOOT button (also strapping pin)

// ---------------------------------------------------------------------------
// Free / exposed GPIO on the P3 / CN1 / P1 headers (for reference; very limited).
//   GPIO 22, 27 (general purpose), GPIO 35 (input-only, ADC). GPIO 21 doubles as
//   backlight. A future optional external GPS UART could live on 22/27.
// ---------------------------------------------------------------------------

}  // namespace board
