#pragma once

// Updates the roster and queues throttled profile prefetching from the game thread.
void CollectScoreboardData();

// Counts the players' hits from now on if one of the columns shows them. Called on the game thread when the columns may
// have changed.
void UpdateHitCounting();

// Clears roster and selection state for a map transition.
void ResetScoreboardData();
