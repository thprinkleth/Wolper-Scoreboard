#pragma once

// Adds the local player's team to the game's own champion-select screen: its
// mode label reads "Siege (Team 2)" instead of "Siege".
namespace LobbyTeamLabel {
    // Call from the game thread every frame of champion select.
    void Update();

    // Call when champion select starts.
    void Reset();
} // namespace LobbyTeamLabel
