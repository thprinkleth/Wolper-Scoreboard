#pragma once

#include "ScoreboardDataStore.h"

namespace SDK {
    struct FString;
}

namespace ScoreboardMute {
    enum class Channel {
        Chat,
        Voice
    };

    // UI requests contain copied identities, never engine pointers.
    void QueueToggle(const Scoreboard::PlayerEntry& player, Channel channel);
    void BeginCollection();
    void UpdatePlayer(Scoreboard::PlayerEntry& player, const SDK::FString& name, int playerId);
    void Reset();
} // namespace ScoreboardMute
