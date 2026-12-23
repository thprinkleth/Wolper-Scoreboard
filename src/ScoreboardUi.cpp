#include "ScoreboardUi.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>

#include "ext/imgui/imgui.h"
#include "Features/ScoreboardDataStore.h"
#include "Features/ScoreboardEditor.h"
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
    namespace Palette = OverlayMenuTheme::Palette;

    constexpr double kDoneSeconds = 1.6;

    struct ShareState {
        char typed[192]{};
        const char* error = nullptr;
        double copiedAt = -kDoneSeconds;
        double pastedAt = -kDoneSeconds;
    };

    ShareState g_share;

    bool IsLegacy() {
        return state.layoutStyle.load(std::memory_order_relaxed) == LayoutStyle::Legacy;
    }

    // One card with its header between the teams, or a table for each team.
    void DrawStyleIcon(ImDrawList* draw, const ImVec2 center, const float size, const ImU32 color, const int style) {
        const float thickness = size * 0.17f;
        const float halfWidth = size * 1.15f;
        const float left = center.x - halfWidth;
        const float right = center.x + halfWidth;
        const float rounding = size * 0.25f;
        if (style == static_cast<int>(LayoutStyle::Current)) {
            draw->AddRect(ImVec2(left, center.y - size), ImVec2(right, center.y + size), color, rounding, 0, thickness);
            draw->AddRectFilled(ImVec2(left, center.y - size * 0.22f), ImVec2(right, center.y + size * 0.22f), color);
            return;
        }
        for (const float side : {-1.0f, 1.0f}) {
            const float top = center.y + side * size * 0.6f - size * 0.44f;
            draw->AddRect(ImVec2(left, top), ImVec2(right, top + size * 0.88f), color, rounding, 0, thickness);
            draw->AddLine(ImVec2(left, top + size * 0.34f), ImVec2(right, top + size * 0.34f), color, thickness);
        }
    }

    ImU32 Rgb(const float (&rgb)[3]) {
        return ImGui::GetColorU32(ImVec4(rgb[0], rgb[1], rgb[2], 1.0f));
    }

    // The theme's two teams.
    void DrawThemeIcon(ImDrawList* draw, const ImVec2 center, const float size, ImU32, const int theme) {
        const ColorPalette colors = theme == static_cast<int>(ThemePreset::Custom) ? state.colors : PaletteForPreset(static_cast<ThemePreset>(theme));
        const float gap = size * 0.12f;
        const ImVec2 minimum(center.x - size * 1.1f, center.y - size * 0.9f);
        const ImVec2 maximum(center.x + size * 1.1f, center.y + size * 0.9f);
        draw->AddRectFilled(minimum, ImVec2(maximum.x, center.y - gap), Rgb(colors.allyColor), size * 0.25f, ImDrawFlags_RoundCornersTop);
        draw->AddRectFilled(ImVec2(minimum.x, center.y + gap), maximum, Rgb(colors.enemyColor), size * 0.25f, ImDrawFlags_RoundCornersBottom);
    }

    template<typename Enum, int Count>
    bool EnumRing(const char* label, const char* const (&names)[Count], Enum& value, const char* help = nullptr) {
        UiWidgets::Segment choices[Count];
        for (int index = 0; index < Count; ++index)
            choices[index].label = names[index];
        int chosen = std::clamp(static_cast<int>(value), 0, Count - 1);
        if (!UiWidgets::RingChoice(label, label, choices, Count, &chosen, help)) return false;
        value = static_cast<Enum>(chosen);
        return true;
    }

    void RenderDials() {
        UiWidgets::BeginDials(3);
        static constexpr UiWidgets::Segment kStyles[LayoutStyleCount] = {{"Current"}, {"Legacy", nullptr, true, "The scoreboard from version 5.0.0."}};
        int style = static_cast<int>(state.layoutStyle.load(std::memory_order_relaxed));
        if (UiWidgets::DialChoice("scoreboardStyle", "Style", DrawStyleIcon, kStyles, LayoutStyleCount, &style, "Legacy is the scoreboard from version 5.0.0. Its columns and colours are fixed.")) state.layoutStyle.store(static_cast<LayoutStyle>(style), std::memory_order_relaxed);

        ImGui::BeginDisabled(IsLegacy());
        UiWidgets::Segment themes[ThemePresetCount];
        for (int index = 0; index < ThemePresetCount; ++index)
            themes[index].label = ScoreboardEditor::ThemeNames[index];
        int theme = std::clamp(static_cast<int>(state.themePreset), 0, ThemePresetCount - 1);
        if (UiWidgets::DialChoice("scoreboardTheme", "Theme", DrawThemeIcon, themes, ThemePresetCount, &theme)) ApplyThemePreset(state, static_cast<ThemePreset>(theme));
        UiWidgets::DialAmount("scoreboardTeamTint", "Team tint", &state.teamTint, 0.0f, 1.0f, ScoreboardEditor::WritePercent, ScoreboardEditor::TeamTintHelp);
        ImGui::EndDisabled();
        UiWidgets::EndDials();
    }

    void RenderKeys() {
        int toggleKey = state.toggleKey.load(std::memory_order_relaxed);
        int holdKey = state.holdKey.load(std::memory_order_relaxed);
        int switchTabKey = state.switchTabKey.load(std::memory_order_relaxed);
        UiWidgets::BeginRings("Keys");
        UiWidgets::RingKey("scoreboardHoldQuick", "Show while held", holdKey);
        UiWidgets::RingKey("scoreboardToggleQuick", "Show or hide", toggleKey);
        UiWidgets::RingKey("scoreboardSwitchQuick", "Next tab", switchTabKey);
        UiWidgets::EndRings();
        state.toggleKey.store(toggleKey, std::memory_order_relaxed);
        state.holdKey.store(holdKey, std::memory_order_relaxed);
        state.switchTabKey.store(switchTabKey, std::memory_order_relaxed);
    }

    // What only the current style has greys out for Legacy.
    void RenderLook() {
        const bool legacy = IsLegacy();
        UiWidgets::BeginGroups(2, ImGui::GetFontSize() * 9.8f);
        UiWidgets::BeginRings("Table");
        EnumRing("Sort by", ScoreboardEditor::SortNames, state.sortMode);
        ImGui::BeginDisabled(legacy);
        EnumRing("Row height", ScoreboardEditor::RowHeightNames, state.rowDensity);
        EnumRing("Numbers", ScoreboardEditor::NumberNames, state.numberStyle);
        ScoreboardEditor::NumberRings();
        ImGui::EndDisabled();
        UiWidgets::EndRings();

        UiWidgets::BeginRings("Colours");
        ImGui::BeginDisabled(legacy);
        ScoreboardEditor::CardColorRings();
        ScoreboardEditor::TeamColorRings();
        ImGui::EndDisabled();
        UiWidgets::EndRings();

        UiWidgets::BeginRings("Behind it");
        bool blurBehind = state.blurBehind.load(std::memory_order_relaxed);
        if (UiWidgets::RingSwitch("Blur the game", &blurBehind, ScoreboardEditor::BlurHelp)) state.blurBehind.store(blurBehind, std::memory_order_relaxed);
        UiWidgets::EndRings();
        UiWidgets::EndGroups();
    }

    struct Preview {
        const Scoreboard::Snapshot& snapshot;
        ImVec2 size;
        float scale = 1.0f;
    };

    // The largest scoreboard in its own proportions that fits into `room`.
    Preview FitPreview(const Scoreboard::Snapshot& snapshot, const ImVec2& room) {
        const ImVec2 natural = IsLegacy() ? ImVec2(ScoreboardLegacyView::MaximumWidth, ScoreboardLegacyView::NaturalHeight(snapshot)) : ScoreboardLiveView::NaturalSize(snapshot);
        const float scale = std::max(0.35f, std::min(room.x / natural.x, room.y / natural.y));
        return {snapshot, ImVec2(std::floor(natural.x * scale), std::floor(natural.y * scale)), scale};
    }

    void RenderPreview(const Preview& preview) {
        constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
        if (IsLegacy()) {
            // The in-game window's surface and padding.
            const float scale = preview.scale;
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::ColorConvertU32ToFloat4(Palette::WindowBg));
            ImGui::PushStyleColor(ImGuiCol_Border, ImGui::ColorConvertU32ToFloat4(IM_COL32(255, 255, 255, 26)));
            ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, OverlayMenuTheme::Metrics::WindowRounding * scale);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ScoreboardLegacyView::WindowPadding.x * scale, ScoreboardLegacyView::WindowPadding.y * scale));
            ImGui::BeginChild("##scoreboardLegacyPreview", preview.size, ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_Borders, flags);
            ScoreboardLegacyView::Draw(preview.snapshot, {}, ImGui::GetContentRegionAvail().x, false, scale);
            ImGui::EndChild();
            ImGui::PopStyleVar(2);
            ImGui::PopStyleColor(2);
            return;
        }
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::BeginChild("##scoreboardPreviewCanvas", preview.size, ImGuiChildFlags_None, flags | ImGuiWindowFlags_NoBackground);
        ImGui::PopStyleVar();
        ScoreboardLiveView::Draw(preview.snapshot, {}, preview.size.x, preview.scale, false, true);
        ImGui::EndChild();
    }

    // Takes the layout of a typed or pasted code.
    bool ApplyCode(const char* code) {
        const ShareCode::DecodeResult result = ShareCode::Decode(code, state);
        g_share.error = result.error;
        if (result) g_share.pastedAt = ImGui::GetTime();
        return static_cast<bool>(result);
    }

    // Where a code goes that is not in the clipboard.
    void RenderCodePopup(const ImVec2& buttonMin, const ImVec2& buttonMax) {
        const float gap = std::round(ImGui::GetFontSize() * 0.4f);
        const float width = ImGui::GetFontSize() * 26.0f;
        if (!ScoreboardEditor::BeginPopup("##shareCode", width, ImGui::GetFontSize() * 7.0f, buttonMax.x - width, buttonMin.y - gap, buttonMax.y + gap)) return;
        UiWidgets::SubHeader("Share code");
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        if (UiWidgets::TextField("##code", "WOLPER-SB-...", g_share.typed, sizeof(g_share.typed), 0, -1.0f)) {
            g_share.error = nullptr;
            if (g_share.typed[0] != '\0' && ApplyCode(g_share.typed)) ImGui::CloseCurrentPopup();
        }
        const char* error = g_share.typed[0] != '\0' ? g_share.error : nullptr;
        ImGui::PushStyleColor(ImGuiCol_Text, error ? Palette::Danger : Palette::TextMuted);
        ImGui::TextUnformatted(error ? error : "The clipboard holds no scoreboard code.");
        ImGui::PopStyleColor();
        ImGui::EndPopup();
    }

    // A button that says for a moment that it did its work, without changing its size.
    bool DoneButton(const char* label, const char* done, const double doneAt) {
        const float width = std::max(UiWidgets::ButtonWidth(label), UiWidgets::ButtonWidth(done));
        ImGui::PushID(label);
        const bool pressed = UiWidgets::Button(ImGui::GetTime() - doneAt < kDoneSeconds ? done : label, ImVec2(width, 0.0f));
        ImGui::PopID();
        return pressed;
    }

    // Under the preview: whose scoreboard it is, and what acts on the whole layout. Returns true
    // when the player wants to edit it on the real screen.
    bool PreviewCaption(const char* title, const float width) {
        const ImVec2 line = ImGui::GetCursorScreenPos();
        const float spacing = ImGui::GetStyle().ItemSpacing.x;
        const float height = ImGui::GetFrameHeight();
        const bool legacy = IsLegacy();

        ImGui::PushFont(OverlayMenuTheme::StrongFont(), ImGui::GetFontSize());
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(title);
        ImGui::PopFont();
        if (!legacy) UiWidgets::HelpMarker("Click a column, a player, a team's name or the footer for its settings. Drag a column to move it, or its edge to resize it.");
        ImGui::SameLine(0.0f, std::round(ImGui::GetFontSize() * 0.8f));

        ImGui::BeginGroup();
        ImGui::BeginDisabled(legacy);
        const bool customize = UiWidgets::Button("Customize on the whole screen") && CanCustomizeScoreboard();

        const float copyWidth = std::max(UiWidgets::ButtonWidth("Copy code"), UiWidgets::ButtonWidth("Copied"));
        const float pasteWidth = std::max(UiWidgets::ButtonWidth("Paste code"), UiWidgets::ButtonWidth("Pasted"));
        ImGui::SetCursorScreenPos(ImVec2(line.x + width - height - copyWidth - pasteWidth - spacing * 2.0f, line.y));
        if (DoneButton("Copy code", "Copied", g_share.copiedAt)) {
            ImGui::SetClipboardText(ShareCode::Encode(state).c_str());
            g_share.copiedAt = ImGui::GetTime();
        }
        ImGui::SameLine();
        const bool paste = DoneButton("Paste code", "Pasted", g_share.pastedAt);
        const ImVec2 pasteMin = ImGui::GetItemRectMin();
        const ImVec2 pasteMax = ImGui::GetItemRectMax();
        ImGui::SameLine();
        if (UiWidgets::HoldButton("##resetScoreboard", UiWidgets::Icon::Undo, 0.5f, "Hold to reset the size, place, columns and colours.")) ResetCustomization(state);
        ImGui::EndDisabled();
        ImGui::EndGroup();
        if (legacy && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) UiWidgets::Tooltip("Only the current style can be customized.");

        if (paste) {
            const char* clipboard = ImGui::GetClipboardText();
            const std::string code = clipboard ? clipboard : "";
            if (!ApplyCode(code.c_str())) {
                // A damaged code stays to be mended; anything else in the clipboard is not one.
                std::snprintf(g_share.typed, sizeof(g_share.typed), "%s", code.starts_with("WOLPER-SB-") ? code.c_str() : "");
                ImGui::OpenPopup("##shareCode");
            }
        }
        RenderCodePopup(pasteMin, pasteMax);
        ImGui::SetCursorScreenPos(line);
        ImGui::Dummy(ImVec2(width, height));
        return customize;
    }

    // The scoreboard with its settings beside it, or under it on a page of one or two columns.
    // Returns true when the menu should close for the editor on the whole screen.
    bool RenderPage() {
        const std::shared_ptr<const Scoreboard::Snapshot> live = Scoreboard::DataStore::Get().GetSnapshot();
        const bool hasLive = live && !live->players.empty();
        const UiWidgets::Grid grid = UiWidgets::PageGrid();
        const bool beside = grid.columns > 2;
        const float width = ImGui::GetContentRegionAvail().x;
        const float stage = beside ? grid.Span(grid.columns - 1) : width;
        const float caption = ImGui::GetStyle().ItemSpacing.y + ImGui::GetFrameHeight();
        const float room = UiWidgets::PageRoom() - caption;
        const ImVec2 origin = ImGui::GetCursorScreenPos();

        const Preview preview = FitPreview(hasLive ? *live : ScoreboardLiveView::MockSnapshot(), ImVec2(stage, beside ? room : room * 0.7f));
        const float inset = std::floor((stage - preview.size.x) * 0.5f);
        UiWidgets::BeginRegion(ImVec2(origin.x + inset, origin.y), preview.size.x);
        UiWidgets::KeepLit(ImVec2(origin.x + inset, origin.y), ImVec2(origin.x + inset + preview.size.x, origin.y + preview.size.y));
        if (!UiWidgets::ReadingForSearch()) RenderPreview(preview);
        const bool customize = PreviewCaption(hasLive ? "Current match" : "Preview", preview.size.x);
        float bottom = UiWidgets::EndRegion();

        const float below = bottom + grid.gap;
        if (beside) {
            UiWidgets::BeginRegion(ImVec2(origin.x + stage + grid.gap, origin.y), grid.column);
        } else {
            UiWidgets::BeginRegion(ImVec2(origin.x, below), grid.column);
        }
        RenderDials();
        ImGui::Dummy(ImVec2(0.0f, std::round(ImGui::GetFontSize() * 0.3f)));
        RenderKeys();
        if (grid.columns == 2) {
            bottom = std::max(bottom, UiWidgets::EndRegion());
            UiWidgets::BeginRegion(ImVec2(origin.x + grid.column + grid.gap, below), grid.column);
        }
        RenderLook();
        bottom = std::max(bottom, UiWidgets::EndRegion());
        ImGui::Dummy(ImVec2(width, bottom - origin.y));

        if (customize) BeginScoreboardCustomize();
        return customize;
    }

    bool RenderSection() {
        bool enabled = state.enabled.load(std::memory_order_relaxed);
        if (UiWidgets::PageHeader("Scoreboard", &enabled)) state.enabled.store(enabled, std::memory_order_relaxed);

        ImGui::BeginDisabled(!enabled);
        const bool closeMenu = RenderPage();
        ImGui::EndDisabled();
        if (!UiWidgets::ReadingForSearch()) ScoreboardLiveView::DrawEditorPopups();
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
        UiWidgets::BeginRings("Scoreboard");
        int toggleKey = state.toggleKey.load(std::memory_order_relaxed);
        int holdKey = state.holdKey.load(std::memory_order_relaxed);
        int switchTabKey = state.switchTabKey.load(std::memory_order_relaxed);
        UiWidgets::RingKey("scoreboardToggle", "Show or hide the scoreboard", toggleKey);
        UiWidgets::RingKey("scoreboardHold", "Show the scoreboard while held", holdKey);
        UiWidgets::RingKey("scoreboardSwitchTab", "Switch between Stats and Loadouts", switchTabKey);
        UiWidgets::EndRings();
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
