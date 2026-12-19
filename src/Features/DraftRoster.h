#pragma once

#include "src/Features/ScoreboardDataStore.h"

// Only draft builds (WOLPER_SCOREBOARD_DRAFT) compile the lobby roster.
namespace DraftRoster {
#if WOLPER_SCOREBOARD_DRAFT
    // Prepares reading picks, before the first draft update.
    void EnsureInstalled();

    // Fills the snapshot with the draft lobby's members. A changed lobby
    // drops the profile prefetch roster and the selected profile.
    void Collect(Scoreboard::Snapshot& snapshot);

    void Reset();

    // Called when a match ends, before Reset: its lobby is never collected
    // again, even when the game still shows it at the next queue pop.
    void EndMatch();
#else
    inline void EnsureInstalled() {}
    inline void Collect(Scoreboard::Snapshot&) {}
    inline void Reset() {}
    inline void EndMatch() {}
#endif
} // namespace DraftRoster
