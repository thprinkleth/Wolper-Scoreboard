#pragma once

#include "src/Features/ScoreboardDataStore.h"
#include "src/Features/ScoreboardWidgets.h"

// Loadout icons for the live scoreboard, drawn at a given spot. With
// `describe`, hovering an icon shows its catalogue name and description,
// sized for the scoreboard's scale.
namespace ScoreboardLoadoutView {
    constexpr float SlotRowWidth(const int count, const float iconSize, const float gap) {
        return iconSize * static_cast<float>(count) + gap * static_cast<float>(count - 1);
    }

    inline constexpr float PassiveIconSize = 26.0f;

    void PassiveIcon(const Scoreboard::PlayerEntry& player, const ImVec2& minimum, float size, float scoreboardScale, bool describe);

    // Empty talent slots always stay blank (no placeholder).
    void TalentAt(const Scoreboard::PlayerEntry& player, const ImVec2& minimum, float iconSize, float scoreboardScale, bool describe);

    // Cards and items draw subtle slot placeholders when empty if `showPlaceholders` is true.
    void CardsAt(const Scoreboard::PlayerEntry& player, const ImVec2& minimum, float iconSize, float gap, float scoreboardScale, bool describe, bool showPlaceholders = true, bool highlightMaxCards = true);
    void ItemsAt(const Scoreboard::PlayerEntry& player, const ImVec2& minimum, float iconSize, float gap, float scoreboardScale, bool describe, bool showPlaceholders = true);
} // namespace ScoreboardLoadoutView
