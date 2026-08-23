// UIGrid.h
#pragma once

#include <cstdint>

#include <LovyanGFX.hpp>

#include "BoardConfig.h"
#include "DeviceTracker.h"
#include "Geometry.h"
#include "Icons.h"
#include "Icon.h"

class UIGrid
{
public:
  UIGrid(const std::string &version);
  ~UIGrid();

  void begin(DeviceTracker* tracker);
  void update();
  void handleTouch(uint32_t now_ms);

private:
  enum class Screen : uint8_t { Grid, Detail };

  enum class GridIconMode : uint8_t
  {
    RetroAvatar = 0,
    RetroAvatarWithMac = 1,
    LargeIconWithMac = 2,
  };

  // Bottom action bar buttons, left to right.
  enum class BarButton : int8_t { None = -1, Mode = 0, Watch, Ignore, Mute, Reset, PagePrev, PageNext, Count };

  enum class HitKind : uint8_t { None, Bar, Tile, Content };

  struct Hit
  {
    HitKind kind = HitKind::None;
    int8_t  id   = -1; // BarButton for Bar, grid slot for Tile; unused for Content/None

    bool operator==(const Hit& o) const { return kind == o.kind && id == o.id; }
    bool operator!=(const Hit& o) const { return !(*this == o); }
  };

  struct TouchState
  {
    bool     down          = false; // debounced pressed state
    bool     raw_down      = false; // most recent raw sample from display::readTouch
    uint32_t raw_change_ms = 0;     // millis() timestamp of the last raw edge
    uint32_t down_ms       = 0;     // millis() timestamp the debounced press started
    uint16_t x = 0, y = 0;          // last known panel-space touch position

    Hit    held;                  // hit-test result captured at press time
    int8_t held_button = -1;      // BarButton currently accumulating a long-press, else -1
    bool   long_fired   = false;  // long-press action already fired for the current press
  };

private:
  // Grid: 9 cols x 6 rows of 32px tiles, above a 320x32 bottom action bar.
  static constexpr int COLS  = 9;
  static constexpr int ROWS  = 6;
  static constexpr int SLOTS = COLS * ROWS;   // 54
  static constexpr int TILE  = 32;

  static constexpr int GRID_W  = COLS * TILE; // 288
  static constexpr int GRID_H  = ROWS * TILE; // 192
  static constexpr int GRID_X0 = 16;
  static constexpr int GRID_Y0 = 12;

  static constexpr int BAR_H      = 32;
  static constexpr int BAR_Y      = board::tft::HEIGHT - BAR_H; // 208
  static constexpr int CONTENT_H  = board::tft::HEIGHT - BAR_H; // 208 (area above the bar)
  static constexpr int BAR_BTN_W  = 48; // Mode / Watch / Ignore / Mute / Reset
  static constexpr int BAR_PAGE_W = 40; // < / >

  static constexpr uint32_t TOUCH_DEBOUNCE_MS  = 30;
  static constexpr uint16_t TOUCH_MOVE_PX      = 16;
  static constexpr uint32_t LONG_PRESS_MS      = 2000;
  static constexpr int      LOADING_HIDE_COUNT = 27;

  // UI timing (ms)
  static constexpr uint32_t UI_FRAME_MS     = 66;  // ~15 Hz frame budget (320x240 SPI push)
  static constexpr uint32_t LOADING_ANIM_MS = 120; // loading spinner frame time

  // Sprite
  void createSprite();
  void destroySprite();
  void pushFrame();

  // Drawing
  void drawHeader();
  void drawGrid();
  void drawDetail();
  void drawTile(int slot, int x, int y);
  void drawActionBar();
  void playSound(int frequency, int duration);
  void playConfirmTones();

  // Overlays (grid mode)
  void drawLoadingIndicatorIfNeeded(int start_x, int start_y, int gridW);

  // Icon rendering
  void renderGridIconToSprite(int dstX, int dstY, const EntityView& e);
  void renderDetailAvatar48(int dstX, int dstY, uint32_t id);
  void renderIcon1bit8(int dstX, int dstY, const uint8_t* iconData, uint8_t picoColorIndex, bool transparent);
  void renderIcon1bit16(int dstX, int dstY, const uint8_t* iconData, uint8_t picoColorIndex, bool transparent);

  // Selection / navigation
  void setSelectionSlot(int slot);
  void syncSelectionToId();
  void lockDetailToSelection();
  EntityView* getGridEntity();
  EntityView* getDetailEntity();
  EntityView* getSelectedEntity();
  void cycleGridIconMode();

  void openDetail();
  void closeDetail();

  int  maxOffset() const; // row-aligned max scroll offset for the current _count
  void page(int dir);     // dir < 0 = prev page, dir > 0 = next page (Grid only)
  void pageNext();
  void pagePrev();

  void toggleEntityFlag(EntityFlags flag, bool exclusive);
  void toggleMute();
  void resetAll();

  // Touch pipeline (see handleTouch())
  void onPress(uint32_t now_ms);
  void onRelease(uint32_t now_ms);
  void pollLongPress(uint32_t now_ms);
  void onBarTap(BarButton b);
  void onBarLongPress(BarButton b);

  int         hitTestTile(uint16_t x, uint16_t y) const;
  BarButton   hitTestBar(uint16_t x, uint16_t y) const;
  Hit         hitTest(uint16_t x, uint16_t y) const;
  static Rect barRectFor(BarButton b);
  float       longPressProgress(uint32_t now_ms) const;

  static Icons::IconSymbol typeToIconSymbol(EntityKind kind);
  static uint8_t           typeToPicoColorIndex(EntityKind kind);
  static const char*       typeToName(EntityKind kind);
  static const char*       barButtonLabel(BarButton b);

  static float rssiTo01(int rssiDbm);
  static float clamp01(float v);

private:
  Icon _icon;
  std::string _version;

  DeviceTracker* _tracker = nullptr;

  EntityView _items[MAX_TRACKS + MAX_ANCHORS]{};
  int        _count = 0;

  Screen       _screen = Screen::Grid;
  GridIconMode _gridMode = GridIconMode::LargeIconWithMac;

  int _offset = 0;
  int _sel_slot = 0;
  int _sel_idx = -1;

  // Lock cursor to the same device across list updates
  bool       _sel_index_valid = false;
  uint32_t   _sel_index = 0;
  EntityKind _sel_kind = EntityKind::WifiClient;

  // Detail locks to a device id too
  bool       _detail_index_valid = false;
  uint32_t   _detail_index = 0;
  EntityKind _detail_kind = EntityKind::WifiClient;

  // Sprite
  LGFX_Sprite* _spr = nullptr;
  bool _sprInit = false;
  int  _w = 0;
  int  _h = 0;
  Indexed4bppImage _grid;

  // Loading animation (grid mode)
  uint32_t _loading_last_ms = 0;
  uint8_t  _loading_frame = 0;      // 0..7

  // Touch pipeline state
  TouchState _touch;
  uint32_t   _now_ms = 0; // last handleTouch() timestamp; used for drawActionBar()'s long-press outline

  // Deferred second tone of the long-press confirm chirp; avoids a blocking delay().
  bool     _confirm_tone2_pending = false;
  uint32_t _confirm_tone2_due_ms  = 0;

  // Sound mute toggle
  bool _muted = false;
};
