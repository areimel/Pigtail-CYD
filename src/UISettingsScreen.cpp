// UISettingsScreen.cpp
#include "UISettingsScreen.h"

#include "Colors.h"
#include "UIDraw.h"

namespace UISettingsScreen {

namespace {

// Common chrome + text colours for a row given its pressed state.
// Matches drawActionBar's pressed style: fill C_LIGHT_GREY, fg C_BLACK.
struct RowStyle {
    uint8_t fill;
    uint8_t border;
    uint8_t fg;
};

RowStyle styleFor(bool pressed)
{
    RowStyle st;
    st.fill = pressed ? C_LIGHT_GREY : C_DARK_BLUE;
    st.border = C_DARK_GREY;
    st.fg = pressed ? C_BLACK : C_WHITE;
    return st;
}

Rect Inset1(const Rect& r) { return Rect{ r.x + 1, r.y + 1, r.w - 2, r.h - 2 }; }

void drawCheckboxRow(LGFX_Sprite& s, const Rect& r, bool pressed, bool checked, const char* label)
{
    const RowStyle st = styleFor(pressed);

    UIDraw::CardFrame(s, Inset1(r), st.fill, st.border);

    s.drawRect(r.x + 6, r.y + 7, 10, 10, st.fg);
    if (checked)
    {
        s.fillRect(r.x + 8, r.y + 9, 6, 6, C_YELLOW);
    }

    UIDraw::TextClipped(s, r.x + 22, r.y + 8, r.w - 24, st.fg, st.fill, label);
}

void drawCyclerRow(LGFX_Sprite& s, const Rect& r, bool pressed, const char* label, const char* value)
{
    const RowStyle st = styleFor(pressed);

    UIDraw::CardFrame(s, Inset1(r), st.fill, st.border);

    UIDraw::TextClipped(s, r.x + 6, r.y + 8, r.w / 2, st.fg, st.fill, label);

    s.setTextSize(1);
    s.setTextColor(C_YELLOW, st.fill);
    s.setTextDatum(lgfx::textdatum_t::middle_right);
    s.drawString(value, r.x + r.w - 6, r.y + r.h / 2);
    s.setTextDatum(lgfx::textdatum_t::top_left);
}

void drawWhitelistRow(LGFX_Sprite& s, const Rect& r, bool pressed, float lp_progress)
{
    const RowStyle st = styleFor(pressed);

    UIDraw::CardFrame(s, Inset1(r), st.fill, st.border);

    s.setTextSize(1);
    s.setTextColor(st.fg, st.fill);
    s.setTextDatum(lgfx::textdatum_t::middle_center);
    s.drawString("WHITELIST NEARBY (HOLD)", r.x + r.w / 2, r.y + r.h / 2);
    s.setTextDatum(lgfx::textdatum_t::top_left);

    if (lp_progress > 0.0f)
    {
        const int w = (int)(r.w * lp_progress);
        if (w > 0) s.fillRect(r.x, r.y, w, 2, C_RED);
    }
}

} // namespace

Rect RowRect(int id)
{
    if (id < 0 || id >= (int)Row::Count) return Rect{ 0, 0, 0, 0 };

    if (id <= 5)
    {
        const int vrow = id / 2;
        const int col = id % 2;
        const int x = (col == 0) ? 2 : 161;
        const int y = 14 + vrow * 24;
        return Rect{ x, y, 157, 24 };
    }

    const int vrow = 3 + (id - 6);
    const int y = 14 + vrow * 24;
    return Rect{ 2, y, 316, 24 };
}

int HitRow(uint16_t x, uint16_t y)
{
    for (int id = 0; id < (int)Row::Count; ++id)
    {
        const Rect r = RowRect(id);
        if ((int)x >= r.x && (int)x < r.x + r.w && (int)y >= r.y && (int)y < r.y + r.h) return id;
    }
    return -1;
}

void Draw(LGFX_Sprite& s, const State& st, int pressed_row, float lp_progress)
{
    // Category checkbox rows (0..5) — row id equals the DeviceCategory value.
    for (int id = 0; id <= (int)Row::CatFlock; ++id)
    {
        const Rect r = RowRect(id);
        const bool checked = (st.type_filter_mask & (1u << id)) != 0;
        drawCheckboxRow(s, r, pressed_row == id, checked, DeviceCategoryLabel((DeviceCategory)id));
    }

    {
        const int id = (int)Row::HideIgnored;
        drawCheckboxRow(s, RowRect(id), pressed_row == id, st.hide_ignored, "HIDE IGNORED");
    }
    {
        const int id = (int)Row::Mute;
        drawCheckboxRow(s, RowRect(id), pressed_row == id, st.muted, "MUTE");
    }
    {
        const int id = (int)Row::Refresh;
        drawCyclerRow(s, RowRect(id), pressed_row == id, "REFRESH", RefreshRateLabel(st.refresh));
    }
    {
        const int id = (int)Row::Rssi;
        drawCyclerRow(s, RowRect(id), pressed_row == id, "RSSI LIMIT", RssiThresholdLabel(st.rssi));
    }
    {
        const int id = (int)Row::WhitelistAll;
        drawWhitelistRow(s, RowRect(id), pressed_row == id, lp_progress);
    }
}

} // namespace UISettingsScreen
