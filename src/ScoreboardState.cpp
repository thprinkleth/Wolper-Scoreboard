#include "ScoreboardState.h"

#include <cstring>

#include "src/Overlay/OverlayMenuTheme.h"

namespace ScoreboardProduct {
    State state;

    namespace {
        void SetRgb(float (&target)[3], const ImU32 color) {
            const ImVec4 unpacked = ImGui::ColorConvertU32ToFloat4(color);
            target[0] = unpacked.x;
            target[1] = unpacked.y;
            target[2] = unpacked.z;
        }
    } // namespace

    void SetTabName(ScoreboardTab& tab, std::string_view name) {
        if (name.size() >= sizeof(tab.name)) {
            std::size_t length = sizeof(tab.name) - 1;
            while (length > 0 && (static_cast<unsigned char>(name[length]) & 0xC0u) == 0x80u)
                --length;
            name = name.substr(0, length);
        }
        std::memcpy(tab.name, name.data(), name.size());
        tab.name[name.size()] = '\0';
    }

    ScoreboardTab MakeTab(const std::string_view name, const StatColumnList& columns) {
        ScoreboardTab tab;
        SetTabName(tab, name);
        tab.columns = columns;
        return tab;
    }

    std::vector<ScoreboardTab> TabsFromStatsColumns(const StatColumnList& stats) {
        return {MakeTab("Stats", stats), MakeTab("Loadouts", LoadoutColumnsFromStats(stats))};
    }

    std::vector<ScoreboardTab> DefaultTabs() {
        return {MakeTab("Stats", DefaultStatColumns()), MakeTab("Loadouts", DefaultLoadoutColumns())};
    }

    ColorPalette DefaultColors() {
        ColorPalette palette;
        SetRgb(palette.panelBg, IM_COL32(19, 22, 32, 255));
        SetRgb(palette.headerBg, IM_COL32(18, 21, 31, 255));
        SetRgb(palette.rowBg, IM_COL32(29, 31, 36, 255));
        SetRgb(palette.allyColor, IM_COL32(84, 146, 255, 255));
        SetRgb(palette.enemyColor, IM_COL32(224, 82, 96, 255));
        SetRgb(palette.localColor, IM_COL32(84, 146, 255, 255));
        SetRgb(palette.bestStatColor, IM_COL32(125, 162, 255, 255));
        palette.colorizeStats = true;
        return palette;
    }

    StatColumnList DefaultTabColumns(const int index) {
        const std::vector<ScoreboardTab> defaults = DefaultTabs();
        return index >= 0 && index < static_cast<int>(defaults.size()) ? defaults[index].columns : DefaultStatColumns();
    }

    ColorPalette PaletteForPreset(const ThemePreset preset) {
        ColorPalette palette;
        switch (preset) {
            case ThemePreset::TempestStats:
                // Default matches the Tempest Stats dark navy-slate aesthetic.
                break;
            case ThemePreset::Wolper:
                SetRgb(palette.panelBg, OverlayMenuTheme::Palette::WindowBg);
                SetRgb(palette.headerBg, OverlayMenuTheme::Palette::SidebarBg);
                SetRgb(palette.rowBg, OverlayMenuTheme::Palette::BoxBg);
                SetRgb(palette.allyColor, IM_COL32(69, 158, 255, 255));
                SetRgb(palette.enemyColor, IM_COL32(255, 87, 102, 255));
                SetRgb(palette.localColor, OverlayMenuTheme::Palette::Accent);
                SetRgb(palette.bestStatColor, OverlayMenuTheme::Palette::Accent);
                break;
            case ThemePreset::Midnight:
                palette.panelBg[0] = 0.047f;
                palette.panelBg[1] = 0.055f;
                palette.panelBg[2] = 0.078f;
                palette.headerBg[0] = 0.031f;
                palette.headerBg[1] = 0.035f;
                palette.headerBg[2] = 0.051f;
                palette.rowBg[0] = 0.071f;
                palette.rowBg[1] = 0.082f;
                palette.rowBg[2] = 0.114f;
                palette.allyColor[0] = 0.310f;
                palette.allyColor[1] = 0.620f;
                palette.allyColor[2] = 1.000f;
                palette.enemyColor[0] = 0.941f;
                palette.enemyColor[1] = 0.318f;
                palette.enemyColor[2] = 0.392f;
                palette.localColor[0] = 0.310f;
                palette.localColor[1] = 0.620f;
                palette.localColor[2] = 1.000f;
                palette.bestStatColor[0] = 0.541f;
                palette.bestStatColor[1] = 0.706f;
                palette.bestStatColor[2] = 1.000f;
                break;
            case ThemePreset::Custom:
                break;
        }
        return palette;
    }

    void ApplyThemePreset(State& target, const ThemePreset preset) {
        target.themePreset = preset;
        if (preset == ThemePreset::Custom) return;
        const bool colorizeStats = target.colors.colorizeStats;
        target.colors = PaletteForPreset(preset);
        target.colors.colorizeStats = colorizeStats;
    }

    void ResetCustomization(State& target) {
        target.scaleMode = DefaultScaleMode;
        target.customScale = DefaultCustomScale;
        target.widthScale = DefaultWidthScale;
        target.rowDensity = RowDensity::Compact;
        target.cornerRounding = DefaultCornerRounding;
        target.opacity = DefaultOpacity;
        target.themePreset = ThemePreset::Custom;
        target.colors = DefaultColors();
        target.teamTint = DefaultTeamTint;
        target.columnShades = {};
        target.position = {};
        target.teamStyle = TeamStyle::SideRail;
        target.showTeamAvgElo = true;
        target.showTeamTotals = false;
        target.allyTotalsAbove = false;
        target.enemyTotalsAbove = false;
        target.showMatchId = true;
        target.showCauterize = false;
        target.showPortraits = DefaultShowPortraits;
        target.showPassiveIcon = true;
        target.showPlatformIcon = true;
        target.showPartyBadges = true;
        target.showReportBadges = true;
        target.showPlayerElo = true;
        target.showLevel = true;
        target.showWinRate = true;
        target.showCareerKda = true;
        target.muteVisibility = MuteVisibility::OnHover;
        target.sortMode = DefaultSortMode;
        target.tabs = DefaultTabs();
        target.numberStyle = DefaultNumberStyle;
        target.highlightBest = false;
        target.showKdaRatio = true;
        target.showKillStreak = true;
        target.showDamageTaken = true;
        target.showSelfHealing = true;
        target.hideZeroHealShield = false;
        target.showLoadoutPlaceholders = true;
        target.highlightMaxCards = true;
    }
} // namespace ScoreboardProduct
