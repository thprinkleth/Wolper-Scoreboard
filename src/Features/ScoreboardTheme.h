#pragma once

#include <string>

#include "ext/imgui/imgui.h"
#include "src/Overlay/HudCard.h"
#include "src/ScoreboardState.h"

namespace ScoreboardTheme {
    // Neutrals match the menu's greys; only teams, ranks, and stats are tinted.
    inline const ImVec4 MutedText(0.63f, 0.63f, 0.66f, 1.00f);
    inline const ImVec4 TitleText(0.96f, 0.96f, 0.97f, 1.00f);
    inline const ImVec4 NameText(0.92f, 0.92f, 0.93f, 1.00f);
    inline const ImVec4 LocalNameText(0.46f, 0.78f, 1.00f, 1.00f);

    inline constexpr ImU32 Ally = HudCard::Ally;
    inline constexpr ImU32 Enemy = HudCard::Enemy;
    inline constexpr ImU32 Neutral = IM_COL32(232, 232, 236, 255);
    inline constexpr ImU32 Kills = HudCard::Kills;
    inline constexpr ImU32 Deaths = HudCard::Deaths;
    inline constexpr ImU32 Assists = HudCard::Assists;
    inline constexpr ImU32 Damage = HudCard::Damage;
    inline constexpr ImU32 Shielding = HudCard::Shielding;
    inline constexpr ImU32 Healing = HudCard::Healing;
    inline constexpr ImU32 Win = HudCard::Win;
    inline constexpr ImU32 Loss = HudCard::Loss;
    inline constexpr ImU32 Region = IM_COL32(91, 174, 255, 255);
    inline constexpr ImU32 Platform = IM_COL32(175, 175, 175, 255);
    // The stats site's marks for an account shared with a cheater and for queueing with cheaters.
    inline constexpr ImU32 SharedAccount = IM_COL32(250, 179, 135, 255);
    inline constexpr ImU32 QueuedWithCheaters = IM_COL32(249, 226, 175, 255);
    inline constexpr ImU32 BubbleFill = IM_COL32(255, 255, 255, 12);
    inline constexpr ImU32 BubbleBorder = IM_COL32(255, 255, 255, 28);
    inline constexpr ImU32 StripeFill = IM_COL32(255, 255, 255, 9);
    // Behind level markers drawn over loadout icons.
    inline constexpr ImU32 MarkerFill = IM_COL32(8, 10, 14, 215);

    struct ResolvedPalette {
        ImU32 panelBg = 0;
        ImU32 headerBg = 0;
        ImU32 dividerBg = 0;
        ImU32 rowEvenBg = 0;
        ImU32 rowOddBg = 0;
        ImU32 rowHoverBg = 0;
        ImU32 hairline = 0;
        ImU32 border = 0;
        ImU32 tabActiveBg = 0;
        ImU32 tabInactiveBg = 0;
        ImU32 slotFill = 0;
        ImU32 slotBorder = 0;
        ImU32 text = 0;
        ImU32 textMuted = 0;
        ImU32 textFaint = 0;
        ImU32 ally = 0;
        ImU32 enemy = 0;
        ImU32 local = 0;
        ImU32 bestStat = 0;
        bool colorizeStats = false;
    };

    ResolvedPalette ResolvePalette(const ScoreboardProduct::State& state, float opacityOverride = -1.0f);

    ImU32 Muted();
    ImU32 Party(int party);
    ImU32 Ping(int ping);
    ImU32 WinRate(int wins, int losses);

    struct Rank {
        std::string name;
        ImU32 color = Neutral;
    };

    Rank RankFor(int tier);
} // namespace ScoreboardTheme
