// Display.cpp
#include "Display.h"

#include "BoardConfig.h"

LGFX lcd;

LGFX::LGFX()
{
  {
    auto cfg = _bus.config();
    cfg.spi_host = HSPI_HOST;
    cfg.spi_mode = 0;
    cfg.freq_write = board::tft::SPI_FREQ_HZ; // 40 MHz
    cfg.freq_read = 16000000;
    cfg.spi_3wire = true;
    cfg.use_lock = true;
    cfg.dma_channel = SPI_DMA_CH_AUTO;
    cfg.pin_sclk = board::tft::SCLK;
    cfg.pin_mosi = board::tft::MOSI;
    cfg.pin_miso = board::tft::MISO;
    cfg.pin_dc = board::tft::DC;
    _bus.config(cfg);
    _panel.setBus(&_bus);
  }

  {
    auto cfg = _panel.config();
    cfg.pin_cs = board::tft::CS;
    cfg.pin_rst = board::tft::RST;
    cfg.pin_busy = -1;
    cfg.memory_width = 240;
    cfg.memory_height = 320;
    cfg.panel_width = 240;
    cfg.panel_height = 320;
    cfg.offset_x = 0;
    cfg.offset_y = 0;
    cfg.offset_rotation = CYD_ROT_OFFSET;
    cfg.readable = false;
    cfg.invert = CYD_INVERT;
    // rgb_order=true ("RGB") is what fixes a physically BGR-wired panel —
    // see the CYD_BGR naming note in Display.h.
    cfg.rgb_order = CYD_BGR;
    cfg.dlen_16bit = false;
    cfg.bus_shared = false;
    _panel.config(cfg);
  }

  {
    auto cfg = _light.config();
    cfg.pin_bl = board::tft::BL;
    cfg.freq = 12000;
    cfg.pwm_channel = board::tft::BL_PWM_CHANNEL;
    cfg.invert = false;
    _light.config(cfg);
    _panel.setLight(&_light);
  }

  {
    auto cfg = _touch.config();
    cfg.spi_host = VSPI_HOST;
    cfg.freq = board::touch::SPI_FREQ_HZ; // 2.5 MHz
    cfg.pin_sclk = board::touch::CLK;
    cfg.pin_mosi = board::touch::MOSI;
    cfg.pin_miso = board::touch::MISO;
    cfg.pin_cs = board::touch::CS;
    cfg.pin_int = board::touch::IRQ;
    cfg.x_min = board::touch::RAW_X_MIN;
    cfg.x_max = board::touch::RAW_X_MAX;
    cfg.y_min = board::touch::RAW_Y_MIN;
    cfg.y_max = board::touch::RAW_Y_MAX;
    cfg.offset_rotation = board::touch::OFFSET_ROTATION;
    cfg.bus_shared = false;
    _touch.config(cfg);
    _panel.setTouch(&_touch);
  }

  setPanel(&_panel);
}

namespace display {

bool readTouch(int16_t& x, int16_t& y)
{
  lgfx::touch_point_t tp;
  const uint_fast8_t count = lcd.getTouch(&tp, 1);
#if defined(CYD_TOUCH_DEBUG)
  {
    // NOTE: raw and mapped are two separate ADC samples (getTouchRaw() is a
    // fresh read, not a cached value from the getTouch() call above), so on
    // a fast-moving finger they can disagree slightly. Fine for calibration
    // debug; not a source of truth for exact per-sample correlation.
    lgfx::touch_point_t raw;
    const uint_fast8_t rawCount = lcd.getTouchRaw(&raw, 1);
    if (rawCount) {
      Serial.printf("[touch] raw=(%d,%d) mapped=(%d,%d)\n", raw.x, raw.y, tp.x, tp.y);
    }
  }
#endif
  if (count == 0) {
    return false;
  }
  x = tp.x;
  y = tp.y;
  return true;
}

}  // namespace display
