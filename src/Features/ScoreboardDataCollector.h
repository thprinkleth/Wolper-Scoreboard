#pragma once

// Updates the roster and queues throttled profile prefetching from the game thread.
void CollectScoreboardData();

// Clears roster and selection state for a map transition.
void ResetScoreboardData();
