// Display.h
//
// LovyanGFX device definition for the Cheap Yellow Display "ESP32-2432S028R".
// Panel controller (ST7789 vs ILI9341) and a handful of polarity/orientation
// quirks vary between board batches; they are selected at compile time via
// -DCYD_PANEL_ILI9341 / -DCYD_INVERT / -DCYD_BGR / -DCYD_ROT_OFFSET (see
// platformio.ini and BoardConfig.h). Defaults (CYD_INVERT=0, ST7789) were
// verified on the user's 2-USB "R2 / CYD2USB" board on 2026-08-23 via the
// cyd-bringup sketch. If your board shows a white/blank background instead
// of the splash colors, build with -DCYD_INVERT=1.
#pragma once

#ifndef LGFX_USE_V1
#define LGFX_USE_V1
#endif
#include <LovyanGFX.hpp>

// Both panel variants default to invert-off: verified on hardware for
// ST7789 (2026-08-23, 2-USB CYD) — a board that shows a white/blank
// background instead of the splash colors needs -DCYD_INVERT=1.
#if !defined(CYD_INVERT)
#define CYD_INVERT 0
#endif

// LovyanGFX's rgb_order=true means "panel wants RGB byte order", which on
// this hardware compensates for a physically BGR-wired panel — i.e.
// -DCYD_BGR=1 sets rgb_order=true. Named CYD_BGR (not CYD_RGB_ORDER) to
// match the community fix-table language ("red/blue swapped -> CYD_BGR=1").
#if !defined(CYD_BGR)
#define CYD_BGR 0
#endif

#if !defined(CYD_ROT_OFFSET)
#define CYD_ROT_OFFSET 0
#endif

class LGFX : public lgfx::LGFX_Device
{
public:
  LGFX();

private:
#if defined(CYD_PANEL_ILI9341)
  lgfx::Panel_ILI9341 _panel;
#else
  lgfx::Panel_ST7789 _panel;
#endif
  lgfx::Bus_SPI _bus;
  lgfx::Light_PWM _light;
  lgfx::Touch_XPT2046 _touch;
};

extern LGFX lcd;

namespace display {
// Reads the current touch point (panel-space, calibrated). Returns false if
// no touch is active. This is the only seam other modules should use —
// never call lcd.getTouch() directly, so the calibration/debug logic stays
// in one place.
bool readTouch(int16_t& x, int16_t& y);
}  // namespace display
