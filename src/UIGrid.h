// UIGrid.h
#pragma once

#include <cstdint>

#include <LovyanGFX.hpp>

#include "BoardConfig.h"
#include "DeviceTracker.h"
#include "Geometry.h"
#include "GridLayout.h"
#include "Icon.h"
#include "UISettings.h"

class UIGrid
{
public:
  UIGrid(const std::string &version);
  ~UIGrid();

  void begin(DeviceTracker* tracker);
  void update();
  void handleTouch(uint32_t now_ms);
  void cycleGridIconMode();
  void cycleGridSize();

private:
  enum class Screen : uint8_t { Grid, Detail, Settings };

  // Bottom action bar buttons, left to right.
  enum class BarButton : int8_t { None = -1, Mode = 0, Size, Watch, Ignore, Settings, Reset, PagePrev, PageNext, Count };

  enum class HitKind : uint8_t { None, Bar, Tile, Content, Setting };

  struct Hit
  {
    HitKind kind = HitKind::None;
    int8_t  id   = -1; // BarButton for Bar, grid slot for Tile, settings row for Setting; unused for Content/None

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
    int8_t held_button = -1;      // long-press-armed hit id within held.kind (Bar or Setting), else -1
    bool   long_fired   = false;  // long-press action already fired for the current press
  };

private:
  // Grid: a runtime-selectable NxM grid of bordered cards (Small/Medium/Large, see
  // GridLayout.h), above a 320x32 bottom action bar, 8 x 40 px buttons (Mode/Size/Watch/
  // Ignore/Set/Reset + Prev/Next page).
  GridSize _size = GridSize::Medium;
  const GridLayout& layout() const { return GridLayoutFor(_size); }
  int  cols()  const { return layout().cols; }
  int  rows()  const { return layout().rows; }
  int  slots() const { return layout().slots(); }
  Rect cardRectFor(int slot) const;
  void applyGridSize(GridSize s);
  bool heroIsAvatar() const { return _gridMode != GridIconMode::LargeIconWithMac; }
  void drawSmallTile(const Rect& card, const EntityView& e);

  static constexpr int BAR_H      = 32;
  static constexpr int BAR_Y      = board::tft::HEIGHT - BAR_H; // 208
  static constexpr int BAR_BTN_W  = 40; // Mode / Size / Watch / Ignore / Set / Reset
  static constexpr int BAR_PAGE_W = 40; // < / >

  static constexpr uint32_t TOUCH_DEBOUNCE_MS  = 30;
  static constexpr uint32_t LONG_PRESS_MS      = 2000;
  static constexpr int      LOADING_HIDE_COUNT = 27;

  // UI timing (ms)
  static constexpr uint32_t LOADING_ANIM_MS = 120; // loading spinner frame time

  // Sprite
  void createSprite();
  void destroySprite();
  void pushFrame();

  // Drawing
  void drawHeader();
  void drawGrid();
  void drawDetail();
  void drawSettings();
  void drawActionBar();
  void playSound(int frequency, int duration);
  void playConfirmTones();

  // Overlays (grid mode)
  void drawLoadingIndicatorIfNeeded(int start_x, int start_y, int gridW);

  // Icon rendering
  void renderGridIconToSprite(int dstX, int dstY, const EntityView& e);

  // Selection / navigation
  void setSelectionSlot(int slot);
  void syncSelectionToId();
  void lockDetailToSelection();
  EntityView* getGridEntity();
  EntityView* getDetailEntity();
  EntityView* getSelectedEntity();

  void openDetail();
  void closeDetail();
  void openSettings();
  void closeSettings();

  int  maxOffset() const; // row-aligned max scroll offset for the current _count
  void page(int dir);     // dir < 0 = prev page, dir > 0 = next page (Grid only)
  void pageNext();
  void pagePrev();

  void toggleEntityFlag(EntityFlags flag, bool exclusive);
  void toggleMute();
  void resetAll();

  // Settings screen row actions
  void onSettingRowTap(int id);
  void onSettingRowLongPress(int id);
  void whitelistAllVisible();

  // Snapshot filtering (Settings: type/ignored/RSSI filters)
  bool passesFilters(const EntityView& e) const;
  void applyFilters();
  void forceRefresh() { _snapshot_dirty = true; }

  // Persist size/icon-mode/mute to /pt_uisettings.json.
  void saveSettings() const;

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

  const char* barButtonLabel(BarButton b) const;

private:
  Icon _icon;
  std::string _version;

  DeviceTracker* _tracker = nullptr;

  EntityView _items[MAX_TRACKS + MAX_ANCHORS]{};
  int        _count = 0;

  // Settings-driven snapshot filtering / refresh throttle (see update()/applyFilters()).
  uint8_t       _type_filter_mask = kAllCategoriesMask;
  bool          _hide_ignored     = false;
  RefreshRate   _refresh          = RefreshRate::RealTime;
  RssiThreshold _rssi_cutoff      = RssiThreshold::Off;
  uint32_t      _last_snapshot_ms = 0;
  bool          _snapshot_dirty   = true;
  int           _raw_count        = 0; // unfiltered buildSnapshot() count, for the loading gate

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

  // Sound mute toggle
  bool _muted = false;
};
