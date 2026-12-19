#pragma once

#include "src/Features/PlayerProfileClient.h"

// The 5.0.0 profile panels beside the legacy scoreboard, and its view of a past match.
namespace ScoreboardLegacyProfileView {
    void DrawStats(const PlayerProfileClient::Snapshot& snapshot);
    void DrawHistory(const PlayerProfileClient::Snapshot& snapshot);
    void DrawMatchDetail(const PlayerProfileClient::Snapshot& snapshot, float width);
} // namespace ScoreboardLegacyProfileView
