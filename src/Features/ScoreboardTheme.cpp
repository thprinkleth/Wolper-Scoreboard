#include "ScoreboardTheme.h"

#include <algorithm>
#include <iterator>

#include "src/Overlay/UiColor.h"

namespace {
    constexpr ImU32 kEvenWinRate = IM_COL32(245, 166, 72, 255);

    float WinRatePercent(const int wins, const int losses) {
        const int total = std::max(0, wins) + std::max(0, losses);
        return total == 0 ? -1.0f : static_cast<float>(std::max(0, wins)) * 100.0f / static_cast<float>(total);
    }

    ImU32 RgbToU32(const float (&rgb)[3], const unsigned alpha = 255u) {
        return ImGui::ColorConvertFloat4ToU32(ImVec4(rgb[0], rgb[1], rgb[2], static_cast<float>(alpha) / 255.0f));
    }
} // namespace

namespace ScoreboardTheme {
    ResolvedPalette ResolvePalette(const ScoreboardProduct::State& state, const float opacityOverride) {
        const ScoreboardProduct::ColorPalette colors = state.themePreset == ScoreboardProduct::ThemePreset::Wolper ? ScoreboardProduct::PaletteForPreset(ScoreboardProduct::ThemePreset::Wolper) : state.colors;
        const float opacity = UiColor::Clamp01(opacityOverride >= 0.0f ? opacityOverride : state.opacity);
        const auto alphaByte = [opacity](const float base = 1.0f) { return static_cast<unsigned>(UiColor::Clamp01(opacity * base) * 255.0f); };

        ResolvedPalette out;
        out.panelBg = RgbToU32(colors.panelBg, alphaByte(1.0f));
        out.headerBg = RgbToU32(colors.headerBg, alphaByte(1.0f));
        out.dividerBg = UiColor::WithAlpha(UiColor::Lerp(out.headerBg, IM_COL32(8, 10, 16, 255), 0.25f), alphaByte(1.0f));

        const ImU32 rowBase = RgbToU32(colors.rowBg, 255u);
        out.rowEvenBg = UiColor::WithAlpha(rowBase, alphaByte(0.92f));
        out.rowOddBg = UiColor::WithAlpha(UiColor::Lerp(rowBase, out.panelBg, 0.55f), alphaByte(0.92f));
        out.rowHoverBg = UiColor::WithAlpha(UiColor::Lerp(rowBase, IM_COL32_WHITE, 0.07f), alphaByte(0.96f));

        out.hairline = IM_COL32(255, 255, 255, static_cast<unsigned>(16.0f * (0.4f + 0.6f * opacity)));
        out.border = IM_COL32(255, 255, 255, static_cast<unsigned>(26.0f * (0.4f + 0.6f * opacity)));
        out.tabActiveBg = UiColor::WithAlpha(UiColor::Lerp(rowBase, IM_COL32_WHITE, 0.06f), alphaByte(1.0f));
        out.tabInactiveBg = UiColor::WithAlpha(out.headerBg, alphaByte(0.88f));
        out.slotFill = IM_COL32(10, 13, 22, static_cast<unsigned>(165.0f * (0.5f + 0.5f * opacity)));
        out.slotBorder = IM_COL32(255, 255, 255, 28);

        out.text = IM_COL32(238, 241, 248, 255);
        out.textMuted = IM_COL32(142, 150, 171, 255);
        out.textFaint = IM_COL32(100, 108, 128, 255);

        out.ally = RgbToU32(colors.allyColor, 255u);
        out.enemy = RgbToU32(colors.enemyColor, 255u);
        out.local = RgbToU32(colors.localColor, 255u);
        out.bestStat = RgbToU32(colors.bestStatColor, 255u);
        out.colorizeStats = state.colors.colorizeStats;
        return out;
    }

    ImU32 Muted() {
        return ImGui::GetColorU32(MutedText);
    }

    ImU32 Party(const int party) {
        constexpr ImU32 colors[] = {
            IM_COL32(108, 203, 255, 255), IM_COL32(236, 146, 84, 255), IM_COL32(190, 132, 255, 255), IM_COL32(82, 222, 178, 255), IM_COL32(255, 126, 191, 255), IM_COL32(130, 151, 255, 255),
        };
        if (party <= 0) return Muted();
        return colors[static_cast<size_t>(party - 1) % std::size(colors)];
    }

    ImU32 Ping(const int ping) {
        if (ping <= 0) return IM_COL32(133, 139, 150, 255);
        if (ping < 60) return IM_COL32(120, 220, 140, 255);
        if (ping < 120) return IM_COL32(240, 205, 100, 255);
        return IM_COL32(255, 110, 120, 255);
    }

    ImU32 WinRate(const int wins, const int losses) {
        const float rate = WinRatePercent(wins, losses);
        if (rate < 0.0f) return Muted();
        if (rate < 50.0f) return Loss;
        if (rate <= 55.0f) return kEvenWinRate;
        return Win;
    }

    Rank RankFor(const int tier) {
        constexpr int kDivisionsPerRank = 5;
        constexpr int kMasterTier = 26;
        constexpr int kGrandmasterTier = 27;
        if (tier <= 0) return {"Unranked", Muted()};
        if (tier == kMasterTier) return {"Master", IM_COL32(185, 112, 255, 255)};
        if (tier == kGrandmasterTier) return {"Grandmaster", IM_COL32(255, 78, 105, 255)};
        if (tier > kGrandmasterTier) return {"Unknown", Muted()};

        constexpr const char* names[] = {"Bronze", "Silver", "Gold", "Platinum", "Diamond"};
        constexpr ImU32 colors[] = {IM_COL32(205, 127, 72, 255), IM_COL32(194, 204, 220, 255), IM_COL32(255, 205, 92, 255), IM_COL32(78, 214, 197, 255), IM_COL32(91, 174, 255, 255)};
        const int rankIndex = (tier - 1) / kDivisionsPerRank;
        const int division = kDivisionsPerRank - ((tier - 1) % kDivisionsPerRank);
        return {std::string(names[rankIndex]) + " " + std::to_string(division), colors[rankIndex]};
    }
} // namespace ScoreboardTheme
