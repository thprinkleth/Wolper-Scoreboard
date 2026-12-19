#pragma once

bool IsScoreboardVisible();
bool IsScoreboardInteractionActive();
bool HasDraftCheaterAlert();
void RenderScoreboardOverlay();

bool CanCustomizeScoreboard();

// Opens the scoreboard on screen at full scale with visible move, width,
// scale, and inline element controls. The caller closes the menu.
void BeginScoreboardCustomize();
bool IsScoreboardCustomizing();
bool ConsumeScoreboardCustomizeEnded();
