#pragma once

#include "src/Features/PlayerProfileClient.h"

// The opened player's profile and history beside the scoreboard, and a match from that
// history drawn by the live scoreboard itself, in its place and shape.
namespace ScoreboardProfileView {
    // Each panel fills the current window, which draws no background of its own.
    void DrawStats(const PlayerProfileClient::Snapshot& snapshot, float scale);
    void DrawHistory(const PlayerProfileClient::Snapshot& snapshot, float scale);
    void DrawMatchDetail(const PlayerProfileClient::Snapshot& snapshot, float width, float scale);
} // namespace ScoreboardProfileView
