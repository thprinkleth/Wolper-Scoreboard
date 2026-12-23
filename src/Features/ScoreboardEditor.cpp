#include "ScoreboardEditor.h"

#include <cmath>
#include <cstdio>

#include "ext/imgui/imgui.h"

namespace ScoreboardEditor {
    using ScoreboardProduct::state;

    void WritePercent(const float share, char* buffer, const std::size_t size) {
        std::snprintf(buffer, size, "%d%%", static_cast<int>(std::round(share * 100.0f)));
    }

    bool BeginPopup(const char* id, const float width, const float height, const float left, const float above, const float below) {
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        const float margin = std::round(ImGui::GetFontSize() * 0.8f);
        const float top = viewport->WorkPos.y + margin;
        const float bottom = viewport->WorkPos.y + viewport->WorkSize.y - margin;
        const float right = viewport->WorkPos.x + viewport->WorkSize.x - margin;
        const float roomBelow = bottom - below;
        const float roomAbove = above - top;
        const bool upward = roomBelow < height && roomAbove > roomBelow;

        ImGui::SetNextWindowPos(ImVec2(std::clamp(left, margin, std::max(margin, right - width)), upward ? above : below), ImGuiCond_Always, ImVec2(0.0f, upward ? 1.0f : 0.0f));
        ImGui::SetNextWindowSize(ImVec2(width, 0.0f));
        ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0.0f), ImVec2(width, std::max(ImGui::GetFontSize() * 10.0f, upward ? roomAbove : roomBelow)));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 14.0f));
        const bool open = ImGui::BeginPopup(id);
        ImGui::PopStyleVar();
        // A color picker opened from here has the focus and closes by itself.
        if (open && ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ImGui::CloseCurrentPopup();
        return open;
    }

    void EndGroups() {
        UiWidgets::EndGroups();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + std::max(0.0f, std::round(ImGui::GetFontSize() * 0.9f) - ImGui::GetStyle().ItemSpacing.y));
    }

    void ColorRing(const char* label, float (&rgb)[3]) {
        if (UiWidgets::RingColor(label, label, rgb, false)) state.themePreset = ScoreboardProduct::ThemePreset::Custom;
    }

    void CardColorRings() {
        ColorRing("Card", state.colors.panelBg);
        ColorRing("Header and footer", state.colors.headerBg);
        ColorRing("Rows", state.colors.rowBg);
    }

    void TeamColorRings() {
        ColorRing("Allies", state.colors.allyColor);
        ColorRing("Enemies", state.colors.enemyColor);
        ColorRing("You", state.colors.localColor);
    }

    void NumberRings() {
        UiWidgets::RingSwitch("Coloured numbers", &state.colors.colorizeStats, "Gives kills, deaths, damage, shielding and healing a colour each.");
        UiWidgets::RingSwitch("Mark the best", &state.highlightBest, "Marks the highest number of the match in each column.");
        ImGui::Indent(UiWidgets::RingIndent());
        ImGui::BeginDisabled(!state.highlightBest);
        ColorRing("Colour of the best", state.colors.bestStatColor);
        ImGui::EndDisabled();
        ImGui::Unindent(UiWidgets::RingIndent());
    }
} // namespace ScoreboardEditor
