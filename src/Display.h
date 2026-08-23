// Display.h
//
// LovyanGFX device definition for the Cheap Yellow Display "ESP32-2432S028R".
// Panel controller (ST7789 vs ILI9341) and a handful of polarity/orientation
// quirks vary between board batches; they are selected at compile time via
// -DCYD_PANEL_ILI9341 / -DCYD_INVERT / -DCYD_BGR / -DCYD_ROT_OFFSET (see
// platformio.ini and BoardConfig.h). Defaults target the ST7789, invert-on
// "R2 / CYD2USB" variant.
#pragma once

#ifndef LGFX_USE_V1
#define LGFX_USE_V1
#endif
#include <LovyanGFX.hpp>

#if defined(CYD_PANEL_ILI9341)
#if !defined(CYD_INVERT)
#define CYD_INVERT 0
#endif
#else
#if !defined(CYD_INVERT)
#define CYD_INVERT 1
#endif
#endif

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
