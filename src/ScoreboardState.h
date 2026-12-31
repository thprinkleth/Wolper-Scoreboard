#pragma once

#include <array>
#include <atomic>
#include <string_view>
#include <vector>

#include "src/Input/InputBinding.h"
#include "src/Overlay/HudCard.h"
#include "src/Overlay/OverlayPlacement.h"

namespace ScoreboardProduct {
    enum class SortMode : int {
        None = 0,
        Kda = 1,
        Credits = 2,
        Damage = 3,
        Rating = 4,
    };

    inline constexpr int SortModeCount = 5;

    enum class StatColumn : int {
        Elo = 0,
        Talent = 1,
        Credits = 2,
        Kda = 3,
        Objective = 4,
        Damage = 5,
        Shielding = 6,
        Healing = 7,
        Ping = 8,
        Player = 9,
        Cards = 10,
        Items = 11,
        Rank = 12,
        HitRate = 13,
        HeadshotRate = 14,
    };

    inline constexpr int StatColumnCount = 15;

    struct StatColumnConfig {
        StatColumn id = StatColumn::Credits;
        bool visible = true;
        // Unscaled width the player dragged it to; 0 keeps the column's own.
        float width = 0.0f;
    };

    inline constexpr float MaximumColumnWidth = 510.0f;

    // Every column in its order on one tab, shown or not.
    using StatColumnList = std::array<StatColumnConfig, StatColumnCount>;

    // By StatColumn, on every tab: -1 darkens a column's cells fully, 1 lightens them, 0 leaves them.
    using ColumnShades = std::array<float, StatColumnCount>;

    inline constexpr int MaximumTabs = 6;
    // Bytes of a tab name, including the terminator.
    inline constexpr int TabNameCapacity = 16;

    struct ScoreboardTab {
        char name[TabNameCapacity]{};
        StatColumnList columns{};
    };

    // Legacy is the 5.0.0 scoreboard: two team tables at a fixed size, with no Customize.
    enum class LayoutStyle : int {
        Current = 0,
        Legacy = 1,
    };

    inline constexpr int LayoutStyleCount = 2;

    enum class ThemePreset : int {
        TempestStats = 0,
        Wolper = 1,
        Midnight = 2,
        Custom = 3,
    };

    inline constexpr int ThemePresetCount = 4;

    enum class ScaleMode : int {
        Auto = 0,
        Custom = 1,
    };

    inline constexpr int ScaleModeCount = 2;

    enum class RowDensity : int {
        Compact = 0,
        Standard = 1,
        Spacious = 2,
    };

    inline constexpr int RowDensityCount = 3;

    enum class TeamStyle : int {
        SideRail = 0,
        Banner = 1,
        Hidden = 2,
    };

    inline constexpr int TeamStyleCount = 3;

    enum class MuteVisibility : int {
        OnHover = 0,
        Always = 1,
        Hidden = 2,
    };

    inline constexpr int MuteVisibilityCount = 3;

    enum class NumberStyle : int {
        Thousands = 0,
        Compact = 1,
    };

    inline constexpr int NumberStyleCount = 2;

    struct ColorPalette {
        float panelBg[3]{HudCard::PanelRgb[0], HudCard::PanelRgb[1], HudCard::PanelRgb[2]};
        float headerBg[3]{HudCard::BandRgb[0], HudCard::BandRgb[1], HudCard::BandRgb[2]};
        float rowBg[3]{HudCard::RowRgb[0], HudCard::RowRgb[1], HudCard::RowRgb[2]};
        float allyColor[3]{0.329f, 0.573f, 1.000f};
        float enemyColor[3]{0.878f, 0.322f, 0.376f};
        float localColor[3]{0.329f, 0.573f, 1.000f};
        float bestStatColor[3]{0.490f, 0.635f, 1.000f};
        bool colorizeStats = false;
    };

    inline constexpr bool DefaultEnabled = true;
    inline constexpr bool DefaultBlurBehind = false;

    // Draft builds open the scoreboard during the draft, public ones with
    // non-cheater enemies redacted.
    inline constexpr bool EnableInDraft = WOLPER_SCOREBOARD_DRAFT != 0;
    inline constexpr bool RedactDraftEnemies = WOLPER_SCOREBOARD_DRAFT_REDACT_ENEMIES != 0;

    inline constexpr bool DefaultShowPortraits = true;
    inline constexpr SortMode DefaultSortMode = SortMode::Rating;
    inline constexpr float DefaultTeamTint = 0.66f;
    inline constexpr float DefaultOpacity = 0.96f;
    inline constexpr float MinimumOpacity = 0.35f;
    inline constexpr ScaleMode DefaultScaleMode = ScaleMode::Custom;
    inline constexpr float DefaultCustomScale = 1.38f;
    inline constexpr float MinimumScale = 0.65f;
    inline constexpr float MaximumScale = 1.65f;
    inline constexpr float DefaultWidthScale = 0.86f;
    inline constexpr NumberStyle DefaultNumberStyle = NumberStyle::Thousands;
    inline constexpr float MinimumWidthScale = 0.80f;
    inline constexpr float MaximumWidthScale = 1.35f;
    inline constexpr float DefaultCornerRounding = 10.0f;
    inline constexpr float MaximumCornerRounding = 18.0f;
    inline constexpr int DefaultToggleKey = InputBinding::Unbound;
    inline constexpr int DefaultHoldKey = VK_TAB;
    inline constexpr int DefaultSwitchTabKey = 'R';
    inline constexpr int DefaultUndoKey = InputBinding::Ctrl | 'Z';

    constexpr StatColumnList DefaultStatColumns() {
        return {{
            {StatColumn::Ping, true},
            {StatColumn::Elo, false},
            {StatColumn::Rank, false},
            {StatColumn::Talent, false},
            {StatColumn::Player, true},
            {StatColumn::Kda, true},
            {StatColumn::Damage, true},
            {StatColumn::HitRate, false},
            {StatColumn::HeadshotRate, false},
            {StatColumn::Healing, true},
            {StatColumn::Cards, false},
            {StatColumn::Items, false},
            {StatColumn::Shielding, true},
            {StatColumn::Credits, true},
            {StatColumn::Objective, true},
        }};
    }

    constexpr StatColumnList DefaultLoadoutColumns() {
        return {{
            {StatColumn::Ping, true},
            {StatColumn::Elo, false},
            {StatColumn::Rank, false},
            {StatColumn::Player, true},
            {StatColumn::Credits, false},
            {StatColumn::Kda, true},
            {StatColumn::Objective, false},
            {StatColumn::Damage, true},
            {StatColumn::HitRate, false},
            {StatColumn::HeadshotRate, false},
            {StatColumn::Talent, true},
            {StatColumn::Cards, true},
            {StatColumn::Shielding, false},
            {StatColumn::Healing, false},
            {StatColumn::Items, true},
        }};
    }

    // Layouts saved before tabs had their own columns showed the Stats tab's
    // Elo, Talent, K / D / A and Damage beside the cards and items on Loadouts.
    constexpr StatColumnList LoadoutColumnsFromStats(StatColumnList columns) {
        for (StatColumnConfig& column : columns) {
            switch (column.id) {
                case StatColumn::Player:
                case StatColumn::Cards:
                case StatColumn::Items:
                    column.visible = true;
                    break;
                case StatColumn::Elo:
                case StatColumn::Talent:
                case StatColumn::Kda:
                case StatColumn::Damage:
                    break;
                default:
                    column.visible = false;
                    break;
            }
        }
        return columns;
    }

    // Stats, then Loadouts.
    std::vector<ScoreboardTab> DefaultTabs();
    // A custom palette darker than the Tempest Stats preset, with colored stat numbers.
    ColorPalette DefaultColors();
    std::vector<ScoreboardTab> TabsFromStatsColumns(const StatColumnList& stats);
    // The columns a default tab at `index` starts with, or Stats' past the defaults.
    StatColumnList DefaultTabColumns(int index);
    ScoreboardTab MakeTab(std::string_view name, const StatColumnList& columns);
    // Cut to fit on a UTF-8 character boundary.
    void SetTabName(ScoreboardTab& tab, std::string_view name);

    struct State {
        std::atomic_bool visible{false};
        std::atomic_bool enabled{DefaultEnabled};
        std::atomic_bool previewOnScreen{false};
        std::atomic<LayoutStyle> layoutStyle{LayoutStyle::Current};
        // Blurs the match and hides the game's HUD while shown in a match, as the menu does.
        std::atomic_bool blurBehind{DefaultBlurBehind};

        // Size & position
        ScaleMode scaleMode = DefaultScaleMode;
        float customScale = DefaultCustomScale;
        float widthScale = DefaultWidthScale;
        RowDensity rowDensity = RowDensity::Compact;
        float cornerRounding = DefaultCornerRounding;
        float opacity = DefaultOpacity;
        // The screen center unless the player moved the scoreboard.
        OverlayPlacement::Spot position;

        // Theme & colors
        ThemePreset themePreset = ThemePreset::Custom;
        ColorPalette colors = DefaultColors();
        // How strongly each row takes its team's color, evenly across the row.
        float teamTint = DefaultTeamTint;
        ColumnShades columnShades{};

        // Layout & chrome
        TeamStyle teamStyle = TeamStyle::SideRail;
        bool showTeamAvgElo = true;
        bool showTeamTotals = false;
        // Each team's totals row sits above its players instead of below them.
        bool allyTotalsAbove = false;
        bool enemyTotalsAbove = false;
        bool showMatchId = true;
        bool showCauterize = false;

        // Player cell
        bool showPortraits = DefaultShowPortraits;
        bool showPassiveIcon = true;
        bool showPlatformIcon = true;
        bool showPartyBadges = true;
        bool showReportBadges = true;
        bool showPlayerElo = true;
        bool showLevel = true;
        bool showWinRate = true;
        bool showCareerKda = true;
        MuteVisibility muteVisibility = MuteVisibility::OnHover;

        // Stats view
        SortMode sortMode = DefaultSortMode;
        // Never empty; the switch key steps through them in order and wraps around.
        std::vector<ScoreboardTab> tabs = DefaultTabs();
        NumberStyle numberStyle = DefaultNumberStyle;
        bool highlightBest = false;
        bool showKdaRatio = true;
        bool showKillStreak = true;
        bool showDamageTaken = true;
        bool showSelfHealing = true;
        bool hideZeroHealShield = false;

        // Loadouts view
        bool showLoadoutPlaceholders = true;
        bool highlightMaxCards = true;

        // Keys
        std::atomic_int toggleKey{DefaultToggleKey};
        std::atomic_int holdKey{DefaultHoldKey};
        std::atomic_int switchTabKey{DefaultSwitchTabKey};
        int undoKey = DefaultUndoKey;
    };

    ColorPalette PaletteForPreset(ThemePreset preset);
    void ApplyThemePreset(State& target, ThemePreset preset);
    // Everything Customize edits, colors included.
    void ResetCustomization(State& target);

    extern State state;
} // namespace ScoreboardProduct
