#pragma once
#include <cstdint>
#include <LovyanGFX.hpp>
#include "Geometry.h"
#include "GridLayout.h"
#include "Icon.h"
#include "Track.h"

namespace UICard {

struct CardStyle {
  uint8_t fill, border, textPrimary, textSecondary, bar1, bar2, barTrough;
  bool dimmed; // ignored entity: bars drawn as empty troughs
};

// normal: fill C_DARK_BLUE, border C_DARK_GREY, textPrimary C_WHITE, textSecondary C_LIGHT_GREY,
//   bar1 C_BLUE, bar2 C_ORANGE, trough C_BLACK
// watched (EntityFlags::Watching): as normal but border C_RED
// ignored (EntityFlags::Ignoring): fill C_BLACK, border C_DARK_GREY, textPrimary & textSecondary
//   C_DARK_GREY, dimmed=true
CardStyle CardStyleFor(const EntityView& e);

// Draws one Medium/Large card into `card` (absolute sprite rect) using the card-relative layout `L`.
// Does NOT draw the selection ring. `scratch` is the caller's Indexed4bppImage used by UIDraw::Avatar.
void DrawDeviceCard(LGFX_Sprite& s, Icon& icon, Indexed4bppImage& scratch,
                     const Rect& card, const CardLayout& L,
                     const EntityView& e, bool heroIsAvatar);

} // namespace UICard
