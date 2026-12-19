#pragma once

#include "ext/imgui/imgui.h"

// Table cells and panels of the 5.0.0 scoreboard and its profile panels. They draw in the
// current font; heights and the banner's insets are passed already scaled.
namespace ScoreboardLegacyWidgets {
    // Font size of the second line in paired headers and numbers.
    float SecondaryFontSize();

    void HeaderCell(const char* label, bool center);
    void PairedHeaderCell(const char* label, const char* secondaryLabel);
    // Row height that fits a paired header.
    float PairedHeaderRowHeight();

    void NumberCell(ImU32 color, const char* text, float contentHeight);
    // The value over a smaller second one, or "--" when the second is unknown.
    void PairedNumberCell(ImU32 color, long long value, long long secondaryValue, bool secondaryAvailable, float contentHeight);
    // Kill streaks this long get a second line, as the game's HUD shows them.
    inline constexpr int KillStreakMinimum = 5;
    void KdaCell(int kills, int deaths, int assists, float contentHeight, int killStreak = 0);

    void TeamBanner(const char* label, const char* summary, ImU32 accent, const ImVec4& accentText, float width, float height, float scale = 1.0f);

    void Bubble(const char* label, const char* value, float width, ImU32 valueColor, float height = 48.0f);
    void MetricBubble(const char* label, const char* value, ImU32 valueColor);
    void Attribution();
} // namespace ScoreboardLegacyWidgets
