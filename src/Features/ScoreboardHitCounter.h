#pragma once

#include "src/Features/ScoreboardCombatStats.h"
#include "src/Features/ScoreboardDataStore.h"
#include "src/Game/FireModes.h"
#include "src/Game/FlashEvents.h"

namespace SDK {
    class ATgPawn;
    class ATgRepInfo_Player;
} // namespace SDK

namespace Scoreboard {
    // Counts what one player's primary fire hits, from the flash events on their pawn. Game thread.
    class HitCounter {
    public:
        // Called on every read of the pawn with its new events, if any, and the match's clock.
        void Observe(ReadableMemory::RegionCache& memory, SDK::ATgPawn* pawn, const SDK::ATgRepInfo_Player* player, CombatStats::EventRange events, double time);

        const HitCounts& Counts() const {
            return counts_;
        }

    private:
        FireModes::RepeatedShots repeats_;
        FlashEvents::VolleyHits volleys_;
        HitCounts counts_;
        int weapon_ = 0;
        double readAt_ = 0.0;
    };
} // namespace Scoreboard
