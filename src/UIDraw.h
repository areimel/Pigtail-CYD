// UIDraw.h
//
// Stateless drawing/formatting helpers shared by the Small tile path, the
// Medium/Large card renderer, and the Detail overlay. Ported faithfully from
// src/UIGrid.cpp (see that file's anonymous-namespace helpers, typeTo*()
// statics, renderGridIconToSprite(), renderDetailAvatar48(), and
// renderIcon1bit16()/expand1bpp_to_4bpp_16x16()).
//
// No heap allocation: everything here uses stack buffers or a single
// function-local static scratch buffer.
#pragma once

#include <cstdint>

#include <LovyanGFX.hpp>

#include "Geometry.h"
#include "Icon.h"
#include "Track.h"
#include "UISettings.h"

namespace UIDraw
{

// ---- text ----
// Draws `txt` with the sprite's current text size 1 (6x8 default font), top_left datum,
// truncated to at most maxW/6 characters (copy into a stack buffer, never heap). Restores datum to top_left.
void TextClipped(LGFX_Sprite& s, int x, int y, int maxW, uint8_t fg, uint8_t bg, const char* txt);

// ---- bars ----
// Horizontal bar: fills r with `trough`, then the left (r.w * clamp01(v01)) px with `fill`.
void HBar(LGFX_Sprite& s, const Rect& r, float v01, uint8_t fill, uint8_t trough);

// ---- 1bpp icon blit (MSB-first per byte, bytesPerRow = (srcW+7)>>3) ----
// scale==1 && srcW==16 && srcH==16: keep the existing fast path (expand into a static 128-byte 4bpp
// buffer and pushImage with/without transparent index 0, exactly like renderIcon1bit16 today).
// Otherwise: per set pixel, s.fillRect(x + px*scale, y + py*scale, scale, scale, color); if !transparent
// first fillRect the whole (srcW*scale x srcH*scale) area with index 0.
void Icon1bpp(LGFX_Sprite& s, int x, int y, const uint8_t* data, int srcW, int srcH,
              uint8_t colorIdx, bool transparent, int scale);

// ---- avatar / hero ----
// Renders the RetroAvatar for `id` at integer `scale` (12*scale px square) into `scratch`
// (scratch.Reset(12*scale, 12*scale); icon.Reset(id); icon.DrawAvatar(scratch,0,0,scale)) and pushImage
// to the sprite with the Pico-8 palette. Generalises UIGrid::renderDetailAvatar48.
void Avatar(LGFX_Sprite& s, Icon& icon, Indexed4bppImage& scratch, int x, int y, uint32_t id, int scale);

// Hero image in a square box of `box` px (32 or 48) at (x,y):
//   useAvatar: box 32 -> Avatar scale 2 (24px) centred (+4,+4); box 48 -> Avatar scale 4 (48px).
//   !useAvatar: 16x16 `icon16` via Icon1bpp at scale box/16 (2 or 3), transparent.
void Hero(LGFX_Sprite& s, Icon& icon, Indexed4bppImage& scratch, int x, int y, int box,
          uint32_t id, bool useAvatar, const uint8_t* icon16, uint8_t colorIdx);

// ---- card chrome ----
// fillRect(card, fill) then drawRect(card, border).
void CardFrame(LGFX_Sprite& s, const Rect& card, uint8_t fill, uint8_t border);
// 2px selection ring living in the gutter: drawRect(card grown by 1) in C_YELLOW and drawRect(card) in
// C_YELLOW — except when `watched`, where the inner drawRect(card) is left as-is (stays red) and only the
// outer ring is yellow.
void SelectionRing(LGFX_Sprite& s, const Rect& card, bool watched);

// ---- data -> presentation (no heap) ----
struct Badge { const uint8_t* icon8; const uint8_t* icon16; uint8_t color; };
constexpr int kMaxBadges = 4;
// Fills `out` in this order and returns the count: Watching (red eye, Icons Watching symbol) or Ignoring
// (yellow, Ignoring symbol) [at most one]; Tracker (C_YELLOW, Tracker symbol); Glasses (C_PINK, Glasses
// symbol); Flock (C_GREEN, IconSymbol::Flock for both 8x8 and 16x16).
int CollectBadges(const EntityView& e, Badge out[kMaxBadges]);

// Per-kind lookups (ported from UIGrid's typeToIconSymbol / typeToPicoColorIndex / typeToName).
Icons::IconSymbol KindSymbol(EntityKind k);
uint8_t           KindColor(EntityKind k);
const char*       KindName(EntityKind k);

// Exactly one category per device. Precedence: Flock > Glasses > Tracker > kind.
DeviceCategory CategoryOf(const EntityView& e);

// Vendor 16x16 icon + vendor colour when vendor known, else the kind symbol + kind colour
// (same rule as drawDetail lines ~866-877).
void HeroIconAndColor(const EntityView& e, const uint8_t*& icon16, uint8_t& colorIdx);

// VendorToString(e.vendor) when known, else KindName(e.kind).
const char* VendorOrTypeLabel(const EntityView& e);

void FormatMac(const uint8_t addr[6], char out[18]);                           // "AA:BB:CC:DD:EE:FF"
void FormatMacCompact(const uint8_t addr[6], char out[16], bool randomized);   // "AABBCCDDEEFF" + " R" if randomized
void FormatAge(uint32_t age_s, char out[8]);                                   // "45s" / "12m" / "3h" / "2d"
uint32_t HashMac32_Fnv1a(const uint8_t addr[6]);
float RssiTo01(int rssiDbm);
float Clamp01(float v);

} // namespace UIDraw
