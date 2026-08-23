// UIGrid.cpp
#include "UIGrid.h"

#include "Display.h"
#include "Audio.h"

#include "Colors.h"
#include "Icons.h"

#include "Icon.h"
#include "UIDraw.h"
#include "UICard.h"
#include "UISettings.h"
#include "UISettingsScreen.h"
#include "RetroAvatar.h"
#include "Names.h"
#include "MarkovNameGenerator.h"
#include "MacPrefixes.h"
#include "BleTracker.h"
#include "BleGlasses.h"
#include "BleFlock.h"
#include "Track.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <string>

// ------------------------------------------------------------

UIGrid::UIGrid(const std::string &version) : _version(version){}
UIGrid::~UIGrid() { destroySprite(); }

const char* UIGrid::barButtonLabel(BarButton b) const
{
  switch (b)
  {
    case BarButton::Mode:
      return "MODE";
    case BarButton::Size:
      switch (_size)
      {
        case GridSize::Small:  return "SZ:S";
        case GridSize::Large:  return "SZ:L";
        case GridSize::Medium:
        default:               return "SZ:M";
      }
    case BarButton::Watch:    return "WATCH";
    case BarButton::Ignore:   return "IGNORE";
    case BarButton::Settings: return "SET";
    case BarButton::Reset:    return "RESET";
    case BarButton::PagePrev: return "<";
    case BarButton::PageNext: return ">";
    default:                  return "";
  }
}

// ------------------------------------------------------------

void UIGrid::begin(DeviceTracker* tracker)
{
  _tracker = tracker;

  createSprite();

  // Prime the scratch image at the largest size any Avatar()/Hero() call will need (48x48,
  // i.e. scale 4) so later scale-2/scale-4 avatar renders never trigger a heap reallocation.
  // Do this before LoadUISettings() so the long-lived allocation lands before the transient
  // ArduinoJson parsing arena.
  _grid.Reset(48, 48);

  UISettingsData st;
  LoadUISettings(st);
  _size = st.size;
  _gridMode = st.icon_mode;
  _muted = st.muted;
  _type_filter_mask = st.type_filter_mask;
  _hide_ignored = st.hide_ignored;
  _refresh = st.refresh;
  _rssi_cutoff = st.rssi_threshold;

  _offset = 0;
  _sel_slot = 0;
  _sel_idx = -1;
  _sel_index_valid = false;
  _detail_index_valid = false;

  setSelectionSlot(0);
}

void UIGrid::createSprite()
{
  if (_sprInit) return;

  _w = lcd.width();
  _h = lcd.height();

  // M7: layout constants (grid tile geometry, BAR_Y, etc.) assume a 320x240 panel; flag it
  // loudly if the LGFX driver ever reports something else instead of silently misrendering.
  if (_w != board::tft::WIDTH || _h != board::tft::HEIGHT) {
    Serial.printf("[UI] unexpected panel size %dx%d\n", _w, _h);
  }

  destroySprite();

  _spr = new LGFX_Sprite(&lcd);
  if (!_spr) {
    Serial.println("[UI] Sprite new failed");
    return;
  }

  _spr->setColorDepth(lgfx::palette_4bit);
  _spr->setTextWrap(false);
  _spr->setTextSize(1);

  _spr->createSprite(_w, _h);
  _spr->createPalette((const uint16_t*)Colors::Pico8Colors, 16);

  if (_spr->getBuffer() == nullptr) {
    Serial.printf("[UI] Sprite alloc failed (%dx%d). free=%u\n", _w, _h, (unsigned)ESP.getFreeHeap());
    destroySprite();
    return;
  }

  _sprInit = true;

  Serial.printf("[UI] Sprite OK (%dx%d). bytes=%u free=%u\n",
                _w, _h, (unsigned)_spr->bufferLength(), (unsigned)ESP.getFreeHeap());
}

void UIGrid::destroySprite()
{
  if (_spr) {
    _spr->deleteSprite();
    delete _spr;
    _spr = nullptr;
  }
  _sprInit = false;
}

void UIGrid::pushFrame()
{
  if (!_sprInit) return;
  lcd.startWrite();
  _spr->pushSprite(0, 0);
  lcd.endWrite();
}

// ------------------------------------------------------------

void UIGrid::update()
{
  if (!_tracker) return;

  // Refresh-rate throttle: at RealTime (interval==0) rebuild every call, matching prior
  // behavior exactly. At Sec5/Sec10, only rebuild once the interval elapses, or immediately
  // if a settings mutation marked the snapshot dirty (see forceRefresh()).
  const uint32_t now = millis();
  const uint32_t interval = RefreshRateMs(_refresh);
  if (_snapshot_dirty || interval == 0 || (now - _last_snapshot_ms) >= interval) {
    _raw_count = _tracker->buildSnapshot(_items, MAX_TRACKS + MAX_ANCHORS);
    applyFilters();          // compacts _items in place, sets _count
    _last_snapshot_ms = now;
    _snapshot_dirty = false;
  }

  // Keep cursor on the same device as list updates
  syncSelectionToId();

  // Clamp offset in bounds (row-aligned so columns remain stable)
  const int mo = maxOffset();
  if (_offset > mo) _offset = mo;
  if (_offset < 0) _offset = 0;

  // Recompute selection indices
  setSelectionSlot(_sel_slot);

  // I2: Detail is pinned to whichever entity openDetail() locked it to, not to the grid
  // selection cursor -- re-locking here every frame would snap Detail onto whatever the
  // grid selection happens to be (e.g. after syncSelectionToId() moves it), defeating the
  // point of a "locked" detail view. If the locked entity ages out of the snapshot,
  // getDetailEntity() returning nullptr already renders the "Not found / Tap to go back" state.

  if (_screen == Screen::Grid)          drawGrid();
  else if (_screen == Screen::Settings) drawSettings();
  else                                  drawDetail();
}

void UIGrid::setSelectionSlot(int slot)
{
  if (slot < 0) slot = 0;
  if (slot >= slots()) slot = slots() - 1;
  _sel_slot = slot;

  int idx = _offset + _sel_slot;
  _sel_idx = (idx >= 0 && idx < _count) ? idx : -1;

  if (_sel_idx >= 0) {
    _sel_index = _items[_sel_idx].index;
    _sel_kind = _items[_sel_idx].kind;
    _sel_index_valid = true;
  } else {
    _sel_index_valid = false;
  }
}

void UIGrid::syncSelectionToId()
{
  if (!_sel_index_valid || _count <= 0) return;

  int found = -1;
  for (int i = 0; i < _count; ++i) {
    if (_items[i].index == _sel_index && _items[i].kind == _sel_kind) {
      found = i;
      break;
    }
  }
  if (found < 0) return;

  // Keep same row/col visual position when possible
  const int c = cols();
  const int r = rows();
  const int selRow = _sel_slot / c;
  const int selCol = _sel_slot % c;

  int desiredOffset = (found / c) * c - selRow * c;

  const int mo = maxOffset(); // row-aligned, unlike a plain (_count - slots())
  desiredOffset = std::max(0, std::min(desiredOffset, mo));
  _offset = desiredOffset;

  int newSlot = found - _offset;

  // Clamp into visible grid; try to preserve column where possible
  if (newSlot < 0) newSlot = 0;
  if (newSlot >= slots()) {
    // attempt to land in same col on last visible row
    newSlot = (r - 1) * c + selCol;
    if (newSlot >= slots()) newSlot = slots() - 1;
  }

  _sel_slot = newSlot;
}

int UIGrid::maxOffset() const
{
  const int c = cols();
  const int r = rows();
  if (_count <= slots()) return 0;

  const int lastRow = (_count - 1) / c;
  const int firstVisibleRow = std::max(0, lastRow - (r - 1));
  return firstVisibleRow * c;
}

void UIGrid::page(int dir)
{
  if (_screen != Screen::Grid) return;

  const int mo = maxOffset();
  if (mo <= 0) return;

  int newOffset = _offset + dir * slots();
  if (newOffset < 0) newOffset = 0;
  if (newOffset > mo) newOffset = mo;
  if (newOffset == _offset) return;

  // Re-lock selection to the same slot on the new page so syncSelectionToId()
  // doesn't snap the cursor back to wherever the old device ended up.
  const int slot = _sel_slot;
  _offset = newOffset;
  setSelectionSlot(slot);

  playSound(800, 50);
}

void UIGrid::pageNext() { page(+1); }
void UIGrid::pagePrev() { page(-1); }

// ------------------------------------------------------------
// Snapshot filtering (Settings screen)
// ------------------------------------------------------------

bool UIGrid::passesFilters(const EntityView& e) const
{
  if (HasFlag(e.flags, EntityFlags::Watching)) return true;   // watched always visible — bypasses every filter, including hide-ignored
  if (_hide_ignored && HasFlag(e.flags, EntityFlags::Ignoring)) return false;
  if (_rssi_cutoff != RssiThreshold::Off && e.rssi < RssiThresholdDbm(_rssi_cutoff)) return false;
  return (_type_filter_mask & (1u << (int)UIDraw::CategoryOf(e))) != 0;
}

void UIGrid::applyFilters()
{
  // Two-pointer in-place compaction of _items[0.._raw_count) keeping relative order.
  int kept = 0;
  for (int i = 0; i < _raw_count; ++i) {
    if (passesFilters(_items[i])) {
      if (kept != i) _items[kept] = _items[i];
      ++kept;
    }
  }
  _count = kept;
}

// ------------------------------------------------------------

void UIGrid::cycleGridIconMode()
{
  if (_size == GridSize::Small) {
    _gridMode = (GridIconMode)(((int)_gridMode + 1) % (int)GridIconMode::Count);
  } else {
    // Medium/Large only distinguish avatar vs. large-icon hero rendering; toggle between them.
    _gridMode = heroIsAvatar() ? GridIconMode::LargeIconWithMac : GridIconMode::RetroAvatar;
  }

  saveSettings();
}

void UIGrid::cycleGridSize()
{
  applyGridSize((GridSize)(((int)_size + 1) % (int)GridSize::Count));
}

void UIGrid::applyGridSize(GridSize s)
{
  if (s == _size) return;

  const int selIdx = _sel_idx; // absolute index into _items, or -1

  _size = s;

  const GridLayout& L = layout();
  if (selIdx >= 0 && selIdx < _count) {
    const int row = selIdx / L.cols;
    const int firstRow = std::max(0, row - L.rows / 2);
    _offset = std::min(firstRow * L.cols, maxOffset());
    setSelectionSlot(std::clamp(selIdx - _offset, 0, L.slots() - 1));
  } else {
    _offset = 0;
    setSelectionSlot(0);
  }

  playSound(600, 100);
  saveSettings();
}

void UIGrid::openDetail()
{
  if (_sel_idx < 0) return;

  // I2: lockDetailToSelection() already sets _detail_index/_detail_kind/_detail_index_valid
  // from _sel_idx -- no need to set the same 3 fields again right after.
  lockDetailToSelection();
  _screen = Screen::Detail;
}

void UIGrid::closeDetail()
{
  _detail_index_valid = false;
  _screen = Screen::Grid;
}

void UIGrid::openSettings()
{
  _screen = Screen::Settings;
  _detail_index_valid = false;
}

void UIGrid::closeSettings()
{
  _screen = Screen::Grid;
  forceRefresh();
}

// ------------------------------------------------------------
// Actions
// ------------------------------------------------------------

void UIGrid::toggleEntityFlag(EntityFlags flag, bool exclusive)
{
  EntityView* pe = getSelectedEntity();
  if (!pe || !_tracker) return;

  if (HasFlag(pe->flags, flag)) {
    ClearFlag(pe->flags, flag);
  } else {
    if (exclusive) {
      const EntityFlags other = (flag == EntityFlags::Watching) ? EntityFlags::Ignoring : EntityFlags::Watching;
      ClearFlag(pe->flags, other);
    }
    SetFlag(pe->flags, flag);
  }

  _tracker->updateEntity(pe);
  _tracker->writeIgnorelist();
  _tracker->writeWatchlist();
  forceRefresh();
  playSound(600, 100);
}

void UIGrid::toggleMute()
{
  _muted = !_muted;
  playSound(600, 100); // plays only when unmuting; playSound() itself no-ops while muted
  saveSettings();
}

void UIGrid::saveSettings() const
{
  UISettingsData st;
  st.size = _size;
  st.icon_mode = _gridMode;
  st.muted = _muted;
  st.type_filter_mask = _type_filter_mask;
  st.hide_ignored = _hide_ignored;
  st.refresh = _refresh;
  st.rssi_threshold = _rssi_cutoff;
  SaveUISettings(st);
}

void UIGrid::resetAll()
{
  if (_tracker) _tracker->reset();

  _screen = Screen::Grid;
  _detail_index_valid = false;
  _sel_index_valid = false;

  _offset = 0;
  setSelectionSlot(0);
  forceRefresh();
}

// ------------------------------------------------------------
// Settings screen row actions
// ------------------------------------------------------------

void UIGrid::onSettingRowTap(int id)
{
  using Row = UISettingsScreen::Row;

  if (id >= 0 && id <= 5) {
    // CatRouters..CatFlock: bit index in the mask matches the row id directly
    // (DeviceCategory values 0..5 == UISettingsScreen::Row::CatRouters..CatFlock).
    _type_filter_mask ^= (uint8_t)(1u << id);
  } else {
    switch ((Row)id)
    {
      case Row::HideIgnored:
        _hide_ignored = !_hide_ignored;
        break;

      case Row::Mute:
        toggleMute(); // already saves settings + plays its own confirm/beep
        return;

      case Row::Refresh:
        _refresh = (RefreshRate)(((int)_refresh + 1) % (int)RefreshRate::Count);
        break;

      case Row::Rssi:
        _rssi_cutoff = (RssiThreshold)(((int)_rssi_cutoff + 1) % (int)RssiThreshold::Count);
        break;

      case Row::WhitelistAll:
        // Short tap is a no-op; the destructive action requires a 2s hold (like Reset).
        return;

      default:
        return;
    }
  }

  saveSettings();
  forceRefresh();
  playSound(600, 100);
}

void UIGrid::onSettingRowLongPress(int id)
{
  if ((UISettingsScreen::Row)id == UISettingsScreen::Row::WhitelistAll) {
    whitelistAllVisible();
  }
}

void UIGrid::whitelistAllVisible()
{
  const int added = _tracker ? _tracker->ignoreVisible(_items, _count) : -1;
  forceRefresh();
  if (added < 0) playSound(300, 200);
  else           playConfirmTones();
}

// ------------------------------------------------------------
// Touch pipeline
// ------------------------------------------------------------

void UIGrid::handleTouch(uint32_t now_ms)
{
  _now_ms = now_ms;

  int16_t tx = 0, ty = 0;
  const bool raw = display::readTouch(tx, ty);

  if (raw != _touch.raw_down) {
    _touch.raw_down = raw;
    _touch.raw_change_ms = now_ms;
  }

  // Debounce: only act on a raw transition once it has been stable for TOUCH_DEBOUNCE_MS.
  if ((now_ms - _touch.raw_change_ms) >= TOUCH_DEBOUNCE_MS && _touch.raw_down != _touch.down)
  {
    _touch.down = _touch.raw_down;

    if (_touch.down) {
      _touch.x = (uint16_t)tx;
      _touch.y = (uint16_t)ty;
      onPress(now_ms);
    } else {
      onRelease(now_ms);
    }
  }

  if (_touch.down && raw) {
    _touch.x = (uint16_t)tx;
    _touch.y = (uint16_t)ty;
    pollLongPress(now_ms);
  }
}

void UIGrid::onPress(uint32_t now_ms)
{
  _touch.down_ms = now_ms;
  _touch.long_fired = false;
  _touch.held = hitTest(_touch.x, _touch.y);
  _touch.held_button = -1;

  if (_touch.held.kind == HitKind::Tile) {
    // Instant yellow-rect feedback: move the selection cursor right on press.
    setSelectionSlot(_touch.held.id);
  } else if (_touch.held.kind == HitKind::Bar) {
    const BarButton b = (BarButton)_touch.held.id;
    if (b == BarButton::Watch || b == BarButton::Ignore || b == BarButton::Reset) {
      _touch.held_button = _touch.held.id;
    }
  } else if (_touch.held.kind == HitKind::Setting &&
             _touch.held.id == (int8_t)UISettingsScreen::Row::WhitelistAll) {
    _touch.held_button = _touch.held.id;
  }
}

void UIGrid::onRelease(uint32_t now_ms)
{
  (void)now_ms;

  const Hit rel = hitTest(_touch.x, _touch.y);
  const bool cancelled = (rel != _touch.held) || _touch.long_fired;

  _touch.held_button = -1;

  if (cancelled) return; // finger drifted off target, or a long-press already fired

  switch (_touch.held.kind)
  {
    case HitKind::Bar:
      onBarTap((BarButton)_touch.held.id);
      break;
    case HitKind::Tile:
      openDetail(); // selection already moved to this tile in onPress()
      playSound(1000, 100);
      break;
    case HitKind::Content:
      closeDetail(); // Detail screen only; tapping outside the bar returns to Grid
      playSound(800, 100);
      break;
    case HitKind::Setting:
      onSettingRowTap(_touch.held.id);
      break;
    default:
      break;
  }
}

void UIGrid::pollLongPress(uint32_t now_ms)
{
  if (_touch.held_button < 0 || _touch.long_fired) return;

  // Cancel if the finger drifted off the held target. M6: this is a one-way cancel --
  // clearing held_button here means a drift-off-then-back-on before release does NOT
  // re-arm the long-press timer. onRelease() still sees the release land back on the
  // original _touch.held target, so the gesture is intentionally downgraded to a normal
  // tap rather than either firing the long-press late or being dropped outright.
  const Hit cur = hitTest(_touch.x, _touch.y);
  if (cur.kind != _touch.held.kind || cur.id != _touch.held_button) {
    _touch.held_button = -1;
    return;
  }

  if ((now_ms - _touch.down_ms) >= LONG_PRESS_MS) {
    _touch.long_fired = true;
    if (_touch.held.kind == HitKind::Setting) {
      onSettingRowLongPress(_touch.held_button);
    } else {
      onBarLongPress((BarButton)_touch.held_button);
    }
    _touch.held_button = -1;
  }
}

void UIGrid::onBarTap(BarButton b)
{
  switch (b)
  {
    case BarButton::Mode:
      cycleGridIconMode();
      playSound(600, 100);
      break;

    case BarButton::Size:
      cycleGridSize(); // plays its own confirm tone via applyGridSize()
      break;

    case BarButton::Watch:
      toggleEntityFlag(EntityFlags::Watching, true);
      break;

    case BarButton::Ignore:
      toggleEntityFlag(EntityFlags::Ignoring, true);
      break;

    case BarButton::Settings:
      if (_screen == Screen::Settings) closeSettings();
      else                             openSettings();
      break;

    case BarButton::Reset:
      // Short tap is a no-op; clearing the tracker requires a 2s hold.
      break;

    case BarButton::PagePrev:
      pagePrev();
      break;

    case BarButton::PageNext:
      pageNext();
      break;

    default:
      break;
  }
}

void UIGrid::onBarLongPress(BarButton b)
{
  switch (b)
  {
    case BarButton::Watch:
      if (_tracker) _tracker->clearWatchlist();
      forceRefresh();
      break;
    case BarButton::Ignore:
      if (_tracker) _tracker->clearIgnorelist();
      forceRefresh();
      break;
    case BarButton::Reset:
      resetAll(); // forceRefresh() happens inside resetAll()
      break;
    default:
      return;
  }

  playConfirmTones();
}

int UIGrid::hitTestTile(uint16_t x, uint16_t y) const
{
  const GridLayout& L = layout();
  if (x < L.x0 || y < L.y0) return -1;

  const int col = (x - L.x0) / L.pitch_x;
  const int row = (y - L.y0) / L.pitch_y;
  if (col >= L.cols || row >= L.rows) return -1;

  const int slot = row * L.cols + col;
  return (_offset + slot >= 0 && _offset + slot < _count) ? slot : -1;
}

UIGrid::BarButton UIGrid::hitTestBar(uint16_t x, uint16_t y) const
{
  if (y < BAR_Y) return BarButton::None;

  for (int i = 0; i < (int)BarButton::Count; ++i) {
    const Rect r = barRectFor((BarButton)i);
    if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) return (BarButton)i;
  }
  return BarButton::None;
}

UIGrid::Hit UIGrid::hitTest(uint16_t x, uint16_t y) const
{
  if (y >= BAR_Y) {
    const BarButton b = hitTestBar(x, y);
    if (b != BarButton::None) return Hit{ HitKind::Bar, (int8_t)b };
    return Hit{};
  }

  if (_screen == Screen::Settings) {
    const int row = UISettingsScreen::HitRow(x, y);
    return row >= 0 ? Hit{ HitKind::Setting, (int8_t)row } : Hit{};
  }

  if (_screen == Screen::Grid) {
    const int slot = hitTestTile(x, y);
    if (slot >= 0) return Hit{ HitKind::Tile, (int8_t)slot };
    return Hit{};
  }

  // Detail screen: everything above the bar is the "content" tap target.
  return Hit{ HitKind::Content, -1 };
}

Rect UIGrid::barRectFor(BarButton b)
{
  const int i = (int)b;
  if (i < 0 || i >= (int)BarButton::Count) return Rect{ 0, 0, 0, 0 };

  if (i < 6) return Rect{ i * BAR_BTN_W, BAR_Y, BAR_BTN_W, BAR_H };

  const int x = 6 * BAR_BTN_W + (i - 6) * BAR_PAGE_W;
  return Rect{ x, BAR_Y, BAR_PAGE_W, BAR_H };
}

float UIGrid::longPressProgress(uint32_t now_ms) const
{
  if (!_touch.down || _touch.held_button < 0 || _touch.long_fired) return 0.0f;
  const uint32_t elapsed = now_ms - _touch.down_ms;
  return UIDraw::Clamp01((float)elapsed / (float)LONG_PRESS_MS);
}

// ------------------------------------------------------------

void UIGrid::playSound(int frequency, int duration)
{
  if (_muted) return;
  audio::beep((unsigned)frequency, (unsigned long)duration);
}

void UIGrid::playConfirmTones()
{
  // Dual-tone confirm chirp: 1200Hz then 800Hz, 200ms each. Arduino-ESP32's tone()
  // is queue-based (toneTask drains sequentially, blocking in delay(duration) per
  // note on its own task) so these two calls chain correctly without truncating.
  playSound(1200, 200);
  playSound(800, 200);
}

void UIGrid::lockDetailToSelection()
{
  if (_sel_idx >= 0 && _sel_idx < _count) {
    _detail_index = _items[_sel_idx].index;
    _detail_kind = _items[_sel_idx].kind;
    _detail_index_valid = true;
  } else {
    _detail_index_valid = false;
  }
}

EntityView* UIGrid::getDetailEntity()
{
  // Find locked detail device in live snapshot
  EntityView* pe = nullptr;
  if (_detail_index_valid) {
    for (int i = 0; i < _count; ++i) {
      if (_items[i].index == _detail_index && _items[i].kind == _detail_kind) {
        pe = &_items[i];
        break;
      }
    }
  }

  return pe;
}

EntityView* UIGrid::getGridEntity()
{
  if (_sel_idx < 0 || _sel_idx >= _count)
    return nullptr;

  return &_items[_sel_idx];
}

EntityView* UIGrid::getSelectedEntity()
{
  // Settings screen: no entity is "selected" (WATCH/IGNORE auto-dim; bar long-press
  // clears still work -- deliberate, see task-D brief).
  if (_screen == Screen::Settings)
    return nullptr;

  if (_screen == Screen::Detail)
    return getDetailEntity();

  return getGridEntity();
}

// ------------------------------------------------------------
// Drawing
// ------------------------------------------------------------

void UIGrid::drawHeader()
{
  _spr->setTextColor(C_WHITE, C_BLACK);
  _spr->setTextSize(1);
  _spr->setTextDatum(lgfx::textdatum_t::top_left);
  _spr->setCursor(4, 0);
  _spr->printf("Pigtail %s n=%d", _version.c_str(), _count);

  // M4: _offset is row-aligned (a multiple of COLS, via maxOffset()/syncSelectionToId()),
  // not necessarily page-aligned (a multiple of SLOTS) -- e.g. once the list scrolls past
  // one page, _offset can land mid-page. Deriving curPage/totalPages from rows instead of
  // straight offset/SLOTS division keeps the indicator correct in that case.
  const int c = cols();
  const int r = rows();
  const int totalRows = (_count > 0) ? ((_count + c - 1) / c) : 1;
  const int totalPages = (totalRows + r - 1) / r;
  const int curPage = (_offset / c) / r + 1;

  // Sized for the worst case of two full-width %d's (INT_MIN is 11 chars) plus '/' and NUL,
  // so -Wformat-truncation can't flag this even though curPage/totalPages are always small.
  char buf[24];
  snprintf(buf, sizeof(buf), "%d/%d", curPage, totalPages);

  _spr->setTextDatum(lgfx::textdatum_t::top_right);
  _spr->drawString(buf, _w - 4, 0);
  _spr->setTextDatum(lgfx::textdatum_t::top_left);
}

void UIGrid::drawGrid()
{
  createSprite();
  if (!_sprInit) return;

  _spr->fillScreen(C_BLACK);

  drawHeader();

  Rect selCard{ 0, 0, 0, 0 };

  const int n = slots();
  for (int slot = 0; slot < n; ++slot)
  {
    const int idx = _offset + slot;
    const Rect card = cardRectFor(slot);

    if (idx >= 0 && idx < _count)
    {
      const EntityView& e = _items[idx];
      if (_size == GridSize::Small)
        drawSmallTile(card, e);
      else
        UICard::DrawDeviceCard(*_spr, _icon, _grid, card, CardLayoutFor(_size), e, heroIsAvatar());
    }

    if (slot == _sel_slot) {
      selCard = card;
    }
  }

  // Loading indicator under tiles until enough items collected
  drawLoadingIndicatorIfNeeded(layout().x0, layout().y0, layout().grid_w());

  // Draw selection ring around the selected card
  EntityView* sel = getGridEntity();
  const bool selWatched = sel && HasFlag(sel->flags, EntityFlags::Watching);
  UIDraw::SelectionRing(*_spr, selCard, selWatched);

  drawActionBar();

  pushFrame();
}

void UIGrid::drawLoadingIndicatorIfNeeded(int start_x, int start_y, int gridW)
{
  if (!_sprInit) return;
  if (_raw_count >= std::min(LOADING_HIDE_COUNT, slots())) return;

  // Advance animation frame
  const uint32_t ms = millis();
  if (ms - _loading_last_ms >= LOADING_ANIM_MS) {
    _loading_last_ms = ms;
    _loading_frame = (uint8_t)((_loading_frame + 1) & 7); // 0..7
  }

  // Center of the GRID area (not the whole screen)
  const int cx = start_x + (gridW / 2) - 8;  // -8 => half of 16
  const int cy = start_y + (layout().grid_h() / 2) - 8;

  // Draw as 16x16 1bpp, tinted light-grey
  UIDraw::Icon1bpp(*_spr, cx, cy, Icons::IconLoading_16x16[_loading_frame], 16, 16, C_LIGHT_GREY, true, 1);
}

Rect UIGrid::cardRectFor(int slot) const
{
  const GridLayout& L = layout();
  const int col = slot % L.cols;
  const int row = slot / L.cols;
  return Rect{ L.x0 + col * L.pitch_x, L.y0 + row * L.pitch_y, L.card_w, L.card_h };
}

void UIGrid::drawSmallTile(const Rect& card, const EntityView& e)
{
  const bool watched = HasFlag(e.flags, EntityFlags::Watching);
  const bool ignoring = HasFlag(e.flags, EntityFlags::Ignoring);

  const uint8_t fill = ignoring ? C_BLACK : C_DARK_BLUE;
  const uint8_t border = watched ? C_RED : C_DARK_GREY;

  UIDraw::CardFrame(*_spr, card, fill, border);

  // Note: the 32x32 icon image has its own black background pixels, which is fine for now.
  renderGridIconToSprite(card.x + 1, card.y + 1, e);
}

void UIGrid::drawActionBar()
{
  if (!_sprInit) return;

  _spr->fillRect(0, BAR_Y, _w, BAR_H, C_DARK_BLUE);

  EntityView* sel = getSelectedEntity();

  for (int i = 0; i < (int)BarButton::Count; ++i)
  {
    const BarButton b = (BarButton)i;
    const Rect r = barRectFor(b);

    bool    disabled = false;
    uint8_t bg = C_DARK_PURPLE;
    uint8_t fg = C_WHITE;

    switch (b)
    {
      case BarButton::Settings:
        if (_screen == Screen::Settings) { bg = C_LAVENDER; fg = C_YELLOW; }
        break;

      case BarButton::Watch:
        if (!sel) disabled = true;
        else if (HasFlag(sel->flags, EntityFlags::Watching)) fg = C_RED;
        break;

      case BarButton::Ignore:
        if (!sel) disabled = true;
        else if (HasFlag(sel->flags, EntityFlags::Ignoring)) fg = C_YELLOW;
        break;

      case BarButton::PagePrev:
        disabled = (_screen != Screen::Grid) || (_offset <= 0);
        break;

      case BarButton::PageNext:
        disabled = (_screen != Screen::Grid) || (_offset >= maxOffset());
        break;

      case BarButton::Mode:
      case BarButton::Size:
      case BarButton::Reset:
      default:
        break;
    }

    if (disabled) { fg = C_DARK_GREY; } // keep the normal bg so a dim label stays legible

    // Held (pressed) visual feedback overrides both colors for contrast.
    if (_touch.down && _touch.held.kind == HitKind::Bar && _touch.held.id == (int8_t)b) {
      bg = C_LIGHT_GREY;
      fg = C_BLACK;
    }

    // 1px gutter between buttons.
    _spr->fillRect(r.x + 1, r.y + 1, r.w - 2, r.h - 2, bg);

    _spr->setTextColor(fg, bg);
    _spr->setTextSize(1);
    _spr->setTextDatum(lgfx::textdatum_t::middle_center);
    _spr->drawString(barButtonLabel(b), r.x + r.w / 2, r.y + r.h / 2);
    _spr->setTextDatum(lgfx::textdatum_t::top_left);

    // Long-press progress outline: grows left->right, red (Watch/Ignore/Reset only).
    // Critical guard: held_button is now shared with Setting-row long-press arming (e.g.
    // WhitelistAll), so this must also require the held hit to actually be a Bar hit --
    // otherwise an armed Setting row id could alias a BarButton with the same numeric id
    // and draw a phantom progress strip on the wrong control.
    if ((b == BarButton::Watch || b == BarButton::Ignore || b == BarButton::Reset) &&
        _touch.down && _touch.held.kind == HitKind::Bar && _touch.held_button == (int8_t)b)
    {
      const float p = longPressProgress(_now_ms);
      const int   w = (int)(r.w * p);
      if (w > 0) _spr->fillRect(r.x, r.y, w, 2, C_RED);
    }
  }
}

void UIGrid::drawDetail()
{
  createSprite();
  if (!_sprInit) return;

  _spr->fillScreen(C_BLACK);

  const EntityView* pe = getSelectedEntity();
  const bool watched = pe && HasFlag(pe->flags, EntityFlags::Watching);

  // Card frame over the whole info region, above the action bar.
  const Rect panel{ 2, 2, _w - 4, BAR_Y - 4 };
  UIDraw::CardFrame(*_spr, panel, C_DARK_BLUE, watched ? C_RED : C_DARK_GREY);

  if (!pe) {
    _spr->setTextColor(C_LIGHT_GREY, C_DARK_BLUE);
    _spr->setTextSize(2);
    _spr->setCursor(6, 6);
    _spr->print("Not found.");

    _spr->setTextSize(1);
    _spr->setCursor(6, BAR_Y - 12);
    _spr->print("Tap to go back");

    drawActionBar();
    pushFrame();
    return;
  }

  const EntityView& e = *pe;

  const uint32_t id = UIDraw::HashMac32_Fnv1a(e.addr);
  const bool isMacRandomized = IsMacRandomized(e.addr);
  const std::string vendorStr = VendorToString(e.vendor);

  // ---- Retro name ----
  _icon.Reset(id);
  const std::string& name = _icon.Name();

  // ---- Hero image: 48px box, top-right ----
  const uint8_t* icon16 = nullptr;
  uint8_t heroColor = C_BLUE;
  UIDraw::HeroIconAndColor(e, icon16, heroColor);

  static constexpr int kHeroBox = 48;
  UIDraw::Hero(*_spr, _icon, _grid, _w - kHeroBox - 6, 6, kHeroBox, id, heroIsAvatar(), icon16, heroColor);

  // ---- Name ----
  _spr->setTextColor(C_WHITE, C_DARK_BLUE);
  _spr->setTextSize(2);
  _spr->setCursor(6, 6);
  _spr->printf("%s", name.c_str());

  _spr->setTextColor(C_WHITE, C_DARK_BLUE);
  _spr->setTextSize(1);

  int offX = 6;
  int offY = 30;

  char mac[18] = {};
  UIDraw::FormatMac(e.addr, mac);

  if (e.ssid_len > 0) {
    _spr->setCursor(offX, offY);
    _spr->printf("SSID: %s", e.ssid);
    offY += 12;
  }

  if (e.vendor != Vendor::Unknown) {
    _spr->setCursor(offX, offY);
    _spr->printf("Vendor: %s", vendorStr.c_str());
    offY += 12;
  }

  if (e.tracker_type != TrackerType::Unknown) {
    const char* trackerTypeStr = BleTracker::TrackerTypeName(e.tracker_type);
    _spr->setCursor(offX, offY);

    if (e.tracker_google_mfr != GoogleFmnManufacturer::Unknown)
    {
      const char* googleMfrStr = BleTracker::GoogleMfrName(e.tracker_google_mfr);
      _spr->printf("Tracker: %s (%s)", trackerTypeStr, googleMfrStr);
    }
    else if (e.tracker_samsung_subtype != SamsungTrackerSubtype::Unknown)
    {
      const char* samsungSubtypeStr = BleTracker::SamsungSubtypeName(e.tracker_samsung_subtype);
      _spr->printf("Tracker: %s (%s)", trackerTypeStr, samsungSubtypeStr);
    }
    else
    {
      _spr->printf("Tracker: %s", trackerTypeStr);
    }

    offY += 12;
  }

  if (e.glasses_type != GlassesType::Unknown) {
    const char* glassesTypeStr = BleGlasses::GlassesTypeName(e.glasses_type);
    _spr->setCursor(offX, offY);
    _spr->printf("Glasses: %s", glassesTypeStr);
    offY += 12;
  }

  if (e.flock_type != FlockType::Unknown) {
    const char* flockTypeStr = BleFlock::FlockTypeName(e.flock_type);
    _spr->setCursor(offX, offY);
    _spr->printf("Flock: %s", flockTypeStr);
    offY += 12;
  }

  _spr->setCursor(offX, offY);
  _spr->printf("MAC: %s %s", mac, isMacRandomized ? "[R]" : "");
  offY += 12;

  _spr->setCursor(offX, offY);
  _spr->printf("RSSI: %ddBm", (int)e.rssi);
  offY += 12;

  _spr->setCursor(offX, offY);
  _spr->printf("Score: %.1f", (double)e.score);
  offY += 12;

  // Footer
  _spr->setTextColor(C_LIGHT_GREY, C_DARK_BLUE);
  _spr->setCursor(6, BAR_Y - 12);
  _spr->print("Tap to go back");

  offY = BAR_Y - 12;

  // Right justified type
  const char* typeStr = UIDraw::KindName(e.kind);
  _spr->setCursor(_w - 4 - (int)(strlen(typeStr) * 6), offY);
  _spr->print(typeStr);

  offY -= 18;

  // Status icon stack, bottom-right.
  UIDraw::Badge badges[UIDraw::kMaxBadges];
  const int nBadges = UIDraw::CollectBadges(e, badges);
  for (int i = 0; i < nBadges; ++i) {
    UIDraw::Icon1bpp(*_spr, _w - 16 - 4, offY, badges[i].icon16, 16, 16, badges[i].color, true, 1);
    offY -= 18;
  }

  drawActionBar();

  pushFrame();
}

void UIGrid::drawSettings()
{
  createSprite();
  if (!_sprInit) return;

  _spr->fillScreen(C_BLACK);
  drawHeader();

  const UISettingsScreen::State st{
    _type_filter_mask, _hide_ignored, _muted, _refresh, _rssi_cutoff
  };

  const int pressed_row = (_touch.down && _touch.held.kind == HitKind::Setting)
                             ? _touch.held.id
                             : -1;

  const float lp = (_touch.held.kind == HitKind::Setting &&
                     _touch.held_button == (int8_t)UISettingsScreen::Row::WhitelistAll)
                      ? longPressProgress(_now_ms)
                      : 0.f;

  UISettingsScreen::Draw(*_spr, st, pressed_row, lp);

  drawActionBar();

  pushFrame();
}

// ------------------------------------------------------------
// Icon rendering
// ------------------------------------------------------------

void UIGrid::renderGridIconToSprite(int dstX, int dstY, const EntityView& e)
{
  Icon::IconType iconType = Icon::IconType::LargeIconWithMac;
  switch (_gridMode)
  {
    case GridIconMode::RetroAvatar:        iconType = Icon::IconType::RetroAvatar; break;
    case GridIconMode::RetroAvatarWithMac: iconType = Icon::IconType::RetroAvatarWithMac; break;
    case GridIconMode::LargeIconWithMac:   iconType = Icon::IconType::LargeIconWithMac; break;
    case GridIconMode::Count:              break;
  }

  // bar1Value must be 0..1 based on RSSI (no dB text overlay)
  const float bar1 = UIDraw::RssiTo01(e.rssi);

  // bar2Value: keep score normalized as a useful second metric
  const float bar2 = UIDraw::Clamp01((float)e.score / 100.0f);

  // If EntityView has MAC, replace here
  char mac[18] = {};
  UIDraw::FormatMac(e.addr, mac);

  const uint32_t id = UIDraw::HashMac32_Fnv1a(e.addr);

  const Icons::IconSymbol iconSymbol = UIDraw::KindSymbol(e.kind);
  const uint8_t typeColor = UIDraw::KindColor(e.kind);

  // Large icon: vendor icon+colour when known, else the type symbol+colour (same rule the
  // Detail hero uses).
  const std::uint8_t* largeIcon = nullptr;
  std::uint8_t largeIconColorIndex = C_BLUE;
  UIDraw::HeroIconAndColor(e, largeIcon, largeIconColorIndex);

  UIDraw::Badge badges[UIDraw::kMaxBadges];
  const int nBadges = UIDraw::CollectBadges(e, badges);
  const bool hasWatchOrIgnore = HasFlag(e.flags, EntityFlags::Watching) || HasFlag(e.flags, EntityFlags::Ignoring);

  // Slot 1: watch/ignore badge only.
  const std::uint8_t* small1Icon = Icons::Get8x8(Icons::IconSymbol::None);
  std::uint8_t smallIcon1ColorIndex = C_BLUE;
  if (hasWatchOrIgnore)
  {
    small1Icon = badges[0].icon8;
    smallIcon1ColorIndex = badges[0].color;
  }

  // Slot 2: last of tracker/glasses/flock badges ("last wins" reproduces the previous
  // glasses-over-tracker precedence and additionally surfaces Flock); falls back to the
  // type symbol when RetroAvatarWithMac, or when LargeIconWithMac with a known vendor.
  const std::uint8_t* small2Icon = Icons::Get8x8(Icons::IconSymbol::None);
  std::uint8_t smallIcon2ColorIndex = C_BLUE;

  int lastOther = -1;
  for (int i = hasWatchOrIgnore ? 1 : 0; i < nBadges; ++i) lastOther = i;

  if (lastOther >= 0)
  {
    small2Icon = badges[lastOther].icon8;
    smallIcon2ColorIndex = badges[lastOther].color;
  }
  else if (iconType == Icon::IconType::RetroAvatarWithMac)
  {
    small2Icon = Icons::Get8x8(iconSymbol);
    smallIcon2ColorIndex = typeColor;
  }
  else if (iconType == Icon::IconType::LargeIconWithMac && e.vendor != Vendor::Unknown)
  {
    small2Icon = Icons::Get8x8(iconSymbol);
    smallIcon2ColorIndex = typeColor;
  }

  const std::uint8_t bar1ColorIndex = C_BLUE;
  const std::uint8_t bar2ColorIndex = C_LAVENDER;

  _icon.Reset(id, mac);
  _icon.DrawIcon(iconType,
    bar1,
    bar1ColorIndex,
    bar2,
    bar2ColorIndex,
    largeIcon,
    largeIconColorIndex,
    small1Icon,
    smallIcon1ColorIndex,
    small2Icon,
    smallIcon2ColorIndex
  );

  _spr->pushImage(dstX, dstY, _icon.ImageW(), _icon.ImageH(), _icon.Pixels().data(), lgfx::palette_4bit, Colors::Pico8Colors);
}
