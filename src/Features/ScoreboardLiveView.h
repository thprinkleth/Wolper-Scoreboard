#pragma once

#include <string>

#include "ext/imgui/imgui.h"
#include "src/Features/ScoreboardDataStore.h"

namespace ScoreboardLiveView {
    // An index into ScoreboardProduct::state.tabs, kept in range.
    int ActiveTab();
    void SetActiveTab(int index);
    // Steps to the next tab, from the last back to the first.
    void NextTab();
    bool IsDraggingColumn();

    struct Fit {
        float scale = 1.0f;
        float width = 0.0f;
    };

    // Scale and window width for the active scoreboard layout and user sizing.
    Fit FitToDisplay(const ImVec2& display, const Scoreboard::Snapshot& snapshot);
    // Fits the scoreboard cleanly inside a fixed-width preview container.
    Fit FitToWidth(float maxWidth, float maxScale = 0.85f);

    // Representative 5v5 match data for the lobby preview and placement.
    const Scoreboard::Snapshot& MockSnapshot();

    struct Selection {
        std::string playerId;
    };

    // A finished match from a player's history, drawn in the live scoreboard's place and shape.
    // Its snapshot's allies are the viewed player's team; columns a history does not keep are left out.
    struct History {
        // Nothing to show yet: every row is drawn empty, with `message` in each team's rows.
        bool placeholder = false;
        // Still reading, so the message turns a spinner.
        bool loading = false;
        std::string message;
        std::string detail;
        void (*retry)() = nullptr;
        void (*back)() = nullptr;
        // History ids outgrow the snapshot's 32-bit match id.
        std::string matchId;
        // As shown, e.g. "Nov 20".
        std::string date;
        bool resultKnown = false;
        bool won = false;
    };

    // Draws the scoreboard card at `scale` inside `width` pixels. When
    // `editMode` is true, headers, rails, and cells can be clicked or dragged
    // inline to customize the scoreboard in place.
    void Draw(const Scoreboard::Snapshot& snapshot, const Selection& selection, float width, float scale, bool allowProfileClick = true, bool editMode = false, const History* history = nullptr);
    // Renders any open inline-editor popups using normal (unscaled) menu styling.
    void DrawEditorPopups();
} // namespace ScoreboardLiveView
