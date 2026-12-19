#pragma once

#include <algorithm>
#include <string>

#include "ext/imgui/imgui.h"
#include "src/Features/ScoreboardDataStore.h"

// The 5.0.0 scoreboard: a title bar with the STATS / ITEMS switch, then each team's
// totals and table.
namespace ScoreboardLegacyView {
    // The in-game window at scale 1, padding included.
    inline constexpr float MaximumWidth = 1000.0f;
    inline const ImVec2 WindowPadding(18.0f, 16.0f);

    inline float WidthFor(const float displayWidth) {
        return std::min(MaximumWidth, std::max(420.0f, displayWidth - 28.0f));
    }

    // The window's height at scale 1 in the current font, padding included. Computed rather
    // than measured, so a size fitted to it does not feed back on itself.
    float NaturalHeight(const Scoreboard::Snapshot& snapshot);

    // Switches between the stats and items tabs; safe to call from the game thread.
    void ToggleTab();

    struct Selection {
        std::string playerId;
        // Shown when the profile panels have no room beside the scoreboard.
        bool showCloseButton = false;
    };

    // Draws at `scale` inside `width` pixels. Without `interactive`, rows open no
    // profile and show no mute buttons.
    void Draw(const Scoreboard::Snapshot& snapshot, const Selection& selection, float width, bool interactive, float scale = 1.0f);
} // namespace ScoreboardLegacyView
