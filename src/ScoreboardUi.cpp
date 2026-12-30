#include "ScoreboardUi.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <memory>
#include <string>
#include <utility>

#include "ext/imgui/imgui.h"
#include "Features/ScoreboardDataStore.h"
#include "Features/ScoreboardLegacyView.h"
#include "Features/ScoreboardLiveView.h"
#include "Features/ScoreboardOverlay.h"
#include "src/Game/GameContext.h"
#include "src/Overlay/OverlayMenuTheme.h"
#include "src/Overlay/UiWidgets.h"
#include "src/Runtime/ProductUiSupport.h"
#include "src/ScoreboardShareCode.h"
#include "src/ScoreboardState.h"

namespace {
    using namespace ScoreboardProduct;

    struct ShareFields {
        char code[192]{};
        bool editing = false;
        bool invalid = false;
        // The layout a pasted code replaced.
        std::string replaced;
    };

    ShareFields g_share;

    void RenderShareRow() {
        if (!g_share.editing) {
            const std::string encoded = ShareCode::Encode(state);
            std::snprintf(g_share.code, sizeof(g_share.code), "%s", encoded.c_str());
            g_share.invalid = false;
        }
        const float copyW = UiWidgets::ButtonWidth("Copy");
        const float fieldW = std::clamp(ImGui::GetContentRegionAvail().x * 0.34f, 150.0f, 240.0f);
        UiWidgets::BeginRow("Share code", "Copy your layout code or paste one from someone else.", fieldW + copyW + 8.0f);
        if (g_share.invalid) ImGui::PushStyleColor(ImGuiCol_Border, OverlayMenuTheme::Palette::Danger);
        const bool edited = UiWidgets::TextField("##sbShareCode", "WOLPER-SB-...", g_share.code, sizeof(g_share.code), ImGuiInputTextFlags_AutoSelectAll, fieldW);
        if (g_share.invalid) ImGui::PopStyleColor();
        g_share.editing = ImGui::IsItemActive();
        if (edited) {
            std::string before = ShareCode::Encode(state);
            if (ShareCode::Decode(g_share.code, state)) {
                g_share.invalid = false;
                if (before != ShareCode::Encode(state)) g_share.replaced = std::move(before);
            } else {
                g_share.invalid = g_share.code[0] != '\0';
            }
        }
        ImGui::SameLine(0.0f, 8.0f);
        if (UiWidgets::Button("Copy", ImVec2(copyW, 0.0f))) {
            const std::string encoded = ShareCode::Encode(state);
            std::snprintf(g_share.code, sizeof(g_share.code), "%s", encoded.c_str());
            ImGui::SetClipboardText(encoded.c_str());
            g_share.invalid = false;
        }
        UiWidgets::EndRow();
        if (g_share.invalid) {
            UiWidgets::StatusLine(UiWidgets::Tone::Danger, "Enter a valid WOLPER-SB- code.");
        }
        if (!g_share.replaced.empty() && UiWidgets::ActionRow("Undo the pasted code", nullptr, UiWidgets::ButtonKind::Secondary)) {
            ShareCode::Decode(g_share.replaced, state);
            g_share.replaced.clear();
        }
    }

    // The in-game window at its full width, scaled to the menu's width and to half its
    // height so the settings stay in view under it.
    void RenderLegacyPreview(const Scoreboard::Snapshot& snapshot, const float avail) {
        const float heightBudget = std::max(220.0f, ImGui::GetWindowHeight() * 0.5f);
        const float fitted = std::min(avail / ScoreboardLegacyView::MaximumWidth, heightBudget / ScoreboardLegacyView::NaturalHeight(snapshot));
        const float scale = std::floor(std::clamp(fitted, 0.35f, 0.90f) * 100.0f) / 100.0f;
        const float width = std::floor(ScoreboardLegacyView::MaximumWidth * scale);
        const float offsetX = std::max(0.0f, std::round((avail - width) * 0.5f));
        if (offsetX > 0.0f) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + offsetX);

        // The in-game window's surface and padding.
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::ColorConvertU32ToFloat4(OverlayMenuTheme::Palette::WindowBg));
        ImGui::PushStyleColor(ImGuiCol_Border, ImGui::ColorConvertU32ToFloat4(IM_COL32(255, 255, 255, 26)));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, OverlayMenuTheme::Metrics::WindowRounding * scale);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ScoreboardLegacyView::WindowPadding.x * scale, ScoreboardLegacyView::WindowPadding.y * scale));
        constexpr ImGuiChildFlags childFlags = ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_Borders;
        ImGui::BeginChild("##scoreboardLegacyPreview", ImVec2(width, 0.0f), childFlags, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        ScoreboardLegacyView::Draw(snapshot, {}, ImGui::GetContentRegionAvail().x, false, scale);
        ImGui::EndChild();
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor(2);
    }

    void RenderPreview() {
        const std::shared_ptr<const Scoreboard::Snapshot> live = Scoreboard::DataStore::Get().GetSnapshot();
        const bool hasLive = live && !live->players.empty();
        const Scoreboard::Snapshot& snapshot = hasLive ? *live : ScoreboardLiveView::MockSnapshot();

        UiWidgets::SectionHeader(hasLive ? "Current match" : "Preview");
        const float avail = ImGui::GetContentRegionAvail().x;
        if (state.layoutStyle.load(std::memory_order_relaxed) == LayoutStyle::Legacy) {
            RenderLegacyPreview(snapshot, avail);
            return;
        }
        const ScoreboardLiveView::Fit fit = ScoreboardLiveView::FitToWidth(avail, 0.90f);
        const float offsetX = std::max(0.0f, std::round((avail - fit.width) * 0.5f));
        if (offsetX > 0.0f) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + offsetX);

        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
        ImGui::BeginChild("##scoreboardPreviewCanvas", ImVec2(fit.width, 0.0f), ImGuiChildFlags_AutoResizeY, flags);
        ImGui::PopStyleVar();
        ScoreboardLiveView::Draw(snapshot, {}, fit.width, fit.scale, false, true);
        ImGui::EndChild();
        if (!UiWidgets::ReadingForSearch()) ScoreboardLiveView::DrawEditorPopups();
    }

    bool RenderSection() {
        bool enabled = state.enabled.load(std::memory_order_relaxed);
        if (UiWidgets::PageHeader("Scoreboard", "Live match scoreboard and loadouts.", &enabled)) {
            state.enabled.store(enabled, std::memory_order_relaxed);
        }

        bool closeMenu = false;
        if (!enabled) ImGui::BeginDisabled();
        RenderPreview();
        ImGui::Spacing();

        UiWidgets::BeginColumns("scoreboardMainCols", 2, ImGui::GetFontSize() * 22.0f);

        UiWidgets::BeginSection("Layout and appearance");
        static constexpr const char* kStyles[] = {"Current", "Legacy"};
        int style = static_cast<int>(state.layoutStyle.load(std::memory_order_relaxed));
        if (UiWidgets::SegmentedRow("scoreboardStyle", "Style", kStyles, LayoutStyleCount, &style, "Legacy is the scoreboard from version 5.0.0. Customize and share codes change only the current style.")) {
            state.layoutStyle.store(static_cast<LayoutStyle>(style), std::memory_order_relaxed);
        }
        const bool legacy = state.layoutStyle.load(std::memory_order_relaxed) == LayoutStyle::Legacy;
        ImGui::BeginDisabled(legacy);
        if (UiWidgets::ButtonRow("Full-screen editor", "Customize", "Opens the scoreboard on screen with visible resize, move, color, and column handles.", CanCustomizeScoreboard())) {
            BeginScoreboardCustomize();
            closeMenu = true;
        }
        RenderShareRow();
        ImGui::EndDisabled();
        if (ScoreboardUi::localRows) ScoreboardUi::localRows();
        UiWidgets::EndSection();

        UiWidgets::NextColumn();
        UiWidgets::BeginSection("Keys");
        int toggleKey = state.toggleKey.load(std::memory_order_relaxed);
        int holdKey = state.holdKey.load(std::memory_order_relaxed);
        int switchTabKey = state.switchTabKey.load(std::memory_order_relaxed);
        UiWidgets::KeybindRow("Show or hide", "scoreboardToggleQuick", toggleKey);
        UiWidgets::KeybindRow("Show while held", "scoreboardHoldQuick", holdKey);
        UiWidgets::KeybindRow("Switch tab", "scoreboardSwitchQuick", switchTabKey);
        state.toggleKey.store(toggleKey, std::memory_order_relaxed);
        state.holdKey.store(holdKey, std::memory_order_relaxed);
        state.switchTabKey.store(switchTabKey, std::memory_order_relaxed);
        UiWidgets::EndSection();
        UiWidgets::EndColumns();
        if (!enabled) ImGui::EndDisabled();
        return closeMenu;
    }
} // namespace

namespace ScoreboardUi {
    std::uint32_t __cdecl RenderTab(ImGuiContext* context, const int accent, ImGuiMemAllocFunc allocate, ImGuiMemFreeFunc free, void* userData) {
        if (!context) return 0;
        ProductUiSupport::ImGuiHostContext host(context, accent, allocate, free, userData);
        ImGui::PushID("Scoreboard");
        const bool closeMenu = RenderSection();
        ImGui::PopID();
        return ProductUiSupport::RebindResult() | (closeMenu ? ProductExtension::CloseMenu : 0);
    }

    std::uint32_t __cdecl RenderKeybinds(ImGuiContext* context, const int accent, ImGuiMemAllocFunc allocate, ImGuiMemFreeFunc free, void* userData) {
        if (!context) return 0;
        ProductUiSupport::ImGuiHostContext host(context, accent, allocate, free, userData);
        ImGui::PushID("ScoreboardBinds");
        UiWidgets::BeginSection("In a match");
        int toggleKey = state.toggleKey.load(std::memory_order_relaxed);
        int holdKey = state.holdKey.load(std::memory_order_relaxed);
        int switchTabKey = state.switchTabKey.load(std::memory_order_relaxed);
        UiWidgets::KeybindRow("Show or hide the scoreboard", "scoreboardToggle", toggleKey);
        UiWidgets::KeybindRow("Show the scoreboard while held", "scoreboardHold", holdKey);
        UiWidgets::KeybindRow("Switch between Stats and Loadouts", "scoreboardSwitchTab", switchTabKey);
        UiWidgets::EndSection();
        UiWidgets::BeginSection("Scoreboard editor");
        UiWidgets::KeybindRow("Undo", "scoreboardUndo", state.undoKey, nullptr, UiWidgets::HotkeyKind::Page);
        UiWidgets::EndSection();
        state.toggleKey.store(toggleKey, std::memory_order_relaxed);
        state.holdKey.store(holdKey, std::memory_order_relaxed);
        state.switchTabKey.store(switchTabKey, std::memory_order_relaxed);
        ImGui::PopID();
        return ProductUiSupport::RebindResult();
    }

    void __cdecl RenderOverlay(ImGuiContext* context, ImGuiMemAllocFunc allocate, ImGuiMemFreeFunc free, void* userData, bool) {
        if (!context) return;
        ProductUiSupport::ImGuiHostContext host(context, allocate, free, userData);
        if (GameContext::isInGame.load(std::memory_order_acquire) && IsScoreboardInteractionActive()) {
            ImGui::GetIO().MouseDrawCursor = true;
        }
        RenderScoreboardOverlay();
    }

    void __cdecl DrawGlyph(ImDrawList* draw, const ImVec2 center, const float size, const ImU32 color) {
        if (!draw) return;
        const float left = center.x - size;
        const float right = center.x + size;
        const float rows[3] = {
            center.y - size * 0.62f,
            center.y,
            center.y + size * 0.62f,
        };
        for (const float row : rows) {
            draw->AddRect(ImVec2(left, row - size * 0.20f), ImVec2(right, row + size * 0.20f), color, size * 0.10f, 0, 2.0f);
            draw->AddCircleFilled(ImVec2(left + size * 0.28f, row), size * 0.10f, color, 12);
        }
    }
} // namespace ScoreboardUi
