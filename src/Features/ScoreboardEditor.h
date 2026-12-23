#pragma once

#include <algorithm>
#include <cstddef>

#include "src/Overlay/UiWidgets.h"
#include "src/ScoreboardState.h"

// What the menu's page and the pop-ups of the in-place editor share.
namespace ScoreboardEditor {
    // Each option's name, in the order of its enum.
    inline constexpr const char* ThemeNames[ScoreboardProduct::ThemePresetCount] = {"Tempest Stats", "Wolper", "Midnight", "Custom"};
    inline constexpr const char* RowHeightNames[ScoreboardProduct::RowDensityCount] = {"Compact", "Standard", "Spacious"};
    inline constexpr const char* SortNames[ScoreboardProduct::SortModeCount] = {"None", "KDA", "Credits", "Damage", "Elo"};
    inline constexpr const char* NumberNames[ScoreboardProduct::NumberStyleCount] = {"115,658", "115.7k"};

    inline constexpr const char* TeamTintHelp = "How strongly each row takes its team's colour.";
    inline constexpr const char* BlurHelp = "Blurs the match and hides the game's HUD while the scoreboard is open, as the Wolper menu does.";
    inline constexpr const char* CauterizeHelp = "Shows the current 0%-90% anti-healing scale at the left of the footer.";

    void WritePercent(float share, char* buffer, std::size_t size);

    // Opens under `below` where the screen has room for `height`, or else on the side of `above`
    // and `below` with more of it, and scrolls when that is not enough.
    bool BeginPopup(const char* id, float width, float height, float left, float above, float below);

    // Ends groups that more follows, as far from it as rings under each other are.
    void EndGroups();

    // A titled choice of one from a few words, which stay in sight, so the scoreboard behind the
    // pop-up can be watched while it changes.
    template<typename Enum, int Count>
    bool WordChoice(const char* title, const char* const (&names)[Count], Enum& value) {
        int index = std::clamp(static_cast<int>(value), 0, Count - 1);
        UiWidgets::BeginRings(title);
        const bool changed = UiWidgets::RingWords("##words", names, Count, &index);
        UiWidgets::EndRings();
        if (changed) value = static_cast<Enum>(index);
        return changed;
    }

    // A color of the card. Changing one makes the theme the player's own.
    void ColorRing(const char* label, float (&rgb)[3]);
    void CardColorRings();
    void TeamColorRings();
    // Colored numbers and the mark on each column's best one.
    void NumberRings();
} // namespace ScoreboardEditor
