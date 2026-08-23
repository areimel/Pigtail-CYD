// UIGrid.cpp
#include "UIGrid.h"

#include "Display.h"
#include "Audio.h"

#include "Colors.h"
#include "Icons.h"

#include "Icon.h"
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
// Small helpers
// ------------------------------------------------------------
namespace
{
  static inline void formatMac(const uint8_t mac[6], char out[18])
  {
      if (!mac || !out) return;

      static constexpr char kHex[] = "0123456789ABCDEF";

      int j = 0;
      for (int i = 0; i < 6; ++i)
      {
          const uint8_t b = mac[i];
          out[j++] = kHex[(b >> 4) & 0x0F];
          out[j++] = kHex[b & 0x0F];
          if (i != 5) out[j++] = ':';
      }
      out[j] = '\0';
  }

  static inline uint32_t HashMac32_Fnv1a(const uint8_t addr[6])
  {
      // FNV-1a 32-bit
      uint32_t h = 2166136261u;
      for (int i = 0; i < 6; ++i) {
          h ^= (uint32_t)addr[i];
          h *= 16777619u;
      }

      if (h == 0) h = 1;

      return h;
  }
};

// ------------------------------------------------------------

UIGrid::UIGrid(const std::string &version) : _version(version){}
UIGrid::~UIGrid() { destroySprite(); }

float UIGrid::clamp01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }

// Map RSSI (-95..-35) to 0..1
float UIGrid::rssiTo01(int rssiDbm)
{
  const float lo = -95.0f;
  const float hi = -35.0f;
  return clamp01(((float)rssiDbm - lo) / (hi - lo));
}

Icons::IconSymbol UIGrid::typeToIconSymbol(EntityKind kind)
{
  switch (kind)
  {
    case EntityKind::BleAdv:      return Icons::IconSymbol::Bluetooth;
    case EntityKind::WifiClient:  return Icons::IconSymbol::Wifi;
    case EntityKind::WifiAp:      return Icons::IconSymbol::AccessPoint;
    default:                      return Icons::IconSymbol::None;
  }
}

// Pico-8 palette indices: BLUE=12, GREEN=11, LAVENDER=13
uint8_t UIGrid::typeToPicoColorIndex(EntityKind kind)
{
  switch (kind)
  {
    case EntityKind::BleAdv:      return C_BLUE;
    case EntityKind::WifiClient:  return C_GREEN;
    case EntityKind::WifiAp:      return C_ORANGE;
    default:                      return C_WHITE;
  }
}

const char* UIGrid::typeToName(EntityKind kind)
{
  switch (kind)
  {
    case EntityKind::BleAdv:      return "BLE";
    case EntityKind::WifiClient:  return "WIFI";
    case EntityKind::WifiAp:      return "AP";
    default:                      return "UNK";
  }
}

const char* UIGrid::barButtonLabel(BarButton b)
{
  switch (b)
  {
    case BarButton::Mode:     return "MODE";
    case BarButton::Watch:    return "WATCH";
    case BarButton::Ignore:   return "IGNORE";
    case BarButton::Mute:     return "MUTE";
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

  UISettingsData st;
  LoadUISettings(st);
  _size = st.size;
  _gridMode = st.icon_mode;
  _muted = st.muted;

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

  _count = _tracker->buildSnapshot(_items, MAX_TRACKS + MAX_ANCHORS);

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

  if (_screen == Screen::Grid) drawGrid();
  else                         drawDetail();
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

void UIGrid::cycleGridIconMode()
{
  _gridMode = (GridIconMode)(((int)_gridMode + 1) % 3);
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
  playSound(600, 100);
}

void UIGrid::toggleMute()
{
  _muted = !_muted;
  playSound(600, 100); // plays only when unmuting; playSound() itself no-ops while muted
}

void UIGrid::resetAll()
{
  if (_tracker) _tracker->reset();

  _screen = Screen::Grid;
  _detail_index_valid = false;
  _sel_index_valid = false;

  _offset = 0;
  setSelectionSlot(0);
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
    default:
      break;
  }
}

void UIGrid::pollLongPress(uint32_t now_ms)
{
  if (_touch.held_button < 0 || _touch.long_fired) return;

  // Cancel if the finger drifted off the held button. M6: this is a one-way cancel --
  // clearing held_button here means a drift-off-then-back-on before release does NOT
  // re-arm the long-press timer. onRelease() still sees the release land back on the
  // original _touch.held target, so the gesture is intentionally downgraded to a normal
  // tap rather than either firing the long-press late or being dropped outright.
  const Hit cur = hitTest(_touch.x, _touch.y);
  if (cur.kind != HitKind::Bar || cur.id != _touch.held_button) {
    _touch.held_button = -1;
    return;
  }

  if ((now_ms - _touch.down_ms) >= LONG_PRESS_MS) {
    _touch.long_fired = true;
    onBarLongPress((BarButton)_touch.held_button);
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

    case BarButton::Watch:
      toggleEntityFlag(EntityFlags::Watching, true);
      break;

    case BarButton::Ignore:
      toggleEntityFlag(EntityFlags::Ignoring, true);
      break;

    case BarButton::Mute:
      toggleMute();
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
      break;
    case BarButton::Ignore:
      if (_tracker) _tracker->clearIgnorelist();
      break;
    case BarButton::Reset:
      resetAll();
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

  if (i < 5) return Rect{ i * BAR_BTN_W, BAR_Y, BAR_BTN_W, BAR_H };

  const int x = 5 * BAR_BTN_W + (i - 5) * BAR_PAGE_W;
  return Rect{ x, BAR_Y, BAR_PAGE_W, BAR_H };
}

float UIGrid::longPressProgress(uint32_t now_ms) const
{
  if (!_touch.down || _touch.held_button < 0 || _touch.long_fired) return 0.0f;
  const uint32_t elapsed = now_ms - _touch.down_ms;
  return clamp01((float)elapsed / (float)LONG_PRESS_MS);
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
      drawSmallTile(card, _items[idx]);

    if (slot == _sel_slot) {
      selCard = card;
    }
  }

  // Loading indicator under tiles until enough items collected
  drawLoadingIndicatorIfNeeded(layout().x0, layout().y0, layout().grid_w());

  // Draw selection ring around the selected card
  _spr->drawRect(selCard.x, selCard.y, selCard.w, selCard.h, C_YELLOW);
  _spr->drawRect(selCard.x - 1, selCard.y - 1, selCard.w + 2, selCard.h + 2, C_YELLOW);

  drawActionBar();

  pushFrame();
}

void UIGrid::drawLoadingIndicatorIfNeeded(int start_x, int start_y, int gridW)
{
  if (!_sprInit) return;
  if (_count >= std::min(LOADING_HIDE_COUNT, slots())) return;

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
  renderIcon1bit16(cx, cy, Icons::IconLoading_16x16[_loading_frame], C_LIGHT_GREY, true);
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
  const uint8_t borderColor = HasFlag(e.flags, EntityFlags::Watching) ? C_RED : C_DARK_GREY;

  _spr->fillRect(card.x, card.y, card.w, card.h, C_DARK_BLUE);
  _spr->drawRect(card.x, card.y, card.w, card.h, borderColor);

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
      case BarButton::Mute:
        if (_muted) { bg = C_LAVENDER; fg = C_YELLOW; }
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
    if ((b == BarButton::Watch || b == BarButton::Ignore || b == BarButton::Reset) &&
        _touch.down && _touch.held_button == (int8_t)b)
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
  _spr->setTextColor(C_LIGHT_GREY, C_BLACK);

  const EntityView* pe = getSelectedEntity();

  if (!pe) {
    _spr->setTextSize(2);
    _spr->setCursor(4, 4);
    _spr->print("Not found.");

    _spr->setTextColor(C_LIGHT_GREY, C_BLACK);
    _spr->setTextSize(1);

    _spr->setCursor(4, BAR_Y - 12);
    _spr->print("Tap to go back");

    drawActionBar();
    pushFrame();
    return;
  }

  const EntityView& e = *pe;

  // ---- Type icon + color (BT=blue, WiFi=green, AP=lavender) ----
  const uint8_t* iconData = Icons::Get16x16(typeToIconSymbol(e.kind));
  int iconColorIndex = typeToPicoColorIndex(e.kind);

  uint32_t id = HashMac32_Fnv1a(e.addr);

  bool isMacRandomized = IsMacRandomized(e.addr);
  std::string vendorStr = VendorToString(e.vendor);

  if (e.vendor != Vendor::Unknown) {
    iconData = Icons::Get16x16(e.vendor);
    iconColorIndex = Colors::VendorColorIndices[static_cast<int>(e.vendor)];
  }

  // ---- Retro name ----
  _icon.Reset(id);
  const std::string name = _icon.Name();

  // ---- Header requested layout ----
  renderIcon1bit16(4, 4, iconData, iconColorIndex, false);

  _spr->setTextSize(2);                 // name bigger
  _spr->setCursor(25, 5);
  _spr->printf("%s", name.c_str());

  _spr->setTextColor(C_WHITE, C_BLACK);
  _spr->setTextSize(1);

  int offX = 4;
  int offY = 28;

  char mac[18] = {};
  formatMac(e.addr, mac);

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

  // ---- Right side: avatar 48x48 top-right ----
  const int margin = 4;

  const int avatarW = 48; // renderDetailAvatar48() draws a fixed 48x48 avatar
  const int avatarX = _w - avatarW - margin;
  const int avatarY = margin;

  renderDetailAvatar48(avatarX, avatarY, id);

  // Footer
  _spr->setTextColor(C_LIGHT_GREY, C_BLACK);
  _spr->setCursor(4, BAR_Y - 12);
  _spr->print("Tap to go back");

  offY = BAR_Y - 12;

  // Right justified type
  const char* typeStr = typeToName(e.kind);
  _spr->setCursor(_w - 4 - (strlen(typeStr) * 6), offY);
  _spr->print(typeStr);

  offY -= 18;

  if (HasFlag(e.flags, EntityFlags::Watching)) {
    renderIcon1bit16(_w - 16 - 4, offY, Icons::Get16x16(Icons::IconSymbol::Watching), C_RED, false);
    offY -= 18;
  }
  else if (HasFlag(e.flags, EntityFlags::Ignoring)) {
    renderIcon1bit16(_w - 16 - 4, offY, Icons::Get16x16(Icons::IconSymbol::Ignoring), C_YELLOW, false);
    offY -= 18;
  }

  if (e.tracker_type != TrackerType::Unknown) {
    renderIcon1bit16(_w - 16 - 4, offY, Icons::Get16x16(Icons::IconSymbol::Tracker), C_YELLOW, false);
    offY -= 18;
  }

  if (e.glasses_type != GlassesType::Unknown) {
    renderIcon1bit16(_w - 16 - 4, offY, Icons::Get16x16(Icons::IconSymbol::Glasses), C_PINK, false);
    offY -= 18;
  }

  if (e.flock_type != FlockType::Unknown) {
    renderIcon1bit16(_w - 16 - 4, offY, Icons::Get16x16(Vendor::Flock), C_GREEN, false);
    offY -= 18;
  }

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
  }

  // bar1Value must be 0..1 based on RSSI (no dB text overlay)
  const float bar1 = rssiTo01(e.rssi);

  // bar2Value: keep score normalized as a useful second metric
  const float bar2 = clamp01((float)e.score / 100.0f);

  // If EntityView has MAC, replace here
  char mac[18] = {};
  formatMac(e.addr, mac);

  uint32_t id = HashMac32_Fnv1a(e.addr);

  const Icons::IconSymbol iconSymbol = typeToIconSymbol(e.kind);

  const std::uint8_t* largeIcon = e.vendor != Vendor::Unknown ? Icons::Get16x16(e.vendor) : Icons::Get16x16(iconSymbol);
  const uint8_t typeColor = typeToPicoColorIndex(e.kind);

  const std::uint8_t* small1Icon = Icons::Get8x8(Icons::IconSymbol::None);
  const std::uint8_t* small2Icon = Icons::Get8x8(Icons::IconSymbol::None);

  std::uint8_t bar1ColorIndex = C_BLUE;
  std::uint8_t bar2ColorIndex = C_LAVENDER;

  std::uint8_t largeIconColorIndex = C_BLUE;
  std::uint8_t smallIcon1ColorIndex = C_BLUE;
  std::uint8_t smallIcon2ColorIndex = C_BLUE;

  if (HasFlag(e.flags, EntityFlags::Watching))
  {
    small1Icon = Icons::Get8x8(Icons::IconSymbol::Watching);
    smallIcon1ColorIndex = C_RED;
  }
  else if (HasFlag(e.flags, EntityFlags::Ignoring))
  {
    small1Icon = Icons::Get8x8(Icons::IconSymbol::Ignoring);
    smallIcon1ColorIndex = C_YELLOW;
  }

  if (iconType == Icon::IconType::RetroAvatarWithMac)
  {
    small2Icon = Icons::Get8x8(iconSymbol);
    smallIcon2ColorIndex = typeColor;
  }
  else if (iconType == Icon::IconType::LargeIconWithMac)
  {
    if (e.vendor != Vendor::Unknown)
    {
      largeIconColorIndex = Colors::VendorColorIndices[static_cast<int>(e.vendor)];
      small2Icon = Icons::Get8x8(iconSymbol);
      smallIcon2ColorIndex = typeColor;
    }
    else
    {
      largeIconColorIndex = typeColor;
    }
  }

  if (e.tracker_type != TrackerType::Unknown)
  {
    small2Icon = Icons::Get8x8(Icons::IconSymbol::Tracker);
    smallIcon2ColorIndex = C_YELLOW;
  }

  if (e.glasses_type != GlassesType::Unknown)
  {
    small2Icon = Icons::Get8x8(Icons::IconSymbol::Glasses);
    smallIcon2ColorIndex = C_PINK;
  }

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

void UIGrid::renderDetailAvatar48(int dstX, int dstY, uint32_t id)
{
  // Render a 48x48 avatar at SCALE_4X into a Indexed4bppImage, then blit to sprite.
  static constexpr int aw = 48;
  static constexpr int ah = 48;

  _grid.Reset(aw, ah);

  _icon.Reset(id);
  _icon.DrawAvatar(_grid, 0, 0, SCALE_4X);

  _spr->pushImage(dstX, dstY, aw, ah, _grid.Raw().data(), lgfx::palette_4bit, Colors::Pico8Colors);
}

static void expand1bpp_to_4bpp_16x16(uint8_t* out4bpp, const uint8_t* in1bpp, uint8_t onIndex)
{
  // 16x16 @4bpp = 128 bytes (2 pixels/byte)
  // Assume MSB-first within each byte: bit 7 is x=0, bit 0 is x=7
  for (int y = 0; y < 16; ++y)
  {
    const uint8_t* row = in1bpp + y * 2; // 16px => 2 bytes/row
    for (int x = 0; x < 16; ++x)
    {
      const int byteIndex = x >> 3;
      const int bit = 7 - (x & 7);
      const bool on = (row[byteIndex] >> bit) & 1;

      const uint8_t idx = on ? (onIndex & 0x0F) : 0;

      const int p = y * 16 + x;
      uint8_t& b = out4bpp[p >> 1];
      if (p & 1) b = (b & 0xF0) | idx;        // low nibble
      else       b = (idx << 4) | (b & 0x0F); // high nibble
    }
  }
}

void UIGrid::renderIcon1bit16(int dstX, int dstY, const uint8_t* iconData, uint8_t picoColorIndex, bool transparent)
{
  static uint8_t tmp4bpp[16 * 16 / 2] = {};
  expand1bpp_to_4bpp_16x16(tmp4bpp, iconData, picoColorIndex);

  // Treat index 0 as transparent if your pushImage overload supports it:
  if (transparent)
    _spr->pushImage(dstX, dstY, 16, 16, tmp4bpp, C_BLACK, lgfx::palette_4bit, Colors::Pico8Colors);
  else
    _spr->pushImage(dstX, dstY, 16, 16, tmp4bpp, lgfx::palette_4bit, Colors::Pico8Colors);
}
