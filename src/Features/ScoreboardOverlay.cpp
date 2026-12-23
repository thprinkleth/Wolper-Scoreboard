#include "ScoreboardOverlay.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "ext/imgui/imgui.h"
#include "src/Features/PlayerProfileClient.h"
#include "src/Features/ScoreboardDataStore.h"
#include "src/Features/ScoreboardEditor.h"
#include "src/Features/ScoreboardLegacyProfileView.h"
#include "src/Features/ScoreboardLegacyView.h"
#include "src/Features/ScoreboardLiveView.h"
#include "src/Features/ScoreboardProfileView.h"
#include "src/Features/ScoreboardTheme.h"
#include "src/Features/ScoreboardWidgets.h"
#include "src/Game/GameContext.h"
#include "src/Input/InputBinding.h"
#include "src/Overlay/OverlayMenuTheme.h"
#include "src/Overlay/OverlayPlacement.h"
#include "src/Overlay/UiColor.h"
#include "src/Overlay/UiWidgets.h"
#include "src/ScoreboardShareCode.h"
#include "src/ScoreboardState.h"
#include "src/State/OverlayState.h"
#include "src/State/StreamerMode.h"

namespace {
    using namespace ScoreboardProduct;

    constexpr float kDrawerGap = 12.0f;
    constexpr float kDrawerMargin = 18.0f;
    // A side panel's widest and narrowest layout at scale 1; between them it takes
    // the room beside the scoreboard. Narrower still, its text shrinks down to this
    // share of the scoreboard's.
    constexpr float kDrawerBaseWidth = 300.0f;
    constexpr float kDrawerMinWidth = 170.0f;
    constexpr float kDrawerMinimumShare = 0.8f;
    // In-card at scale 1, the scoreboard's room before the panels narrow below
    // their widest.
    constexpr float kInlineScoreboardMinWidth = 400.0f;
    // The 5.0.0 panels: as wide as the room allows up to this, hidden below the
    // minimum.
    constexpr float kLegacyDrawerMaxWidth = 400.0f;
    constexpr float kLegacyDrawerMinWidth = 120.0f;
    constexpr float kLegacyDrawerHeight = 680.0f;
    constexpr auto kSelectionIdleTimeout = std::chrono::seconds(15);

    struct DrawerAnimation {
        std::shared_ptr<const PlayerProfileClient::Snapshot> snapshot;
        float progress = 0.0f;
        std::chrono::steady_clock::time_point lastVisibleAt;
        bool hasLastVisibleAt = false;
    };

    DrawerAnimation g_drawer;

    float g_scoreboardHeight = 0.0f;

    struct CustomizableSnapshot {
        ScaleMode scaleMode = ScaleMode::Auto;
        float customScale = DefaultCustomScale;
        float widthScale = DefaultWidthScale;
        RowDensity rowDensity = RowDensity::Standard;
        float cornerRounding = DefaultCornerRounding;
        float opacity = DefaultOpacity;
        OverlayPlacement::Spot position;
        ThemePreset themePreset = ThemePreset::TempestStats;
        ColorPalette colors;
        float teamTint = 0.0f;
        ColumnShades columnShades{};
        TeamStyle teamStyle = TeamStyle::SideRail;
        bool showTeamAvgElo = true;
        bool showTeamTotals = false;
        bool allyTotalsAbove = false;
        bool enemyTotalsAbove = false;
        bool showMatchId = true;
        bool showCauterize = false;
        bool showPlayerElo = true;
        bool showPortraits = DefaultShowPortraits;
        bool showPassiveIcon = true;
        bool showPlatformIcon = true;
        bool showPartyBadges = true;
        bool showReportBadges = true;
        bool showLevel = true;
        bool showWinRate = true;
        bool showCareerKda = true;
        MuteVisibility muteVisibility = MuteVisibility::OnHover;
        SortMode sortMode = DefaultSortMode;
        std::vector<ScoreboardTab> tabs = DefaultTabs();
        NumberStyle numberStyle = NumberStyle::Thousands;
        bool highlightBest = true;
        bool showKdaRatio = true;
        bool showKillStreak = true;
        bool showDamageTaken = true;
        bool showSelfHealing = true;
        bool hideZeroHealShield = false;
        bool showLoadoutPlaceholders = true;
        bool highlightMaxCards = true;
    };

    CustomizableSnapshot CaptureSnapshot(const State& s) {
        return {
            s.scaleMode,       s.customScale,      s.widthScale,      s.rowDensity,       s.cornerRounding, s.opacity,     s.position,      s.themePreset,    s.colors,   s.teamTint, s.columnShades, s.teamStyle,     s.showTeamAvgElo, s.showTeamTotals, s.allyTotalsAbove, s.enemyTotalsAbove, s.showMatchId,        s.showCauterize,           s.showPlayerElo,     s.showPortraits,
            s.showPassiveIcon, s.showPlatformIcon, s.showPartyBadges, s.showReportBadges, s.showLevel,      s.showWinRate, s.showCareerKda, s.muteVisibility, s.sortMode, s.tabs,     s.numberStyle,  s.highlightBest, s.showKdaRatio,   s.showKillStreak, s.showDamageTaken, s.showSelfHealing,  s.hideZeroHealShield, s.showLoadoutPlaceholders, s.highlightMaxCards,
        };
    }

    bool ColorRgbEqual(const float (&a)[3], const float (&b)[3]) {
        return a[0] == b[0] && a[1] == b[1] && a[2] == b[2];
    }

    bool TabsEqual(const std::vector<ScoreboardTab>& a, const std::vector<ScoreboardTab>& b) {
        if (a.size() != b.size()) return false;
        for (std::size_t tab = 0; tab < a.size(); ++tab) {
            if (std::strcmp(a[tab].name, b[tab].name) != 0) return false;
            for (int i = 0; i < StatColumnCount; ++i) {
                if (a[tab].columns[i].id != b[tab].columns[i].id || a[tab].columns[i].visible != b[tab].columns[i].visible) return false;
            }
        }
        return true;
    }

    bool SnapshotsEqual(const CustomizableSnapshot& a, const CustomizableSnapshot& b) {
        return TabsEqual(a.tabs, b.tabs) && a.scaleMode == b.scaleMode && a.customScale == b.customScale && a.widthScale == b.widthScale && a.rowDensity == b.rowDensity && a.cornerRounding == b.cornerRounding && a.opacity == b.opacity && a.position.x == b.position.x && a.position.y == b.position.y && a.themePreset == b.themePreset && ColorRgbEqual(a.colors.panelBg, b.colors.panelBg) &&
               ColorRgbEqual(a.colors.headerBg, b.colors.headerBg) && ColorRgbEqual(a.colors.rowBg, b.colors.rowBg) && ColorRgbEqual(a.colors.allyColor, b.colors.allyColor) && ColorRgbEqual(a.colors.enemyColor, b.colors.enemyColor) && ColorRgbEqual(a.colors.localColor, b.colors.localColor) && ColorRgbEqual(a.colors.bestStatColor, b.colors.bestStatColor) && a.colors.colorizeStats == b.colors.colorizeStats &&
               a.teamTint == b.teamTint && a.columnShades == b.columnShades && a.teamStyle == b.teamStyle && a.showTeamAvgElo == b.showTeamAvgElo && a.showTeamTotals == b.showTeamTotals && a.allyTotalsAbove == b.allyTotalsAbove && a.enemyTotalsAbove == b.enemyTotalsAbove && a.showMatchId == b.showMatchId && a.showCauterize == b.showCauterize && a.showPlayerElo == b.showPlayerElo &&
               a.showPortraits == b.showPortraits && a.showPassiveIcon == b.showPassiveIcon && a.showPlatformIcon == b.showPlatformIcon && a.showPartyBadges == b.showPartyBadges && a.showReportBadges == b.showReportBadges && a.showLevel == b.showLevel && a.showWinRate == b.showWinRate && a.showCareerKda == b.showCareerKda && a.muteVisibility == b.muteVisibility && a.sortMode == b.sortMode &&
               a.numberStyle == b.numberStyle && a.highlightBest == b.highlightBest && a.showKdaRatio == b.showKdaRatio && a.showKillStreak == b.showKillStreak && a.showDamageTaken == b.showDamageTaken && a.showSelfHealing == b.showSelfHealing && a.hideZeroHealShield == b.hideZeroHealShield && a.showLoadoutPlaceholders == b.showLoadoutPlaceholders && a.highlightMaxCards == b.highlightMaxCards;
    }

    void RestoreSnapshot(State& s, const CustomizableSnapshot& snap) {
        s.scaleMode = snap.scaleMode;
        s.customScale = snap.customScale;
        s.widthScale = snap.widthScale;
        s.rowDensity = snap.rowDensity;
        s.cornerRounding = snap.cornerRounding;
        s.opacity = snap.opacity;
        s.position = snap.position;
        s.themePreset = snap.themePreset;
        s.colors = snap.colors;
        s.teamTint = snap.teamTint;
        s.columnShades = snap.columnShades;
        s.teamStyle = snap.teamStyle;
        s.showTeamAvgElo = snap.showTeamAvgElo;
        s.showTeamTotals = snap.showTeamTotals;
        s.allyTotalsAbove = snap.allyTotalsAbove;
        s.enemyTotalsAbove = snap.enemyTotalsAbove;
        s.showMatchId = snap.showMatchId;
        s.showCauterize = snap.showCauterize;
        s.showPlayerElo = snap.showPlayerElo;
        s.showPortraits = snap.showPortraits;
        s.showPassiveIcon = snap.showPassiveIcon;
        s.showPlatformIcon = snap.showPlatformIcon;
        s.showPartyBadges = snap.showPartyBadges;
        s.showReportBadges = snap.showReportBadges;
        s.showLevel = snap.showLevel;
        s.showWinRate = snap.showWinRate;
        s.showCareerKda = snap.showCareerKda;
        s.muteVisibility = snap.muteVisibility;
        s.sortMode = snap.sortMode;
        s.tabs = snap.tabs;
        s.numberStyle = snap.numberStyle;
        s.highlightBest = snap.highlightBest;
        s.showKdaRatio = snap.showKdaRatio;
        s.showKillStreak = snap.showKillStreak;
        s.showDamageTaken = snap.showDamageTaken;
        s.showSelfHealing = snap.showSelfHealing;
        s.hideZeroHealShield = snap.hideZeroHealShield;
        s.showLoadoutPlaceholders = snap.showLoadoutPlaceholders;
        s.highlightMaxCards = snap.highlightMaxCards;
    }

    enum class CustomizeDrag {
        None,
        Move,
        Width,
        Scale,
    };

    struct CustomizeSession {
        std::atomic_bool active{false};
        std::atomic_bool ended{false};
        bool menuClosed = false;
        CustomizableSnapshot before;
        CustomizableSnapshot settled;
        std::vector<CustomizableSnapshot> history;
        CustomizeDrag drag = CustomizeDrag::None;
        char shareInput[256]{};
        bool shareEditing = false;
        const char* shareError = nullptr;
        ImVec2 dragStartMouse{};
        ImVec2 moveGrabOffset{};
        float dragStartValue = 1.0f;
        float dragBaseWidth = 1.0f;
        float dragBaseHeight = 1.0f;
        ImVec2 barSize{};
        ImVec2 popupBtnMin{};
        ImVec2 popupBtnMax{};
    };

    CustomizeSession g_customize;

    float EaseInOut(float value) {
        value = std::clamp(value, 0.0f, 1.0f);
        return value * value * (3.0f - 2.0f * value);
    }

    float Approach(float value, float target, float rate) {
        value += (target - value) * std::clamp(ImGui::GetIO().DeltaTime * rate, 0.0f, 1.0f);
        return std::abs(target - value) < 0.002f ? target : value;
    }

    // Too little room beside the scoreboard: its card splits into profile,
    // scoreboard and history, as the side panels would sit. The panels narrow
    // first; the scoreboard keeps what columns still fit.
    void DrawInlineProfile(const PlayerProfileClient::Snapshot& profile, const Scoreboard::Snapshot& live, const float width, const float scale, const bool interactive) {
        const float gap = kDrawerGap * scale;
        const float height = g_scoreboardHeight > 0.0f ? g_scoreboardHeight : 520.0f * scale;
        const float panelWidth = std::floor(std::clamp((width - kInlineScoreboardMinWidth * scale) * 0.5f - gap, kDrawerMinWidth * scale, kDrawerBaseWidth * scale));
        const float scoreboardWidth = std::max(1.0f, width - (panelWidth + gap) * 2.0f);
        constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
        if (ImGui::BeginChild("##inlineStats", ImVec2(panelWidth, height), ImGuiChildFlags_None, flags)) ScoreboardProfileView::DrawStats(profile, scale);
        ImGui::EndChild();
        ImGui::SameLine(0.0f, gap);
        if (ImGui::BeginChild("##inlineScoreboard", ImVec2(scoreboardWidth, height), ImGuiChildFlags_None, flags)) ScoreboardLiveView::Draw(live, {profile.playerId}, scoreboardWidth, scale, interactive, false);
        ImGui::EndChild();
        ImGui::SameLine(0.0f, gap);
        if (ImGui::BeginChild("##inlineHistory", ImVec2(panelWidth, height), ImGuiChildFlags_None, flags)) ScoreboardProfileView::DrawHistory(profile, scale);
        ImGui::EndChild();
    }

    struct ScreenRect {
        ImVec2 min;
        ImVec2 max;

        [[nodiscard]] bool Contains(const ImVec2& point) const {
            return point.x >= min.x && point.y >= min.y && point.x < max.x && point.y < max.y;
        }
    };

    // Where this frame drew the profile's side panels, so a click elsewhere can
    // close it.
    std::vector<ScreenRect> g_drawerRects;

    // The current panel draws its own card, as the scoreboard does; a legacy panel
    // sits on the window's background.
    template<typename Draw>
    void DrawerWindow(const char* id, float x, float centerY, const ImVec2& size, float alpha, ImGuiWindowFlags flags, bool legacy, Draw&& draw) {
        ImGui::SetNextWindowPos(ImVec2(x, centerY), ImGuiCond_Always, ImVec2(0.0f, 0.5f));
        ImGui::SetNextWindowSize(size, ImGuiCond_Always);
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);
        if (legacy) {
            UiWidgets::PushHudStyle(nullptr, state.opacity, ImVec2(13.0f, 12.0f));
        } else {
            UiWidgets::PushHudStyle(nullptr, 0.0f, ImVec2(0.0f, 0.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
            flags |= ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
        }
        if (ImGui::Begin(id, nullptr, flags)) {
            const ImVec2 position = ImGui::GetWindowPos();
            g_drawerRects.push_back({position, ImVec2(position.x + ImGui::GetWindowWidth(), position.y + ImGui::GetWindowHeight())});
            draw();
        }
        ImGui::End();
        if (!legacy) ImGui::PopStyleVar();
        UiWidgets::PopHudStyle();
        ImGui::PopStyleVar();
    }

    void RenderProfileDrawers(const PlayerProfileClient::Snapshot& snapshot, const ImVec2& display, const ImVec2& scoreboardCenter, float scoreboardWidth, float scale, float drawerWidth, float transition, bool interactive, bool legacy) {
        const float alpha = std::clamp((transition - 0.03f) / 0.70f, 0.0f, 1.0f);
        if (alpha <= 0.0f) return;

        // As tall as the scoreboard, so the three cards line up; legacy panels keep
        // their own height.
        const float maximumHeight = std::max(120.0f, display.y - 40.0f);
        const ImVec2 size(drawerWidth, legacy ? std::min(kLegacyDrawerHeight, maximumHeight) : std::min(std::max(g_scoreboardHeight, 320.0f * scale), maximumHeight));
        const float eased = OverlayMenuTheme::ReduceMotion() ? 1.0f : EaseInOut(transition);
        const float leftX = std::lerp(-drawerWidth, scoreboardCenter.x - scoreboardWidth * 0.5f - kDrawerGap - drawerWidth, eased);
        const float rightX = std::lerp(display.x, scoreboardCenter.x + scoreboardWidth * 0.5f + kDrawerGap, eased);
        const float centerY = std::max(size.y * 0.5f, std::min(scoreboardCenter.y, display.y - size.y * 0.5f));

        ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing;
        if (!interactive) flags |= ImGuiWindowFlags_NoInputs;

        if (legacy) {
            DrawerWindow("##WolperLegacyStatsDrawer", leftX, centerY, size, alpha, flags, true, [&] { ScoreboardLegacyProfileView::DrawStats(snapshot); });
            DrawerWindow("##WolperLegacyHistoryDrawer", rightX, centerY, size, alpha, flags, true, [&] { ScoreboardLegacyProfileView::DrawHistory(snapshot); });
            return;
        }
        DrawerWindow("##WolperPlayerStatsDrawer", leftX, centerY, size, alpha, flags, false, [&] { ScoreboardProfileView::DrawStats(snapshot, scale); });
        DrawerWindow("##WolperPlayerHistoryDrawer", rightX, centerY, size, alpha, flags, false, [&] { ScoreboardProfileView::DrawHistory(snapshot, scale); });
    }

    void ExpireIdleSelection() {
        const auto now = std::chrono::steady_clock::now();
        if (g_drawer.hasLastVisibleAt && now - g_drawer.lastVisibleAt >= kSelectionIdleTimeout) {
            PlayerProfileClient::ClearSelection();
            g_drawer.snapshot.reset();
            g_drawer.progress = 0.0f;
        }
        g_drawer.lastVisibleAt = now;
        g_drawer.hasLastVisibleAt = true;
    }

    // The scoreboard and the match view draw their own cards.
    void PushScoreboardStyle() {
        UiWidgets::PushHudStyle(nullptr, 0.0f, ImVec2(0.0f, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(10.0f, ScoreboardWidgets::RowVerticalPad));
    }

    void PopScoreboardStyle() {
        ImGui::PopStyleVar(2);
        UiWidgets::PopHudStyle();
    }

    void WriteScale(const float scale, char* buffer, const std::size_t size) {
        std::snprintf(buffer, size, "%.2fx", scale);
    }

    void WriteRadius(const float radius, char* buffer, const std::size_t size) {
        std::snprintf(buffer, size, "%.0f px", radius);
    }

    void ThemeEditor() {
        int theme = std::clamp(static_cast<int>(state.themePreset), 0, ThemePresetCount - 1);
        UiWidgets::BeginRings("Theme");
        if (UiWidgets::RingWords("##theme", ScoreboardEditor::ThemeNames, ThemePresetCount, &theme)) ApplyThemePreset(state, static_cast<ThemePreset>(theme));
        UiWidgets::EndRings();
        ScoreboardEditor::WordChoice("Numbers", ScoreboardEditor::NumberNames, state.numberStyle);

        const float fontSize = ImGui::GetFontSize();
        UiWidgets::BeginGroups(2, fontSize * 10.0f);
        UiWidgets::BeginRings("Card");
        ScoreboardEditor::CardColorRings();
        UiWidgets::EndRings();
        UiWidgets::BeginRings("Teams");
        ScoreboardEditor::TeamColorRings();
        UiWidgets::EndRings();
        UiWidgets::BeginRings("In the table");
        ScoreboardEditor::NumberRings();
        UiWidgets::EndRings();
        UiWidgets::BeginRings("");
        UiWidgets::BeginDials(1);
        UiWidgets::DialAmount("teamTint", "Team tint", &state.teamTint, 0.0f, 1.0f, ScoreboardEditor::WritePercent, ScoreboardEditor::TeamTintHelp);
        UiWidgets::EndDials();
        UiWidgets::EndRings();
        UiWidgets::EndGroups();
    }

    void SizeEditor() {
        UiWidgets::BeginDials(4, true);
        ImGui::BeginDisabled(state.scaleMode != ScaleMode::Custom);
        UiWidgets::DialAmount("scale", "Size", &state.customScale, MinimumScale, MaximumScale, WriteScale);
        ImGui::EndDisabled();
        UiWidgets::DialAmount("width", "Table width", &state.widthScale, MinimumWidthScale, MaximumWidthScale, WriteScale);
        UiWidgets::DialAmount("rounding", "Corners", &state.cornerRounding, 0.0f, MaximumCornerRounding, WriteRadius);
        UiWidgets::DialAmount("opacity", "Opacity", &state.opacity, MinimumOpacity, 1.0f, ScoreboardEditor::WritePercent);
        UiWidgets::EndDials();
        ImGui::Dummy(ImVec2(0.0f, 0.0f));

        static constexpr const char* kSizes[ScaleModeCount] = {"Fits the screen", "As set above"};
        ScoreboardEditor::WordChoice("Size", kSizes, state.scaleMode);
        static constexpr const char* kPlaces[] = {"Top", "Centre", "Bottom"};
        int place = state.position.y < 0.38f ? 0 : (state.position.y > 0.62f ? 2 : 1);
        if (ScoreboardEditor::WordChoice("Place on screen", kPlaces, place)) {
            state.position.x = 0.5f;
            state.position.y = place == 0 ? 0.24f : (place == 2 ? 0.76f : 0.5f);
        }
        ScoreboardEditor::WordChoice("Row height", ScoreboardEditor::RowHeightNames, state.rowDensity);
        ScoreboardEditor::WordChoice("Sort by", ScoreboardEditor::SortNames, state.sortMode);

        UiWidgets::BeginGroups(2, ImGui::GetFontSize() * 10.0f);
        UiWidgets::BeginRings("Under the name");
        UiWidgets::RingSwitch("Elo", &state.showPlayerElo);
        UiWidgets::EndRings();
        UiWidgets::BeginRings("Behind it");
        bool blurBehind = state.blurBehind.load(std::memory_order_relaxed);
        if (UiWidgets::RingSwitch("Blur the game", &blurBehind, ScoreboardEditor::BlurHelp)) state.blurBehind.store(blurBehind, std::memory_order_relaxed);
        UiWidgets::EndRings();
        UiWidgets::EndGroups();
    }

    void TabsEditor() {
        const int tabIndex = ScoreboardLiveView::ActiveTab();
        const int tabCount = static_cast<int>(state.tabs.size());
        const float actionsWidth = UiWidgets::SmallButtonWidth("Remove") + UiWidgets::SmallButtonWidth("Add a copy") + ImGui::GetStyle().ItemSpacing.x;
        UiWidgets::TitleLine("Tab", actionsWidth);
        ImGui::BeginDisabled(tabCount <= 1);
        const bool remove = UiWidgets::SmallButton("Remove");
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(tabCount >= MaximumTabs);
        const bool add = UiWidgets::SmallButton("Add a copy");
        ImGui::EndDisabled();
        UiWidgets::TextField("##custTabName", "Tab name", state.tabs[tabIndex].name, sizeof(state.tabs[tabIndex].name), 0, -1.0f);
        ImGui::Dummy(ImVec2(0.0f, 0.0f));

        UiWidgets::BeginGroups(2, ImGui::GetFontSize() * 10.0f);
        UiWidgets::BeginRings("Columns");
        ScoreboardLiveView::DrawColumnSwitches();
        UiWidgets::EndRings();
        UiWidgets::BeginRings("In the columns");
        UiWidgets::RingSwitch("Damage taken", &state.showDamageTaken, "Shown under Damage. Estimated from the game's per-life average.");
        UiWidgets::RingSwitch("Self healing", &state.showSelfHealing, "Shown under Healing. Counts the healing seen since the scoreboard was turned on.");
        UiWidgets::EndRings();
        UiWidgets::BeginRings("Around them");
        UiWidgets::RingSwitch("Team totals", &state.showTeamTotals, "A summary row for each team. Drag one on the scoreboard to put it above or below its team.");
        UiWidgets::RingSwitch("Cauterize scale", &state.showCauterize, ScoreboardEditor::CauterizeHelp);
        UiWidgets::EndRings();
        UiWidgets::BeginRings("");
        if (UiWidgets::SmallButton("Reset columns")) state.tabs[tabIndex].columns = DefaultTabColumns(tabIndex);
        UiWidgets::EndRings();
        UiWidgets::EndGroups();

        if (remove) {
            state.tabs.erase(state.tabs.begin() + tabIndex);
            ScoreboardLiveView::SetActiveTab(std::min(tabIndex, tabCount - 2));
        } else if (add) {
            char name[TabNameCapacity];
            std::snprintf(name, sizeof(name), "Tab %d", tabCount + 1);
            const StatColumnList columns = state.tabs[tabIndex].columns;
            state.tabs.push_back(MakeTab(name, columns));
            ScoreboardLiveView::SetActiveTab(tabCount);
        }
    }

    void ShareEditor() {
        if (!g_customize.shareEditing) {
            const std::string encoded = ShareCode::Encode(state);
            std::snprintf(g_customize.shareInput, sizeof(g_customize.shareInput), "%s", encoded.c_str());
            g_customize.shareError = nullptr;
        }
        UiWidgets::TitleLine("Share code", UiWidgets::SmallButtonWidth("Copy"));
        if (UiWidgets::SmallButton("Copy")) {
            const std::string encoded = ShareCode::Encode(state);
            ImGui::SetClipboardText(encoded.c_str());
        }
        const bool edited = UiWidgets::TextField("##custShareCode", "WOLPER-SB-...", g_customize.shareInput, sizeof(g_customize.shareInput), ImGuiInputTextFlags_AutoSelectAll, -1.0f);
        g_customize.shareEditing = ImGui::IsItemActive();
        if (edited) g_customize.shareError = g_customize.shareInput[0] != '\0' ? ShareCode::Decode(g_customize.shareInput, state).error : nullptr;
        ImGui::PushStyleColor(ImGuiCol_Text, g_customize.shareError ? OverlayMenuTheme::Palette::Danger : OverlayMenuTheme::Palette::TextMuted);
        ImGui::TextUnformatted(g_customize.shareError ? g_customize.shareError : "Paste someone else's code over it to take their layout.");
        ImGui::PopStyleColor();
    }

    // Draw onto the scoreboard window's own drawlist with full-screen clipping so
    // popups and the customize control bar always layer cleanly above the outline.
    void DrawCustomizeFrameAndHandles(ImDrawList* draw, const ImVec2& panelMin, const ImVec2& panelMax, const float currentScale) {
        draw->PushClipRectFullScreen();
        ImGuiIO& io = ImGui::GetIO();
        const float outset = 6.0f;
        const ImVec2 frameMin(panelMin.x - outset, panelMin.y - outset);
        const ImVec2 frameMax(panelMax.x + outset, panelMax.y + outset);
        const ImU32 accent = OverlayMenuTheme::Palette::Accent;
        const ImU32 rimColor = UiColor::WithAlpha(accent, 145);

        draw->AddRect(frameMin, frameMax, rimColor, state.cornerRounding + outset, 0, 1.5f);

        // 1. Top center move grip pill
        const float moveW = 128.0f;
        const float moveH = 22.0f;
        const ImVec2 moveMin((frameMin.x + frameMax.x - moveW) * 0.5f, frameMin.y - moveH * 0.5f);
        const ImVec2 moveMax(moveMin.x + moveW, moveMin.y + moveH);
        const bool anyPopup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId);
        const bool overMove = !anyPopup && ImGui::IsMouseHoveringRect(moveMin, moveMax, false);

        // 2. Right edge width handle
        const float widthH = 44.0f;
        const float widthW = 10.0f;
        const ImVec2 widthMin(frameMax.x - widthW * 0.5f, (frameMin.y + frameMax.y - widthH) * 0.5f);
        const ImVec2 widthMax(widthMin.x + widthW, widthMin.y + widthH);
        const bool overWidth = !anyPopup && ImGui::IsMouseHoveringRect(ImVec2(widthMin.x - 4.0f, widthMin.y - 4.0f), ImVec2(widthMax.x + 4.0f, widthMax.y + 4.0f), false);

        // 3. Bottom-right corner scale handle
        const float scaleSize = 18.0f;
        const ImVec2 scaleMin(frameMax.x - scaleSize * 0.65f, frameMax.y - scaleSize * 0.65f);
        const ImVec2 scaleMax(frameMax.x + scaleSize * 0.35f, frameMax.y + scaleSize * 0.35f);
        const bool overScale = !anyPopup && ImGui::IsMouseHoveringRect(scaleMin, scaleMax, false);

        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && g_customize.drag == CustomizeDrag::None) {
            if (overScale) {
                g_customize.drag = CustomizeDrag::Scale;
                g_customize.dragStartMouse = io.MousePos;
                g_customize.dragStartValue = currentScale;
                g_customize.dragBaseWidth = std::max(1.0f, panelMax.x - panelMin.x);
            } else if (overWidth) {
                g_customize.drag = CustomizeDrag::Width;
                g_customize.dragStartMouse = io.MousePos;
                g_customize.dragStartValue = state.widthScale;
                g_customize.dragBaseWidth = std::max(1.0f, (panelMax.x - panelMin.x) / std::max(0.1f, state.widthScale));
            } else if (overMove) {
                g_customize.drag = CustomizeDrag::Move;
                const ImVec2 center((panelMin.x + panelMax.x) * 0.5f, (panelMin.y + panelMax.y) * 0.5f);
                g_customize.moveGrabOffset = ImVec2(io.MousePos.x - center.x, io.MousePos.y - center.y);
            }
        }
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            g_customize.drag = CustomizeDrag::None;
        }

        if (g_customize.drag == CustomizeDrag::Move) {
            state.position = OverlayPlacement::SpotAt(ImVec2(io.MousePos.x - g_customize.moveGrabOffset.x, io.MousePos.y - g_customize.moveGrabOffset.y));
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
        } else if (g_customize.drag == CustomizeDrag::Width) {
            const float deltaX = (io.MousePos.x - g_customize.dragStartMouse.x) * 2.0f;
            state.widthScale = std::clamp(g_customize.dragStartValue + deltaX / g_customize.dragBaseWidth, MinimumWidthScale, MaximumWidthScale);
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        } else if (g_customize.drag == CustomizeDrag::Scale) {
            const float delta = ((io.MousePos.x - g_customize.dragStartMouse.x) + (io.MousePos.y - g_customize.dragStartMouse.y)) * 0.5f;
            state.scaleMode = ScaleMode::Custom;
            state.customScale = std::clamp(g_customize.dragStartValue * (1.0f + delta / std::max(220.0f, g_customize.dragBaseWidth * 0.5f)), MinimumScale, MaximumScale);
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNWSE);
        } else {
            if (overMove) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
            } else if (overWidth) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
            } else if (overScale) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNWSE);
            }
        }

        // Draw handles on top
        const ImU32 gripFill = OverlayMenuTheme::Palette::WindowBg;
        const bool moveActive = overMove || g_customize.drag == CustomizeDrag::Move;
        draw->AddRectFilled(moveMin, moveMax, gripFill, moveH * 0.5f);
        draw->AddRect(moveMin, moveMax, moveActive ? accent : rimColor, moveH * 0.5f, 0, 1.4f);
        const ImVec2 moveTextSize = ImGui::CalcTextSize("Drag to move");
        draw->AddText(ImVec2(moveMin.x + (moveW - moveTextSize.x) * 0.5f, moveMin.y + (moveH - moveTextSize.y) * 0.5f), moveActive ? OverlayMenuTheme::Palette::Text : OverlayMenuTheme::Palette::TextMuted, "Drag to move");

        const bool widthActive = overWidth || g_customize.drag == CustomizeDrag::Width;
        draw->AddRectFilled(widthMin, widthMax, gripFill, widthW * 0.5f);
        draw->AddRect(widthMin, widthMax, widthActive ? accent : rimColor, widthW * 0.5f, 0, 1.4f);

        const bool scaleActive = overScale || g_customize.drag == CustomizeDrag::Scale;
        draw->AddCircleFilled(ImVec2(frameMax.x, frameMax.y), 7.5f, gripFill, 20);
        draw->AddCircle(ImVec2(frameMax.x, frameMax.y), 7.5f, scaleActive ? accent : rimColor, 20, 1.8f);
        draw->PopClipRect();
    }

    void DrawCustomizeControlBar(const ImVec2& panelMin, const ImVec2& panelMax) {
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        constexpr float kMargin = 12.0f;
        constexpr float kBarGap = 18.0f;
        const float topBound = viewport->WorkPos.y + kMargin;
        const float bottomBound = viewport->WorkPos.y + viewport->WorkSize.y - kMargin;
        float y = panelMax.y + kBarGap;
        if (y + g_customize.barSize.y > bottomBound) y = panelMin.y - kBarGap - g_customize.barSize.y;
        if (y < topBound) y = bottomBound - g_customize.barSize.y;
        const float x = std::clamp((panelMin.x + panelMax.x) * 0.5f, viewport->WorkPos.x + kMargin + g_customize.barSize.x * 0.5f, viewport->WorkPos.x + viewport->WorkSize.x - kMargin - g_customize.barSize.x * 0.5f);

        ImGui::SetNextWindowPos(ImVec2(x, y), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
        UiWidgets::PushHudStyle("WolperScoreboardCustomizeBar", 1.0f, ImVec2(12.0f, 8.0f));
        constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize;
        if (ImGui::Begin("##WolperScoreboardCustomizeBar", nullptr, flags)) {
            const auto openBarPopup = [](const char* popupId) {
                g_customize.popupBtnMin = ImGui::GetItemRectMin();
                g_customize.popupBtnMax = ImGui::GetItemRectMax();
                ImGui::OpenPopup(popupId);
            };
            if (UiWidgets::Button("Theme & colours")) openBarPopup("##custColors");
            ImGui::SameLine();
            if (UiWidgets::Button("Size & layout")) openBarPopup("##custSize");
            ImGui::SameLine();
            if (UiWidgets::Button("Tabs & columns")) openBarPopup("##custCols");
            ImGui::SameLine();
            if (UiWidgets::Button("Share")) openBarPopup("##custShare");
            ImGui::SameLine(0.0f, 12.0f);

            // Ctrl+Z in the share code field undoes typing there instead.
            const bool undoPressed = ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z) && !ImGui::GetIO().WantTextInput;
            ImGui::BeginDisabled(g_customize.history.empty());
            if ((UiWidgets::Button("Revert") || undoPressed) && !g_customize.history.empty()) {
                RestoreSnapshot(state, g_customize.history.back());
                g_customize.history.pop_back();
                g_customize.settled = CaptureSnapshot(state);
            }
            ImGui::SetItemTooltip("Ctrl+Z");
            ImGui::EndDisabled();
            ImGui::SameLine();
            if (UiWidgets::Button("Reset", ImVec2(0.0f, 0.0f), UiWidgets::ButtonKind::Danger)) {
                ResetCustomization(state);
            }
            ImGui::SameLine();
            if (UiWidgets::Button("Cancel")) {
                RestoreSnapshot(state, g_customize.before);
                g_customize.history.clear();
                g_customize.active.store(false, std::memory_order_release);
                g_customize.ended.store(true, std::memory_order_release);
            }
            ImGui::SameLine();
            if (UiWidgets::Button("Done", ImVec2(0.0f, 0.0f), UiWidgets::ButtonKind::Primary)) {
                g_customize.history.clear();
                g_customize.active.store(false, std::memory_order_release);
                g_customize.ended.store(true, std::memory_order_release);
            }
            g_customize.barSize = ImGui::GetWindowSize();

            const float fontSize = ImGui::GetFontSize();
            const float popupGap = std::round(fontSize * 0.6f);
            const auto editorPopup = [&](const char* id, const float width, void (*draw)()) {
                if (!ScoreboardEditor::BeginPopup(id, width, fontSize * 27.0f, g_customize.popupBtnMin.x, g_customize.popupBtnMin.y - popupGap, g_customize.popupBtnMax.y + popupGap)) return;
                draw();
                ImGui::EndPopup();
            };
            editorPopup("##custColors", fontSize * 28.0f, ThemeEditor);
            editorPopup("##custSize", fontSize * 30.0f, SizeEditor);
            editorPopup("##custCols", fontSize * 24.0f, TabsEditor);
            editorPopup("##custShare", fontSize * 28.0f, ShareEditor);
        }
        ImGui::End();
        UiWidgets::PopHudStyle();
    }

    struct DraftCheater {
        std::string name;
        bool isAlly = false;
    };

    struct DraftAlertState {
        float alpha = 0.0f;
        std::vector<DraftCheater> cheaters;
    };

    DraftAlertState g_draftAlert;

    // The snapshot is refreshed only in drafts and matches, so a draft left
    // without a match keeps its roster until the next one starts.
    std::vector<DraftCheater> CollectDraftCheaters(const Scoreboard::Snapshot* snapshot, const PlayerProfileClient::RosterSnapshot* roster) {
        if (!GameContext::isInDraft.load(std::memory_order_acquire) || !snapshot || !snapshot->isInDraft || snapshot->isInGame || !roster) return {};
        std::vector<DraftCheater> found;
        for (const Scoreboard::PlayerEntry& player : snapshot->players) {
            if (player.redacted || player.isBot || player.playerId.empty()) continue;
            const auto entry = roster->profiles.find(player.playerId);
            if (entry == roster->profiles.end() || !entry->second.cheater) continue;
            found.push_back({StreamerMode::PlayerName(player.name, player.isLocal), player.isAlly});
        }
        std::sort(found.begin(), found.end(), [](const DraftCheater& a, const DraftCheater& b) {
            if (a.isAlly != b.isAlly) return !a.isAlly;
            return a.name < b.name;
        });
        return found;
    }

    std::string DraftScoreboardHint() {
        const int holdKey = state.holdKey.load(std::memory_order_relaxed);
        if (InputBinding::IsValidCode(holdKey) && holdKey != InputBinding::Unbound) {
            return "Hold " + InputBinding::Name(holdKey) + " to open scoreboard";
        }
        const int toggleKey = state.toggleKey.load(std::memory_order_relaxed);
        if (InputBinding::IsValidCode(toggleKey) && toggleKey != InputBinding::Unbound) {
            return "Press " + InputBinding::Name(toggleKey) + " to open scoreboard";
        }
        return {};
    }

    void RenderDraftCheaterBanner(const Scoreboard::Snapshot* snapshot) {
        const bool allowed = EnableInDraft && state.enabled.load(std::memory_order_relaxed) && state.showReportBadges && !overlayState.menuOpen.load(std::memory_order_acquire) && !g_customize.active.load(std::memory_order_acquire) && !IsScoreboardVisible();
        if (!allowed) {
            g_draftAlert.alpha = 0.0f;
            g_draftAlert.cheaters.clear();
            return;
        }

        const std::shared_ptr<const PlayerProfileClient::RosterSnapshot> roster = PlayerProfileClient::GetRosterSnapshot();
        std::vector<DraftCheater> current = CollectDraftCheaters(snapshot, roster.get());
        const bool present = !current.empty();
        // The last list stays on screen only while the banner fades out.
        if (present) g_draftAlert.cheaters = std::move(current);
        g_draftAlert.alpha = Approach(g_draftAlert.alpha, present ? 1.0f : 0.0f, 10.0f);
        if (g_draftAlert.alpha <= 0.005f) {
            g_draftAlert.alpha = 0.0f;
            g_draftAlert.cheaters.clear();
            return;
        }

        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        constexpr float kEdgeMargin = 20.0f;
        constexpr float kMinWidth = 250.0f;
        constexpr float kMaxWidth = 340.0f;
        ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x - kEdgeMargin, viewport->WorkPos.y + kEdgeMargin), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
        ImGui::SetNextWindowSizeConstraints(ImVec2(kMinWidth, 0.0f), ImVec2(kMaxWidth, FLT_MAX));
        UiWidgets::PushHudStyle(nullptr, state.opacity, ImVec2(14.0f, 11.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, g_draftAlert.alpha);
        constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing;
        if (ImGui::Begin("##WolperDraftCheaterAlert", nullptr, flags)) {
            ImDrawList* draw = ImGui::GetWindowDrawList();
            const float fontSize = ImGui::GetFontSize();
            const float lineHeight = ImGui::GetTextLineHeight();
            const ImVec2 headerPos = ImGui::GetCursorScreenPos();
            const float dotRadius = std::round(fontSize * 0.24f);
            draw->AddCircleFilled(ImVec2(headerPos.x + dotRadius, headerPos.y + lineHeight * 0.5f), dotRadius, OverlayMenuTheme::Palette::Danger);
            ImGui::SetCursorScreenPos(ImVec2(headerPos.x + dotRadius * 2.0f + 8.0f, headerPos.y));
            ImGui::PushFont(OverlayMenuTheme::StrongFont(), fontSize);
            if (g_draftAlert.cheaters.size() == 1) {
                ImGui::TextUnformatted("Cheater in lobby");
            } else {
                ImGui::Text("%zu cheaters in lobby", g_draftAlert.cheaters.size());
            }
            ImGui::PopFont();

            ImGui::Dummy(ImVec2(0.0f, 3.0f));
            const float contentWidth = ImGui::GetContentRegionAvail().x;
            for (const DraftCheater& cheater : g_draftAlert.cheaters) {
                const char* teamLabel = cheater.isAlly ? "Ally" : "Enemy";
                const float teamWidth = ImGui::CalcTextSize(teamLabel).x;
                const ImVec2 rowPos = ImGui::GetCursorScreenPos();
                const float nameMaxX = rowPos.x + std::max(40.0f, contentWidth - teamWidth - 12.0f);
                draw->PushClipRect(rowPos, ImVec2(nameMaxX, rowPos.y + lineHeight + 2.0f), true);
                draw->AddText(rowPos, OverlayMenuTheme::Palette::Text, cheater.name.c_str());
                draw->PopClipRect();
                draw->AddText(ImVec2(rowPos.x + contentWidth - teamWidth, rowPos.y), cheater.isAlly ? OverlayMenuTheme::Palette::TextMuted : OverlayMenuTheme::Palette::Danger, teamLabel);
                ImGui::Dummy(ImVec2(contentWidth, lineHeight));
            }

            const std::string hint = DraftScoreboardHint();
            if (!hint.empty()) {
                ImGui::Dummy(ImVec2(0.0f, 3.0f));
                ImGui::PushFont(nullptr, std::round(fontSize * 0.86f));
                ImGui::PushStyleColor(ImGuiCol_Text, OverlayMenuTheme::Palette::TextMuted);
                ImGui::TextUnformatted(hint.c_str());
                ImGui::PopStyleColor();
                ImGui::PopFont();
            }
        }
        ImGui::End();
        ImGui::PopStyleVar();
        UiWidgets::PopHudStyle();
    }
} // namespace

bool IsScoreboardVisible() {
    return state.enabled.load(std::memory_order_relaxed) && state.visible.load(std::memory_order_relaxed) && (GameContext::isInGame.load(std::memory_order_acquire) || (EnableInDraft && GameContext::isInDraft.load(std::memory_order_acquire)));
}

bool IsScoreboardInteractionActive() {
    return IsScoreboardVisible() && !overlayState.menuOpen.load(std::memory_order_acquire) && !g_customize.active.load(std::memory_order_acquire);
}

bool HasDraftCheaterAlert() {
    if (!EnableInDraft || !state.enabled.load(std::memory_order_relaxed) || !state.showReportBadges) return false;
    if (overlayState.menuOpen.load(std::memory_order_acquire) || g_customize.active.load(std::memory_order_acquire) || IsScoreboardVisible()) return false;
    if (g_draftAlert.alpha > 0.005f) return true;
    if (!GameContext::isInDraft.load(std::memory_order_acquire)) return false;
    const std::shared_ptr<const Scoreboard::Snapshot> snapshot = Scoreboard::DataStore::Get().GetSnapshot();
    const std::shared_ptr<const PlayerProfileClient::RosterSnapshot> roster = PlayerProfileClient::GetRosterSnapshot();
    return !CollectDraftCheaters(snapshot.get(), roster.get()).empty();
}

bool CanCustomizeScoreboard() {
    return state.enabled.load(std::memory_order_relaxed);
}

void BeginScoreboardCustomize() {
    g_customize.before = CaptureSnapshot(state);
    g_customize.settled = g_customize.before;
    g_customize.history.clear();
    g_customize.menuClosed = false;
    g_customize.drag = CustomizeDrag::None;
    g_customize.shareEditing = false;
    g_customize.shareError = nullptr;
    g_customize.active.store(true, std::memory_order_release);
}

bool IsScoreboardCustomizing() {
    return g_customize.active.load(std::memory_order_acquire);
}

bool ConsumeScoreboardCustomizeEnded() {
    return g_customize.ended.exchange(false, std::memory_order_acq_rel);
}

void RenderScoreboardOverlay() {
    const bool customizing = g_customize.active.load(std::memory_order_acquire);

    if (customizing) {
        if (overlayState.menuOpen.load(std::memory_order_acquire)) {
            if (g_customize.menuClosed) {
                g_customize.active.store(false, std::memory_order_release);
                g_customize.ended.store(true, std::memory_order_release);
                return;
            }
        } else {
            g_customize.menuClosed = true;
        }
        ImGui::GetIO().MouseDrawCursor = true;
    }

    const std::shared_ptr<const Scoreboard::Snapshot> liveSnapshot = Scoreboard::DataStore::Get().GetSnapshot();
    RenderDraftCheaterBanner(liveSnapshot.get());

    if (!customizing && !IsScoreboardInteractionActive()) return;
    ExpireIdleSelection();

    const bool hasLivePlayers = liveSnapshot && !liveSnapshot->players.empty();
    const Scoreboard::Snapshot& snapshot = hasLivePlayers ? *liveSnapshot : ScoreboardLiveView::MockSnapshot();

    const std::shared_ptr<const PlayerProfileClient::Snapshot> profile = PlayerProfileClient::GetSnapshot();
    const bool profileOpen = !customizing && profile && !profile->playerId.empty();
    if (profileOpen) g_drawer.snapshot = profile;
    g_drawer.progress = Approach(g_drawer.progress, profileOpen ? 1.0f : 0.0f, 9.0f);

    const bool drawersVisible = !customizing && (profileOpen || (g_drawer.snapshot && g_drawer.progress > 0.01f));
    if (!customizing && !drawersVisible && !hasLivePlayers) return;

    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const bool matchDetail = !customizing && profileOpen && !profile->selectedMatchId.empty();
    // Customize always shows the current style.
    const bool legacy = !customizing && state.layoutStyle.load(std::memory_order_relaxed) == LayoutStyle::Legacy;
    const ScoreboardLiveView::Fit fit = legacy ? ScoreboardLiveView::Fit{1.0f, ScoreboardLegacyView::WidthFor(display.x)} : ScoreboardLiveView::FitToDisplay(display, snapshot);
    const float scale = fit.scale;
    const float width = fit.width;
    const ImVec2 center = OverlayPlacement::Center(state.position, ImVec2(width, g_scoreboardHeight));

    // The scoreboard never changes size for the side panels; they take the room
    // beside it. With too little room even for slightly smaller text, the profile
    // shares its card.
    const float sideRoom = std::min(center.x, display.x - center.x) - width * 0.5f - kDrawerMargin - kDrawerGap;
    const float drawerWidth = std::floor(std::min((legacy ? kLegacyDrawerMaxWidth : kDrawerBaseWidth) * scale, sideRoom));
    const float drawerScale = std::min(scale, drawerWidth / kDrawerMinWidth);
    const bool drawersFit = legacy ? drawerWidth >= kLegacyDrawerMinWidth : drawerScale >= scale * kDrawerMinimumShare;
    const bool sideBySide = drawersFit && drawersVisible && g_drawer.snapshot;

    ImGui::SetNextWindowPos(center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0.0f), ImVec2(width, std::max(260.0f, display.y - 24.0f)));
    if (legacy) {
        // The legacy scoreboard sits on the window's own background.
        UiWidgets::PushHudStyle(nullptr, state.opacity, ScoreboardLegacyView::WindowPadding);
    } else {
        PushScoreboardStyle();
    }

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    if (customizing) flags |= ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImVec2 scoreboardMin{};
    ImVec2 scoreboardMax{};
    const bool inlineProfile = !legacy && !matchDetail && profileOpen && !drawersFit;
    g_drawerRects.clear();
    if (ImGui::Begin("##WolperModScoreboard", nullptr, flags)) {
        const float contentWidth = ImGui::GetContentRegionAvail().x;
        if (legacy && matchDetail) {
            ScoreboardLegacyProfileView::DrawMatchDetail(*profile, contentWidth);
        } else if (legacy) {
            ScoreboardLegacyView::Draw(snapshot, {profileOpen ? profile->playerId : std::string(), profileOpen && !drawersFit}, contentWidth, hasLivePlayers);
        } else if (matchDetail) {
            ScoreboardProfileView::DrawMatchDetail(*profile, contentWidth, scale);
        } else if (inlineProfile) {
            DrawInlineProfile(*profile, snapshot, contentWidth, scale, hasLivePlayers);
        } else {
            ScoreboardLiveView::Draw(snapshot, {profileOpen ? profile->playerId : std::string()}, contentWidth, scale, !customizing && hasLivePlayers, customizing);
        }
        scoreboardMin = ImGui::GetWindowPos();
        scoreboardMax = ImVec2(scoreboardMin.x + ImGui::GetWindowWidth(), scoreboardMin.y + ImGui::GetWindowHeight());
        // The inline profile takes this height, so it must not feed it back.
        if (!inlineProfile) g_scoreboardHeight = ImGui::GetWindowHeight();
        if (customizing) {
            DrawCustomizeFrameAndHandles(ImGui::GetWindowDrawList(), scoreboardMin, scoreboardMax, scale);
        }
    }
    ImGui::End();
    if (legacy) {
        UiWidgets::PopHudStyle();
    } else {
        PopScoreboardStyle();
    }

    if (customizing) {
        ScoreboardLiveView::DrawEditorPopups();
    }

    if (sideBySide) {
        RenderProfileDrawers(*g_drawer.snapshot, display, center, width, drawerScale, drawerWidth, g_drawer.progress, profileOpen, legacy);
    }
    if (!profileOpen && g_drawer.progress == 0.0f) {
        g_drawer.snapshot.reset();
    }

    // A click outside the profile and its match goes back to the bare live
    // scoreboard. A click on one of the live scoreboard's controls (a player row,
    // the tabs) is that control's own.
    if (profileOpen && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        const bool scoreboardIsProfile = matchDetail || inlineProfile;
        const bool onProfile = (scoreboardIsProfile && ScreenRect{scoreboardMin, scoreboardMax}.Contains(mouse)) || std::any_of(g_drawerRects.begin(), g_drawerRects.end(), [&mouse](const ScreenRect& rect) { return rect.Contains(mouse); });
        if (!onProfile && !ImGui::IsAnyItemHovered()) PlayerProfileClient::ClearSelection();
    }

    if (customizing) {
        DrawCustomizeControlBar(scoreboardMin, scoreboardMax);
        if (g_customize.active.load(std::memory_order_acquire)) {
            const bool busy = ImGui::IsAnyItemActive() || g_customize.drag != CustomizeDrag::None || ScoreboardLiveView::IsDraggingColumn();
            if (!busy) {
                const CustomizableSnapshot current = CaptureSnapshot(state);
                if (!SnapshotsEqual(current, g_customize.settled)) {
                    g_customize.history.push_back(g_customize.settled);
                    if (g_customize.history.size() > 100) {
                        g_customize.history.erase(g_customize.history.begin());
                    }
                    g_customize.settled = current;
                }
            }
        }
    }
}
