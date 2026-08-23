// UIDraw.cpp
#include "UIDraw.h"

#include "Colors.h"
#include "Icons.h"
#include "Indexed4bppImage.h"
#include "MacPrefixes.h"

#include <cstdio>

namespace UIDraw
{

// ------------------------------------------------------------
// data -> presentation
// ------------------------------------------------------------

float Clamp01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }

// Map RSSI (-95..-35) to 0..1
float RssiTo01(int rssiDbm)
{
    const float lo = -95.0f;
    const float hi = -35.0f;
    return Clamp01(((float)rssiDbm - lo) / (hi - lo));
}

uint32_t HashMac32_Fnv1a(const uint8_t addr[6])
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

void FormatMac(const uint8_t addr[6], char out[18])
{
    if (!addr || !out) return;

    static constexpr char kHex[] = "0123456789ABCDEF";

    int j = 0;
    for (int i = 0; i < 6; ++i)
    {
        const uint8_t b = addr[i];
        out[j++] = kHex[(b >> 4) & 0x0F];
        out[j++] = kHex[b & 0x0F];
        if (i != 5) out[j++] = ':';
    }
    out[j] = '\0';
}

void FormatMacCompact(const uint8_t addr[6], char out[16], bool randomized)
{
    if (!addr || !out) return;

    static constexpr char kHex[] = "0123456789ABCDEF";

    int j = 0;
    for (int i = 0; i < 6; ++i)
    {
        const uint8_t b = addr[i];
        out[j++] = kHex[(b >> 4) & 0x0F];
        out[j++] = kHex[b & 0x0F];
    }

    if (randomized)
    {
        out[j++] = ' ';
        out[j++] = 'R';
    }

    out[j] = '\0';
}

void FormatAge(uint32_t age_s, char out[8])
{
    if (!out) return;

    uint32_t v;
    char unit;

    if (age_s < 60) { v = age_s; unit = 's'; }
    else if (age_s < 3600) { v = age_s / 60; unit = 'm'; }
    else if (age_s < 86400) { v = age_s / 3600; unit = 'h'; }
    else { v = age_s / 86400; unit = 'd'; }

    std::snprintf(out, 8, "%lu%c", (unsigned long)v, unit);
}

Icons::IconSymbol KindSymbol(EntityKind kind)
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
uint8_t KindColor(EntityKind kind)
{
    switch (kind)
    {
        case EntityKind::BleAdv:      return C_BLUE;
        case EntityKind::WifiClient:  return C_GREEN;
        case EntityKind::WifiAp:      return C_ORANGE;
        default:                      return C_WHITE;
    }
}

const char* KindName(EntityKind kind)
{
    switch (kind)
    {
        case EntityKind::BleAdv:      return "BLE";
        case EntityKind::WifiClient:  return "WIFI";
        case EntityKind::WifiAp:      return "AP";
        default:                      return "UNK";
    }
}

DeviceCategory CategoryOf(const EntityView& e)
{
    if (e.flock_type != FlockType::Unknown) return DeviceCategory::Flock;
    if (e.glasses_type != GlassesType::Unknown) return DeviceCategory::SmartGlasses;
    if (e.tracker_type != TrackerType::Unknown) return DeviceCategory::BleTrackers;

    switch (e.kind)
    {
        case EntityKind::WifiAp:     return DeviceCategory::Routers;
        case EntityKind::WifiClient: return DeviceCategory::WifiDevices;
        case EntityKind::BleAdv:     return DeviceCategory::BleDevices;
        default:                     return DeviceCategory::BleDevices;
    }
}

void HeroIconAndColor(const EntityView& e, const uint8_t*& icon16, uint8_t& colorIdx)
{
    if (e.vendor != Vendor::Unknown)
    {
        icon16 = Icons::Get16x16(e.vendor);
        colorIdx = Colors::VendorColorIndices[static_cast<int>(e.vendor)];
    }
    else
    {
        icon16 = Icons::Get16x16(KindSymbol(e.kind));
        colorIdx = KindColor(e.kind);
    }
}

const char* VendorOrTypeLabel(const EntityView& e)
{
    if (e.vendor != Vendor::Unknown) return VendorToString(e.vendor);
    return KindName(e.kind);
}

int CollectBadges(const EntityView& e, Badge out[kMaxBadges])
{
    int n = 0;

    if (HasFlag(e.flags, EntityFlags::Watching))
    {
        out[n++] = { Icons::Get8x8(Icons::IconSymbol::Watching), Icons::Get16x16(Icons::IconSymbol::Watching), C_RED };
    }
    else if (HasFlag(e.flags, EntityFlags::Ignoring))
    {
        out[n++] = { Icons::Get8x8(Icons::IconSymbol::Ignoring), Icons::Get16x16(Icons::IconSymbol::Ignoring), C_YELLOW };
    }

    if (e.tracker_type != TrackerType::Unknown)
    {
        out[n++] = { Icons::Get8x8(Icons::IconSymbol::Tracker), Icons::Get16x16(Icons::IconSymbol::Tracker), C_YELLOW };
    }

    if (e.glasses_type != GlassesType::Unknown)
    {
        out[n++] = { Icons::Get8x8(Icons::IconSymbol::Glasses), Icons::Get16x16(Icons::IconSymbol::Glasses), C_PINK };
    }

    if (e.flock_type != FlockType::Unknown)
    {
        out[n++] = { Icons::Get8x8(Icons::IconSymbol::Flock), Icons::Get16x16(Icons::IconSymbol::Flock), C_GREEN };
    }

    return n;
}

// ------------------------------------------------------------
// text / bars
// ------------------------------------------------------------

void TextClipped(LGFX_Sprite& s, int x, int y, int maxW, uint8_t fg, uint8_t bg, const char* txt)
{
    if (!txt) return;

    int maxChars = maxW / 6;
    if (maxChars < 0) maxChars = 0;

    char buf[64];
    int cap = (int)sizeof(buf) - 1;
    int n = maxChars < cap ? maxChars : cap;

    int i = 0;
    for (; i < n && txt[i] != '\0'; ++i) buf[i] = txt[i];
    buf[i] = '\0';

    s.setTextSize(1);
    s.setTextColor(fg, bg);
    s.setTextDatum(lgfx::textdatum_t::top_left);
    s.drawString(buf, x, y);
    s.setTextDatum(lgfx::textdatum_t::top_left);
}

void HBar(LGFX_Sprite& s, const Rect& r, float v01, uint8_t fill, uint8_t trough)
{
    s.fillRect(r.x, r.y, r.w, r.h, trough);
    const int w = (int)(r.w * Clamp01(v01));
    if (w > 0) s.fillRect(r.x, r.y, w, r.h, fill);
}

// ------------------------------------------------------------
// 1bpp icon blit
// ------------------------------------------------------------

static void expand1bpp_to_4bpp_16x16(uint8_t* out4bpp, const uint8_t* in1bpp, uint8_t onIndex)
{
    // 16x16 @4bpp = 128 bytes (2 pixels per byte)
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

void Icon1bpp(LGFX_Sprite& s, int x, int y, const uint8_t* data, int srcW, int srcH,
              uint8_t colorIdx, bool transparent, int scale)
{
    if (scale == 1 && srcW == 16 && srcH == 16)
    {
        static uint8_t tmp4bpp[16 * 16 / 2] = {};
        expand1bpp_to_4bpp_16x16(tmp4bpp, data, colorIdx);

        if (transparent)
            s.pushImage(x, y, 16, 16, tmp4bpp, C_BLACK, lgfx::palette_4bit, Colors::Pico8Colors);
        else
            s.pushImage(x, y, 16, 16, tmp4bpp, lgfx::palette_4bit, Colors::Pico8Colors);

        return;
    }

    const int bytesPerRow = (srcW + 7) >> 3;

    if (!transparent)
        s.fillRect(x, y, srcW * scale, srcH * scale, C_BLACK);

    for (int py = 0; py < srcH; ++py)
    {
        const uint8_t* row = data + py * bytesPerRow;
        for (int px = 0; px < srcW; ++px)
        {
            const int byteIndex = px >> 3;
            const int bit = 7 - (px & 7);
            const bool on = (row[byteIndex] >> bit) & 1;
            if (!on) continue;

            s.fillRect(x + px * scale, y + py * scale, scale, scale, colorIdx);
        }
    }
}

// ------------------------------------------------------------
// avatar / hero
// ------------------------------------------------------------

void Avatar(LGFX_Sprite& s, Icon& icon, Indexed4bppImage& scratch, int x, int y, uint32_t id, int scale)
{
    const int sz = 12 * scale;

    scratch.Reset(sz, sz);

    icon.Reset(id);
    icon.DrawAvatar(scratch, 0, 0, scale);

    s.pushImage(x, y, sz, sz, scratch.Raw().data(), lgfx::palette_4bit, Colors::Pico8Colors);
}

void Hero(LGFX_Sprite& s, Icon& icon, Indexed4bppImage& scratch, int x, int y, int box,
          uint32_t id, bool useAvatar, const uint8_t* icon16, uint8_t colorIdx)
{
    if (useAvatar)
    {
        if (box == 32)
        {
            Avatar(s, icon, scratch, x + 4, y + 4, id, 2); // 24px centred in the 32px box
        }
        else
        {
            Avatar(s, icon, scratch, x, y, id, 4); // 48px, box == 48
        }
    }
    else
    {
        const int scale = box / 16; // 2 or 3
        Icon1bpp(s, x, y, icon16, 16, 16, colorIdx, /*transparent=*/true, scale);
    }
}

// ------------------------------------------------------------
// card chrome
// ------------------------------------------------------------

void CardFrame(LGFX_Sprite& s, const Rect& card, uint8_t fill, uint8_t border)
{
    s.fillRect(card.x, card.y, card.w, card.h, fill);
    s.drawRect(card.x, card.y, card.w, card.h, border);
}

void SelectionRing(LGFX_Sprite& s, const Rect& card, bool watched)
{
    s.drawRect(card.x - 1, card.y - 1, card.w + 2, card.h + 2, C_YELLOW);
    if (!watched)
    {
        s.drawRect(card.x, card.y, card.w, card.h, C_YELLOW);
    }
}

} // namespace UIDraw
