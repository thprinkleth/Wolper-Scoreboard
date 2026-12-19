#include "ScoreboardLegacyWidgets.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "src/Features/ScoreboardFormat.h"
#include "src/Features/ScoreboardTheme.h"
#include "src/Overlay/OverlayMenuTheme.h"
#include "src/Overlay/UiColor.h"

namespace {
    using ScoreboardFormat::Text;
    using UiColor::WithAlpha;

    void CenterCellCursor(const float contentWidth, const float contentHeight) {
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (contentHeight - ImGui::GetTextLineHeight()) * 0.5f);
        const float offset = (ImGui::GetContentRegionAvail().x - contentWidth) * 0.5f;
        if (offset > 0.0f) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + offset);
    }

    void ColoredRun(const ImU32 color, const char* text) {
        ImGui::PushStyleColor(ImGuiCol_Text, color);
        ImGui::TextUnformatted(text);
        ImGui::PopStyleColor();
        ImGui::SameLine(0.0f, 0.0f);
    }
} // namespace

namespace ScoreboardLegacyWidgets {
    float SecondaryFontSize() {
        return std::ceil(ImGui::GetFontSize() * 0.85f);
    }

    void HeaderCell(const char* label, const bool center) {
        ImGui::TableNextColumn();
        if (center) {
            const float offset = (ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(label).x) * 0.5f;
            if (offset > 0.0f) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + offset);
        }
        ImGui::TextColored(ScoreboardTheme::MutedText, "%s", label);
    }

    void PairedHeaderCell(const char* label, const char* secondaryLabel) {
        const float secondarySize = SecondaryFontSize();
        ImGui::TableNextColumn();
        const ImVec2 start = ImGui::GetCursorScreenPos();
        const float width = ImGui::GetContentRegionAvail().x;
        const bool shrinkLabel = ImGui::CalcTextSize(label).x > width;
        if (shrinkLabel) ImGui::PushFont(nullptr, secondarySize);
        const float primaryHeight = ImGui::GetTextLineHeight();
        ImGui::SetCursorScreenPos(ImVec2(start.x + std::max(0.0f, (width - ImGui::CalcTextSize(label).x) * 0.5f), start.y));
        ImGui::TextColored(ScoreboardTheme::MutedText, "%s", label);
        if (shrinkLabel) ImGui::PopFont();
        ImGui::PushFont(nullptr, secondarySize);
        ImGui::SetCursorScreenPos(ImVec2(start.x + std::max(0.0f, (width - ImGui::CalcTextSize(secondaryLabel).x) * 0.5f), start.y + primaryHeight));
        ImGui::PushStyleColor(ImGuiCol_Text, OverlayMenuTheme::Palette::TextMuted);
        ImGui::TextUnformatted(secondaryLabel);
        ImGui::PopStyleColor();
        ImGui::PopFont();
    }

    float PairedHeaderRowHeight() {
        return ImGui::GetTextLineHeight() + SecondaryFontSize() + ImGui::GetStyle().CellPadding.y * 2.0f;
    }

    void NumberCell(const ImU32 color, const char* text, const float contentHeight) {
        ImGui::TableNextColumn();
        CenterCellCursor(ImGui::CalcTextSize(text).x, contentHeight);
        ImGui::PushStyleColor(ImGuiCol_Text, color);
        ImGui::TextUnformatted(text);
        ImGui::PopStyleColor();
    }

    void PairedNumberCell(const ImU32 color, const long long value, const long long secondaryValue, const bool secondaryAvailable, const float contentHeight) {
        ImGui::TableNextColumn();
        const ImVec2 start = ImGui::GetCursorScreenPos();
        const float width = ImGui::GetContentRegionAvail().x;
        const float primaryHeight = ImGui::GetTextLineHeight();
        const float secondarySize = SecondaryFontSize();
        const float top = start.y + std::max(0.0f, (contentHeight - primaryHeight - secondarySize) * 0.5f);
        const auto fitted = [width](const long long number) {
            Text text = ScoreboardFormat::Thousands(number);
            if (ImGui::CalcTextSize(text.c_str()).x > width) text = ScoreboardFormat::Compact(number);
            return text;
        };
        const auto centered = [&](const char* text, const float y, const ImU32 tone) {
            ImGui::SetCursorScreenPos(ImVec2(start.x + std::max(0.0f, (width - ImGui::CalcTextSize(text).x) * 0.5f), y));
            ImGui::PushStyleColor(ImGuiCol_Text, tone);
            ImGui::TextUnformatted(text);
            ImGui::PopStyleColor();
        };

        ImGui::BeginGroup();
        centered(fitted(value).c_str(), top, color);
        ImGui::PushFont(nullptr, secondarySize);
        centered(secondaryAvailable ? fitted(secondaryValue).c_str() : "--", top + primaryHeight, OverlayMenuTheme::Palette::TextMuted);
        ImGui::PopFont();
        ImGui::EndGroup();
    }

    void KdaCell(const int kills, const int deaths, const int assists, const float contentHeight, const int killStreak) {
        ImGui::TableNextColumn();
        const Text killText = ScoreboardFormat::Integer(kills);
        const Text deathText = ScoreboardFormat::Integer(deaths);
        const Text assistText = ScoreboardFormat::Integer(assists);
        const float width = ImGui::CalcTextSize(killText.c_str()).x + ImGui::CalcTextSize(deathText.c_str()).x + ImGui::CalcTextSize(assistText.c_str()).x + ImGui::CalcTextSize(" / ").x * 2.0f;
        const bool showStreak = killStreak >= KillStreakMinimum;
        const ImVec2 start = ImGui::GetCursorScreenPos();
        const float available = ImGui::GetContentRegionAvail().x;
        const float primaryHeight = ImGui::GetTextLineHeight();
        const float secondarySize = SecondaryFontSize();
        const float top = start.y + std::max(0.0f, (contentHeight - primaryHeight - secondarySize) * 0.5f);
        if (showStreak) {
            ImGui::SetCursorScreenPos(ImVec2(start.x + std::max(0.0f, (available - width) * 0.5f), top));
        } else {
            CenterCellCursor(width, contentHeight);
        }

        ColoredRun(ScoreboardTheme::Kills, killText.c_str());
        ImGui::TextColored(ScoreboardTheme::MutedText, " / ");
        ImGui::SameLine(0.0f, 0.0f);
        ColoredRun(ScoreboardTheme::Deaths, deathText.c_str());
        ImGui::TextColored(ScoreboardTheme::MutedText, " / ");
        ImGui::SameLine(0.0f, 0.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, ScoreboardTheme::Assists);
        ImGui::TextUnformatted(assistText.c_str());
        ImGui::PopStyleColor();
        if (!showStreak) return;

        Text streakText;
        std::snprintf(streakText.value, sizeof(streakText.value), "%d streak", killStreak);
        ImGui::PushFont(nullptr, secondarySize);
        ImGui::SetCursorScreenPos(ImVec2(start.x + std::max(0.0f, (available - ImGui::CalcTextSize(streakText.c_str()).x) * 0.5f), top + primaryHeight));
        ImGui::PushStyleColor(ImGuiCol_Text, ScoreboardTheme::Kills);
        ImGui::TextUnformatted(streakText.c_str());
        ImGui::PopStyleColor();
        ImGui::PopFont();
    }

    void TeamBanner(const char* label, const char* summary, const ImU32 accent, const ImVec4& accentText, const float width, const float height, const float scale) {
        const float padding = 14.0f * scale;
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImVec2 minimum = ImGui::GetCursorScreenPos();
        const ImVec2 maximum(minimum.x + width, minimum.y + height);
        draw->AddRectFilled(minimum, maximum, WithAlpha(accent, 42), OverlayMenuTheme::Metrics::CardRounding * scale);

        const float textY = minimum.y + (height - ImGui::GetTextLineHeight()) * 0.5f;
        ImGui::SetCursorScreenPos(ImVec2(minimum.x + padding, textY));
        ImGui::TextColored(accentText, "%s", label);
        const float summaryWidth = ImGui::CalcTextSize(summary).x;
        ImGui::SetCursorScreenPos(ImVec2(std::max(minimum.x + 120.0f * scale, maximum.x - padding - summaryWidth), textY));
        ImGui::TextColored(ScoreboardTheme::MutedText, "%s", summary);
        ImGui::SetCursorScreenPos(ImVec2(minimum.x, maximum.y + 6.0f * scale));
    }

    void Bubble(const char* label, const char* value, const float width, const ImU32 valueColor, const float height) {
        constexpr float rounding = 9.0f;
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImVec2 minimum = ImGui::GetCursorScreenPos();
        const ImVec2 maximum(minimum.x + width, minimum.y + height);
        draw->AddRectFilled(minimum, maximum, ScoreboardTheme::BubbleFill, rounding);
        draw->AddRect(minimum, maximum, WithAlpha(valueColor, 64), rounding, 0, 1.0f);
        draw->AddText(ImVec2(minimum.x + 11.0f, minimum.y + 7.0f), ScoreboardTheme::Muted(), label);

        const ImVec4 clip(minimum.x + 11.0f, minimum.y + 24.0f, maximum.x - 10.0f, maximum.y - 5.0f);
        draw->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(minimum.x + 11.0f, minimum.y + 26.0f), valueColor, value, nullptr, 0.0f, &clip);
        ImGui::Dummy(ImVec2(width, height));
    }

    void MetricBubble(const char* label, const char* value, const ImU32 valueColor) {
        constexpr float height = 40.0f;
        constexpr float rounding = 9.0f;
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImVec2 minimum = ImGui::GetCursorScreenPos();
        const float width = ImGui::GetContentRegionAvail().x;
        const ImVec2 maximum(minimum.x + width, minimum.y + height);
        draw->AddRectFilled(minimum, maximum, ScoreboardTheme::BubbleFill, rounding);
        draw->AddRect(minimum, maximum, WithAlpha(valueColor, 72), rounding, 0, 1.0f);

        const float textY = minimum.y + (height - ImGui::GetTextLineHeight()) * 0.5f;
        draw->AddText(ImVec2(minimum.x + 12.0f, textY), ScoreboardTheme::Muted(), label);

        // The value is right-aligned but never allowed to overlap the label.
        const float clipMaxX = maximum.x - 10.0f;
        const float clipMinX = std::min(minimum.x + ImGui::CalcTextSize(label).x + 26.0f, clipMaxX);
        const float valueX = std::max(clipMinX, maximum.x - ImGui::CalcTextSize(value).x - 12.0f);
        const ImVec4 clip(clipMinX, minimum.y + 4.0f, clipMaxX, maximum.y - 4.0f);
        draw->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(valueX, textY), valueColor, value, nullptr, 0.0f, &clip);
        ImGui::Dummy(ImVec2(width, height));
    }

    void Attribution() {
        ImGui::PushFont(nullptr, 12.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped("Data provided by Tempest Stats");
        ImGui::PopStyleColor();
        ImGui::PopFont();
    }
} // namespace ScoreboardLegacyWidgets
