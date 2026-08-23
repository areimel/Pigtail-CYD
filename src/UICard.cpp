#include "UICard.h"

#include <algorithm>
#include <cstdio>

#include "Colors.h"
#include "MacPrefixes.h"  // IsMacRandomized
#include "UIDraw.h"

namespace UICard {

CardStyle CardStyleFor(const EntityView& e)
{
    CardStyle st;
    st.fill = C_DARK_BLUE;
    st.border = C_DARK_GREY;
    st.textPrimary = C_WHITE;
    st.textSecondary = C_LIGHT_GREY;
    st.bar1 = C_BLUE;
    st.bar2 = C_ORANGE;
    st.barTrough = C_BLACK;
    st.dimmed = false;

    if (HasFlag(e.flags, EntityFlags::Watching))
    {
        st.border = C_RED;
    }

    if (HasFlag(e.flags, EntityFlags::Ignoring))
    {
        st.fill = C_BLACK;
        st.border = C_DARK_GREY;
        st.textPrimary = C_DARK_GREY;
        st.textSecondary = C_DARK_GREY;
        st.dimmed = true;
    }

    return st;
}

void DrawDeviceCard(LGFX_Sprite& s, Icon& icon, Indexed4bppImage& scratch,
                     const Rect& card, const CardLayout& L,
                     const EntityView& e, bool heroIsAvatar)
{
    const CardStyle st = CardStyleFor(e);

    // 1. chrome
    UIDraw::CardFrame(s, card, st.fill, st.border);

    // 2. hero
    const uint32_t id = UIDraw::HashMac32_Fnv1a(e.addr);
    icon.Reset(id);
    if (L.heroBox != 0 && L.hero.x != -1 && L.hero.y != -1)
    {
        const uint8_t* icon16 = nullptr;
        uint8_t color = 0;
        UIDraw::HeroIconAndColor(e, icon16, color);
        // Low-contrast icon colours (e.g. Microsoft/Sony) get bumped to a lighter grey
        // so the hero glyph stays visible against the card fill.
        if (color == C_DARK_GREY || color == C_BLACK)
        {
            color = C_LIGHT_GREY;
        }
        UIDraw::Hero(s, icon, scratch, card.x + L.hero.x, card.y + L.hero.y, L.heroBox,
                     id, heroIsAvatar, icon16, st.dimmed ? C_DARK_GREY : color);
    }

    // 3. name
    if (L.name.x != -1 && L.name.y != -1 && L.nameClipW != 0)
    {
        const std::string& name = icon.Name();
        UIDraw::TextClipped(s, card.x + L.name.x, card.y + L.name.y, L.nameClipW,
                             st.textPrimary, st.fill, name.c_str());
    }

    // 4. badges
    if (L.badgeMax != 0 && L.badge0.x != -1 && L.badge0.y != -1)
    {
        UIDraw::Badge b[UIDraw::kMaxBadges];
        const int n = UIDraw::CollectBadges(e, b);
        const int count = std::min(n, L.badgeMax);
        for (int i = 0; i < count; ++i)
        {
            UIDraw::Icon1bpp(s, card.x + L.badge0.x + i * L.badgePitch, card.y + L.badge0.y,
                              b[i].icon8, 8, 8, b[i].color, true, 1);
        }
    }

    // 5. bars
    if (L.bar1.w != 0 && L.bar1.h != 0)
    {
        UIDraw::HBar(s, {card.x + L.bar1.x, card.y + L.bar1.y, L.bar1.w, L.bar1.h},
                     st.dimmed ? 0.f : UIDraw::RssiTo01(e.rssi), st.bar1, st.barTrough);
    }
    if (L.bar2.w != 0 && L.bar2.h != 0)
    {
        UIDraw::HBar(s, {card.x + L.bar2.x, card.y + L.bar2.y, L.bar2.w, L.bar2.h},
                     st.dimmed ? 0.f : UIDraw::Clamp01(e.score / 100.f), st.bar2, st.barTrough);
    }

    // 6. vendor/type line
    if (L.vendor.x != -1 && L.vendor.y != -1 && L.vendorClipW != 0)
    {
        UIDraw::TextClipped(s, card.x + L.vendor.x, card.y + L.vendor.y, L.vendorClipW,
                             st.textSecondary, st.fill, UIDraw::VendorOrTypeLabel(e));
    }

    // 7. MAC (Large only)
    if (L.mac.x != -1 && L.mac.y != -1)
    {
        char mac[16];
        UIDraw::FormatMacCompact(e.addr, mac, IsMacRandomized(e.addr));
        UIDraw::TextClipped(s, card.x + L.mac.x, card.y + L.mac.y, 94, st.textSecondary, st.fill, mac);
    }

    // 8. stat lines (Large only)
    if (L.rssiTxt.x != -1 && L.rssiTxt.y != -1)
    {
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%ddBm", e.rssi);
        UIDraw::TextClipped(s, card.x + L.rssiTxt.x, card.y + L.rssiTxt.y, 42, st.textSecondary,
                             st.fill, buf);
    }
    if (L.scoreTxt.x != -1 && L.scoreTxt.y != -1)
    {
        char buf[16];
        std::snprintf(buf, sizeof(buf), "S:%d", (int)e.score);
        UIDraw::TextClipped(s, card.x + L.scoreTxt.x, card.y + L.scoreTxt.y, 42, st.textSecondary,
                             st.fill, buf);
    }
    if (L.ageTxt.x != -1 && L.ageTxt.y != -1)
    {
        char age[8];
        UIDraw::FormatAge(e.age_s, age);
        char buf[16];
        std::snprintf(buf, sizeof(buf), "T+%s", age);
        UIDraw::TextClipped(s, card.x + L.ageTxt.x, card.y + L.ageTxt.y, 42, st.textSecondary,
                             st.fill, buf);
    }
    if (L.winTxt.x != -1 && L.winTxt.y != -1)
    {
        char buf[16];
        std::snprintf(buf, sizeof(buf), "W:%lu", (unsigned long)e.seen_windows);
        UIDraw::TextClipped(s, card.x + L.winTxt.x, card.y + L.winTxt.y, 42, st.textSecondary,
                             st.fill, buf);
    }
}

} // namespace UICard
