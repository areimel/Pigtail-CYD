#pragma once
#include <LovyanGFX.hpp>
#include "Geometry.h"     // struct Rect { int x,y,w,h; }
#include "UISettings.h"   // RefreshRate, RssiThreshold, DeviceCategory, labels (Task A)

namespace UISettingsScreen {

enum class Row : int8_t {
  None = -1,
  // Rows 0..5 numerically equal DeviceCategory values (mask bit = 1u << id):
  CatRouters = 0, CatWifi, CatBle, CatTrackers, CatGlasses, CatFlock,
  HideIgnored, Mute, Refresh, Rssi, WhitelistAll,
  Count // 11
};

struct State {
  uint8_t       type_filter_mask;
  bool          hide_ignored;
  bool          muted;
  RefreshRate   refresh;
  RssiThreshold rssi;
};

Rect RowRect(int id);                 // screen-space; {0,0,0,0} for invalid id
int  HitRow(uint16_t x, uint16_t y);  // row id or -1 (caller guarantees y < action bar)
// pressed_row: row currently under the finger (-1 none) -> pressed colors.
// lp_progress: 0..1 long-press progress; >0 draws the red strip on WhitelistAll.
void Draw(LGFX_Sprite& s, const State& st, int pressed_row, float lp_progress);

} // namespace UISettingsScreen
