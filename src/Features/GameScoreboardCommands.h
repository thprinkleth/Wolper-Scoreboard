#pragma once

namespace GameScoreboardCommands {
    // While active, a game scoreboard command bound to the toggle or hold key
    // does nothing, on every key the game binds it to. Game thread only.
    void Update(bool active, int toggleBinding, int holdBinding);
} // namespace GameScoreboardCommands
