#pragma once
#include "Geometry.h"
#include "UISettings.h"

// Grid layout engine for CYD display (320x240 landscape, 208px usable height).
// Each grid is a 2D array of "cards" (tiles) with a 1px black gutter between them.
// The gutter holds the selection ring; all coordinates in CardLayout are card-relative.
// Point{-1,-1} means that element is absent (off-card or doesn't exist for this grid size).

struct GridLayout {
  int cols, rows;
  int pitch_x, pitch_y;    // card_w + 2 (1px gutter on each side)
  int card_w, card_h;      // single card dimensions
  int x0, y0;              // top-left corner of slot 0's card (screen coordinates)

  constexpr int slots() const { return cols * rows; }
  constexpr int grid_w() const { return cols * pitch_x; }
  constexpr int grid_h() const { return rows * pitch_y; }
};

struct CardLayout {
  bool useIconComposite;          // true = Small: push existing 32x32 Icon composition at (1,1)
  Point hero;                     // top-left of hero image (32 or 48 px icon)
  int heroBox;                    // hero size: 32 or 48; 0 if absent
  Point name;                     // top-left of name text
  int nameClipW;                  // text clipping width; 0 if absent
  Point badge0;                   // top-left of first badge in row
  int badgePitch, badgeMax;       // spacing between badges and max count; 0 if absent
  Rect bar1, bar2;                // horizontal bars (RSSI, score); {0,0,0,0} if absent
  Point vendor;                   // top-left of vendor text
  int vendorClipW;                // vendor text clipping width; 0 if absent
  Point mac;                      // MAC address line
  Point rssiTxt, scoreTxt, ageTxt, winTxt;  // individual stat text fields
};

namespace {

// === GridLayout tables ===
static constexpr GridLayout kGridLayouts[3] = {
  // Small: 8x5, 36x36 pitch, 34x34 cards, (16,20)
  GridLayout{8, 5, 36, 36, 34, 34, 16, 20},
  // Medium: 4x3, 78x64 pitch, 76x62 cards, (4,14)
  GridLayout{4, 3, 78, 64, 76, 62, 4, 14},
  // Large: 3x2, 104x96 pitch, 102x94 cards, (4,14)
  GridLayout{3, 2, 104, 96, 102, 94, 4, 14},
};

// === CardLayout tables ===
static constexpr CardLayout kCardLayouts[3] = {
  // Small: only useIconComposite=true, all else absent/zero
  CardLayout{
    true,                                      // useIconComposite
    {-1, -1}, 0,                              // hero, heroBox
    {-1, -1}, 0,                              // name, nameClipW
    {-1, -1}, 0, 0,                           // badge0, badgePitch, badgeMax
    {0, 0, 0, 0}, {0, 0, 0, 0},               // bar1, bar2
    {-1, -1}, 0,                              // vendor, vendorClipW
    {-1, -1},                                 // mac
    {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}   // rssiTxt, scoreTxt, ageTxt, winTxt
  },
  // Medium
  CardLayout{
    false,                                     // useIconComposite
    {3, 13}, 32,                              // hero, heroBox
    {3, 3}, 70,                               // name, nameClipW
    {38, 13}, 9, 4,                           // badge0, badgePitch, badgeMax
    {38, 26, 34, 6}, {38, 35, 34, 6},         // bar1, bar2
    {3, 48}, 70,                              // vendor, vendorClipW
    {-1, -1},                                 // mac
    {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}   // rssiTxt, scoreTxt, ageTxt, winTxt
  },
  // Large
  CardLayout{
    false,                                     // useIconComposite
    {4, 13}, 48,                              // hero, heroBox
    {4, 3}, 57,                               // name, nameClipW
    {63, 3}, 9, 4,                            // badge0, badgePitch, badgeMax
    {4, 63, 94, 5}, {4, 69, 94, 5},           // bar1, bar2
    {4, 76}, 94,                              // vendor, vendorClipW
    {4, 85},                                  // mac
    {57, 14}, {57, 26}, {57, 38}, {57, 50}   // rssiTxt, scoreTxt, ageTxt, winTxt
  }
};

// === Validation static_asserts ===
// Small
static_assert(kGridLayouts[0].cols * kGridLayouts[0].pitch_x <= 320,
              "Small grid width exceeds 320px");
static_assert(kGridLayouts[0].y0 + kGridLayouts[0].rows * kGridLayouts[0].pitch_y <= 208,
              "Small grid height exceeds usable 208px");
static_assert(kGridLayouts[0].y0 >= 12,
              "Small grid y0 must be >= 12 (header band)");
static_assert(kGridLayouts[0].pitch_x - kGridLayouts[0].card_w == 2 &&
              kGridLayouts[0].pitch_y - kGridLayouts[0].card_h == 2,
              "Small grid: pitch must be card + 2");

// Medium
static_assert(kGridLayouts[1].cols * kGridLayouts[1].pitch_x <= 320,
              "Medium grid width exceeds 320px");
static_assert(kGridLayouts[1].y0 + kGridLayouts[1].rows * kGridLayouts[1].pitch_y <= 208,
              "Medium grid height exceeds usable 208px");
static_assert(kGridLayouts[1].y0 >= 12,
              "Medium grid y0 must be >= 12 (header band)");
static_assert(kGridLayouts[1].pitch_x - kGridLayouts[1].card_w == 2 &&
              kGridLayouts[1].pitch_y - kGridLayouts[1].card_h == 2,
              "Medium grid: pitch must be card + 2");

// Large
static_assert(kGridLayouts[2].cols * kGridLayouts[2].pitch_x <= 320,
              "Large grid width exceeds 320px");
static_assert(kGridLayouts[2].y0 + kGridLayouts[2].rows * kGridLayouts[2].pitch_y <= 208,
              "Large grid height exceeds usable 208px");
static_assert(kGridLayouts[2].y0 >= 12,
              "Large grid y0 must be >= 12 (header band)");
static_assert(kGridLayouts[2].pitch_x - kGridLayouts[2].card_w == 2 &&
              kGridLayouts[2].pitch_y - kGridLayouts[2].card_h == 2,
              "Large grid: pitch must be card + 2");

}  // anonymous namespace

inline const GridLayout& GridLayoutFor(GridSize s) {
  int idx = static_cast<int>(s);
  if (idx < 0 || idx >= 3) idx = 1;  // clamp to Medium
  return kGridLayouts[idx];
}

inline const CardLayout& CardLayoutFor(GridSize s) {
  int idx = static_cast<int>(s);
  if (idx < 0 || idx >= 3) idx = 1;  // clamp to Medium
  return kCardLayouts[idx];
}
