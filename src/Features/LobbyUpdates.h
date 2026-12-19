#pragma once

#include <cstdint>
#include <optional>

#include "src/Features/ScoreboardDataStore.h"

// Lobby details read from the server's lobby updates, which the game only
// partly keeps: every member's level, matchmaking rating and party, enemies
// included.
namespace LobbyUpdates {
    // Hooks the match client's lobby messages once. Call from the game thread.
    void EnsureInstalled();

    // The player's entry in the current lobby, kept into its match.
    std::optional<Scoreboard::LobbyDetails> Details(int playerId);

    // The current lobby's match id, 0 before the first lobby with members.
    std::uint64_t LobbyId();
} // namespace LobbyUpdates
