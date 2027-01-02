#include "ScoreboardWidgets.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <optional>
#include <utility>
#include <vector>

#include "src/Features/PlayerProfileClient.h"
#include "src/Features/ScoreboardDataStore.h"
#include "src/Features/ScoreboardTheme.h"
#include "src/Overlay/Audience.h"
#include "src/Overlay/ChampionPortraits.h"
#include "src/Overlay/OverlayMenuTheme.h"
#include "src/Overlay/UiColor.h"
#include "src/Overlay/UiWidgets.h"
#include "src/Runtime/ProductExtension.h"
#include "src/ScoreboardState.h"
#include "src/State/StreamerMode.h"

namespace {
    using ScoreboardProduct::RowDensity;
    using UiColor::WithAlpha;

    constexpr float kChipHeight = 17.0f;
    constexpr float kChipIconSize = 11.0f;
    constexpr float kChipPadding = 5.0f;
    constexpr float kPi = 3.14159265f;

    const char* Plural(const int count, const char* one, const char* many) {
        return count == 1 ? one : many;
    }

    void TooltipTitle(const char* text, const ImU32 color) {
        ImGui::PushFont(OverlayMenuTheme::StrongFont(), 0.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(color));
        ImGui::TextUnformatted(text);
        ImGui::PopStyleColor();
        ImGui::PopFont();
    }

    void TooltipNote(const char* text) {
        ImGui::PushFont(nullptr, std::round(ImGui::GetFontSize() * 0.86f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(OverlayMenuTheme::Palette::TextMuted));
        ImGui::TextUnformatted(text);
        ImGui::PopStyleColor();
        ImGui::PopFont();
    }

    // Match Ledger's finding kinds, as the stats site words them.
    std::string FindingName(const std::string& kind) {
        static constexpr std::pair<std::string_view, const char*> kNames[] = {
            {"aim", "Aim"}, {"cooldown", "Cooldowns"}, {"ammo", "Ammo"}, {"ability", "Ability use"}, {"selfHeal", "Self-healing"}, {"damage", "Damage"}, {"speed", "Movement speed"}, {"none", "No automatic finding"},
        };
        for (const auto& [key, name] : kNames)
            if (kind == key) return name;
        std::string name = kind;
        if (!name.empty() && name[0] >= 'a' && name[0] <= 'z') name[0] = static_cast<char>(name[0] - 'a' + 'A');
        return name;
    }

    // A finding the cheat check called cheating is red, one it found suspicious orange.
    ImU32 LevelColor(const std::string& level) {
        if (level == "cheater") return OverlayMenuTheme::Palette::Danger;
        if (level == "suspicious") return OverlayMenuTheme::Palette::Warning;
        return OverlayMenuTheme::Palette::TextMuted;
    }

    void ColoredText(const char* text, const ImU32 color) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(color));
        ImGui::TextUnformatted(text);
        ImGui::PopStyleColor();
    }

    // Rows of a label and a muted count, the counts lined up in one column.
    struct CountRow {
        std::string label;
        ImU32 color;
        std::string count;
    };

    void CountRows(const std::vector<CountRow>& rows) {
        float labelWidth = 0.0f;
        for (const CountRow& row : rows)
            labelWidth = std::max(labelWidth, ImGui::CalcTextSize(row.label.c_str()).x);
        const float start = ImGui::GetCursorPosX();
        for (const CountRow& row : rows) {
            ColoredText(row.label.c_str(), row.color);
            ImGui::SameLine(start + labelWidth + ImGui::GetFontSize() * 1.2f);
            ColoredText(row.count.c_str(), OverlayMenuTheme::Palette::TextMuted);
        }
    }

    enum class PlatformKind {
        Xbox,
        PlayStation,
        Steam,
        Epic,
        HiRez,
    };

    bool ContainsInsensitive(const std::string_view text, const std::string_view needle) {
        if (needle.empty() || needle.size() > text.size()) return false;
        for (size_t start = 0; start <= text.size() - needle.size(); ++start) {
            bool matches = true;
            for (size_t index = 0; index < needle.size(); ++index) {
                const char left = text[start + index];
                const char right = needle[index];
                const char foldedLeft = left >= 'A' && left <= 'Z' ? left - 'A' + 'a' : left;
                const char foldedRight = right >= 'A' && right <= 'Z' ? right - 'A' + 'a' : right;
                if (foldedLeft != foldedRight) {
                    matches = false;
                    break;
                }
            }
            if (matches) return true;
        }
        return false;
    }

    PlatformKind PlatformKindFor(const std::string_view platform) {
        if (ContainsInsensitive(platform, "epic")) return PlatformKind::Epic;
        if (ContainsInsensitive(platform, "xbox")) return PlatformKind::Xbox;
        if (ContainsInsensitive(platform, "psn") || ContainsInsensitive(platform, "playstation")) return PlatformKind::PlayStation;
        if (ContainsInsensitive(platform, "steam")) return PlatformKind::Steam;
        return PlatformKind::HiRez;
    }

    float ShieldThickness(const float size) {
        return std::max(1.0f, size * 0.09f);
    }

    // Clockwise, as anti-aliased fills need.
    void ShieldOutlinePath(ImDrawList* draw, const ImVec2& minimum, const float size) {
        const auto point = [&](const float x, const float y) { return ImVec2(minimum.x + size * x, minimum.y + size * y); };
        draw->PathLineTo(point(0.5f, 0.06f));
        draw->PathLineTo(point(0.86f, 0.2f));
        draw->PathLineTo(point(0.86f, 0.46f));
        draw->PathBezierCubicCurveTo(point(0.86f, 0.72f), point(0.68f, 0.85f), point(0.5f, 0.94f));
        draw->PathBezierCubicCurveTo(point(0.32f, 0.85f), point(0.14f, 0.72f), point(0.14f, 0.46f));
        draw->PathLineTo(point(0.14f, 0.2f));
    }

    template<typename DrawIcon>
    float IconChip(const float x, const float centerY, const ImU32 fill, const float scale, DrawIcon&& drawIcon) {
        const float height = kChipHeight * scale;
        const float iconSize = kChipIconSize * scale;
        const float right = x + ScoreboardWidgets::IconChipWidth(scale);
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(x, centerY - height * 0.5f), ImVec2(right, centerY + height * 0.5f), fill, 5.0f * scale);
        drawIcon(ImVec2(x + kChipPadding * scale, centerY - iconSize * 0.5f), iconSize);
        return right;
    }

    // One line per account: the stats site's shield for what it is (filled red for a cheater,
    // half filled for an account shared with one, an outline for a suspected one), its name,
    // and the matches it was in the player's party. The counts start past `nameWidth`.
    void QueuedMateRows(const std::vector<PlayerProfileClient::QueuedMate>& mates, const float nameWidth) {
        const float icon = std::round(ImGui::GetFontSize() * 0.85f);
        const float iconGap = std::round(ImGui::GetFontSize() * 0.45f);
        const float start = ImGui::GetCursorPosX();
        for (const PlayerProfileClient::QueuedMate& mate : mates) {
            const ImVec2 line = ImGui::GetCursorScreenPos();
            const ImVec2 iconAt(line.x, line.y + std::round((ImGui::GetTextLineHeight() - icon) * 0.5f));
            if (mate.kind == "cheater") {
                ScoreboardWidgets::CheaterIcon(iconAt, icon, OverlayMenuTheme::Palette::Danger);
            } else if (mate.kind == "shared") {
                ScoreboardWidgets::SharedAccountIcon(iconAt, icon, ScoreboardTheme::SharedAccount);
            } else {
                ImDrawList* draw = ImGui::GetWindowDrawList();
                ShieldOutlinePath(draw, iconAt, icon);
                draw->PathStroke(OverlayMenuTheme::Palette::TextMuted, ImDrawFlags_Closed, ShieldThickness(icon));
            }
            ImGui::SetCursorPosX(start + icon + iconGap);
            Audience::NameText(StreamerMode::NamesOf(mate.name));
            char matches[32];
            std::snprintf(matches, sizeof(matches), "%d %s", mate.matches, Plural(mate.matches, "match", "matches"));
            ImGui::SameLine(start + icon + iconGap + nameWidth + ImGui::GetFontSize() * 1.2f);
            ColoredText(matches, OverlayMenuTheme::Palette::TextMuted);
        }
    }
} // namespace

namespace ScoreboardWidgets {
    float RowBaseHeight() {
        switch (ScoreboardProduct::state.rowDensity) {
            case RowDensity::Compact:
                return 38.0f;
            case RowDensity::Spacious:
                return 50.0f;
            case RowDensity::Standard:
            default:
                return 44.0f;
        }
    }

    float PortraitBaseSize() {
        switch (ScoreboardProduct::state.rowDensity) {
            case RowDensity::Compact:
                return 28.0f;
            case RowDensity::Spacious:
                return 36.0f;
            case RowDensity::Standard:
            default:
                return 32.0f;
        }
    }

    void EyeOffIcon(const ImVec2& minimum, const float size, const ImU32 color) {
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const auto point = [&](const float x, const float y) { return ImVec2(minimum.x + size * x, minimum.y + size * y); };
        const float thickness = std::max(1.0f, size * 0.09f);
        draw->PathLineTo(point(0.06f, 0.5f));
        draw->PathBezierCubicCurveTo(point(0.28f, 0.16f), point(0.72f, 0.16f), point(0.94f, 0.5f));
        draw->PathBezierCubicCurveTo(point(0.72f, 0.84f), point(0.28f, 0.84f), point(0.06f, 0.5f));
        draw->PathStroke(color, ImDrawFlags_Closed, thickness);
        draw->AddCircle(point(0.5f, 0.5f), size * 0.14f, color, 16, thickness);
        draw->AddLine(point(0.12f, 0.1f), point(0.88f, 0.9f), color, thickness);
    }

    void CheaterIcon(const ImVec2& minimum, const float size, const ImU32 color) {
        ImDrawList* draw = ImGui::GetWindowDrawList();
        ShieldOutlinePath(draw, minimum, size);
        draw->PathFillConvex(color);
        ShieldOutlinePath(draw, minimum, size);
        draw->PathStroke(color, ImDrawFlags_Closed, ShieldThickness(size));
    }

    void SharedAccountIcon(const ImVec2& minimum, const float size, const ImU32 color) {
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const auto point = [&](const float x, const float y) { return ImVec2(minimum.x + size * x, minimum.y + size * y); };
        // Clockwise, as anti-aliased fills need.
        draw->PathLineTo(point(0.5f, 0.06f));
        draw->PathLineTo(point(0.5f, 0.94f));
        draw->PathBezierCubicCurveTo(point(0.32f, 0.85f), point(0.14f, 0.72f), point(0.14f, 0.46f));
        draw->PathLineTo(point(0.14f, 0.2f));
        draw->PathFillConvex(color);
        ShieldOutlinePath(draw, minimum, size);
        draw->PathStroke(color, ImDrawFlags_Closed, ShieldThickness(size));
    }

    float IconChipWidth(const float scale) {
        return (kChipPadding + kChipIconSize + kChipPadding) * scale;
    }

    float CheaterChip(const float x, const float centerY, const ImU32 iconColor, const float scale) {
        return IconChip(x, centerY, OverlayMenuTheme::Palette::Danger, scale, [iconColor](const ImVec2& minimum, const float size) { CheaterIcon(minimum, size, iconColor); });
    }

    float SharedAccountChip(const float x, const float centerY, const float scale) {
        return IconChip(x, centerY, WithAlpha(ScoreboardTheme::SharedAccount, 40), scale, [](const ImVec2& minimum, const float size) { SharedAccountIcon(minimum, size, ScoreboardTheme::SharedAccount); });
    }

    void QueuedWithCheatersIcon(const ImVec2& minimum, const float size, const ImU32 color) {
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const auto point = [&](const float x, const float y) { return ImVec2(minimum.x + size * x, minimum.y + size * y); };
        const auto person = [&](const float x, const float headY, const float headRadius, const float shouldersY, const float shouldersRadius, const ImU32 fill) {
            draw->AddCircleFilled(point(x, headY), size * headRadius, fill, 16);
            draw->PathArcTo(point(x, shouldersY), size * shouldersRadius, kPi, kPi * 2.0f);
            draw->PathFillConvex(fill);
        };
        person(0.70f, 0.30f, 0.15f, 0.90f, 0.26f, UiColor::ScaleAlpha(color, 0.55f));
        person(0.36f, 0.36f, 0.17f, 0.96f, 0.32f, color);
    }

    void CheaterTooltip(const ImVec2& minimum, const ImVec2& maximum, const PlayerProfileClient::MarkDetails* marks) {
        if (!ImGui::IsWindowHovered() || !ImGui::IsMouseHoveringRect(minimum, maximum)) return;
        if (!marks || (marks->reports == 0 && !marks->flagged)) {
            UiWidgets::Tooltip("Flagged as a cheater");
            return;
        }
        UiWidgets::BeginTooltip();
        TooltipTitle("Cheater", OverlayMenuTheme::Palette::Danger);
        char text[128];
        if (marks->reports > 0) {
            std::snprintf(text, sizeof(text), "Confirmed from %d %s by %d %s", marks->reports, Plural(marks->reports, "report", "reports"), marks->reporters, Plural(marks->reporters, "player", "players"));
            TooltipNote(text);
        }
        if (marks->flagged) TooltipNote("The stats site flagged this account");
        if (!marks->findings.empty()) {
            ImGui::Dummy(ImVec2(0.0f, 4.0f));
            TooltipNote("Found in the reports");
            std::vector<CountRow> rows;
            for (const PlayerProfileClient::ReportFinding& finding : marks->findings) {
                std::snprintf(text, sizeof(text), "%d %s", finding.count, Plural(finding.count, "report", "reports"));
                rows.push_back({FindingName(finding.kind), LevelColor(finding.level), text});
            }
            CountRows(rows);
        }
        UiWidgets::EndTooltip();
    }

    void SharedAccountTooltip(const ImVec2& minimum, const ImVec2& maximum) {
        if (!ImGui::IsWindowHovered() || !ImGui::IsMouseHoveringRect(minimum, maximum)) return;
        UiWidgets::BeginTooltip();
        TooltipTitle("Shared with a cheater", ScoreboardTheme::SharedAccount);
        TooltipNote("A cheater also plays on this account");
        UiWidgets::EndTooltip();
    }

    void QueuedWithCheatersTooltip(const ImVec2& minimum, const ImVec2& maximum, const int matches, const PlayerProfileClient::MarkDetails* marks) {
        if (!ImGui::IsWindowHovered() || !ImGui::IsMouseHoveringRect(minimum, maximum)) return;
        char text[128];
        if (!marks || marks->withCheaters.accounts.empty()) {
            std::snprintf(text, sizeof(text), "%d matches in 90 days with a cheater in their party", matches);
            UiWidgets::Tooltip(text);
            return;
        }
        const auto wonPercent = [](const PlayerProfileClient::QueuedGroup& queued) { return queued.matches > 0 ? static_cast<int>(std::lround(100.0 * queued.wins / queued.matches)) : 0; };
        UiWidgets::BeginTooltip();
        // Both groups' counts in one column.
        float nameWidth = 0.0f;
        for (const PlayerProfileClient::QueuedGroup* queued : {&marks->withCheaters, &marks->withPossible})
            for (const PlayerProfileClient::QueuedMate& mate : queued->accounts)
                nameWidth = std::max(nameWidth, Audience::NameWidth(StreamerMode::NamesOf(mate.name), [](const char* name) { return ImGui::CalcTextSize(name).x; }));
        TooltipTitle("Queued with cheaters", ScoreboardTheme::QueuedWithCheaters);
        std::snprintf(text, sizeof(text), "%d matches together in the last %d days, %d%% won", marks->withCheaters.matches, marks->queuedDays, wonPercent(marks->withCheaters));
        TooltipNote(text);
        ImGui::Dummy(ImVec2(0.0f, 2.0f));
        QueuedMateRows(marks->withCheaters.accounts, nameWidth);
        if (!marks->withPossible.accounts.empty()) {
            ImGui::Dummy(ImVec2(0.0f, 4.0f));
            std::snprintf(text, sizeof(text), "%d more matches with possible cheaters, %d%% won", marks->withPossible.matches, wonPercent(marks->withPossible));
            TooltipNote(text);
            ImGui::Dummy(ImVec2(0.0f, 2.0f));
            QueuedMateRows(marks->withPossible.accounts, nameWidth);
        }
        UiWidgets::EndTooltip();
    }

    void PlatformIcon(const std::string_view platform, const ImVec2& minimum, const float size, const ImU32 color) {
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImU32 cutout = IM_COL32(24, 28, 42, 255);
        const auto point = [&](const float x, const float y) { return ImVec2(minimum.x + size * x, minimum.y + size * y); };
        const ImVec2 center = point(0.5f, 0.5f);
        const float thickness = size * 0.085f;

        switch (PlatformKindFor(platform)) {
            case PlatformKind::Xbox:
                draw->AddCircleFilled(center, size * 0.46f, color, 24);
                draw->AddBezierCubic(point(0.19f, 0.15f), point(0.48f, 0.22f), point(0.72f, 0.59f), point(0.82f, 0.83f), cutout, thickness * 1.6f);
                draw->AddBezierCubic(point(0.81f, 0.15f), point(0.52f, 0.22f), point(0.28f, 0.59f), point(0.18f, 0.83f), cutout, thickness * 1.6f);
                break;
            case PlatformKind::PlayStation:
                draw->PathLineTo(point(0.36f, 0.08f));
                draw->PathBezierCubicCurveTo(point(0.78f, 0.12f), point(0.81f, 0.53f), point(0.56f, 0.51f));
                draw->PathLineTo(point(0.56f, 0.28f));
                draw->PathBezierCubicCurveTo(point(0.56f, 0.22f), point(0.51f, 0.20f), point(0.49f, 0.20f));
                draw->PathLineTo(point(0.49f, 0.84f));
                draw->PathLineTo(point(0.36f, 0.79f));
                draw->PathFillConcave(color);
                draw->AddBezierCubic(point(0.29f, 0.58f), point(-0.02f, 0.67f), point(0.02f, 0.81f), point(0.30f, 0.79f), color, thickness);
                draw->AddBezierCubic(point(0.58f, 0.61f), point(0.94f, 0.50f), point(1.10f, 0.67f), point(0.57f, 0.85f), color, thickness);
                break;
            case PlatformKind::Steam:
                draw->AddLine(point(0.41f, 0.64f), point(0.65f, 0.32f), color, thickness * 2.5f);
                draw->AddCircleFilled(point(0.68f, 0.30f), size * 0.25f, color, 20);
                draw->AddCircleFilled(point(0.68f, 0.30f), size * 0.15f, cutout, 20);
                draw->AddCircleFilled(point(0.34f, 0.71f), size * 0.21f, color, 20);
                draw->AddCircleFilled(point(0.34f, 0.71f), size * 0.13f, cutout, 20);
                draw->AddLine(point(0.06f, 0.58f), point(0.34f, 0.71f), color, thickness * 1.6f);
                break;
            case PlatformKind::Epic: {
                const ImVec2 shield[] = {point(0.10f, 0.05f), point(0.90f, 0.05f), point(0.90f, 0.78f), point(0.50f, 0.98f), point(0.10f, 0.78f)};
                draw->AddConvexPolyFilled(shield, IM_ARRAYSIZE(shield), color);
                const float stroke = size * 0.045f;
                const auto line = [&](const float x1, const float y1, const float x2, const float y2) { draw->AddLine(point(x1, y1), point(x2, y2), cutout, stroke); };
                line(0.21f, 0.28f, 0.21f, 0.59f);
                line(0.21f, 0.28f, 0.31f, 0.28f);
                line(0.21f, 0.43f, 0.29f, 0.43f);
                line(0.21f, 0.59f, 0.31f, 0.59f);
                line(0.39f, 0.59f, 0.39f, 0.28f);
                line(0.39f, 0.28f, 0.49f, 0.28f);
                line(0.49f, 0.28f, 0.49f, 0.43f);
                line(0.49f, 0.43f, 0.39f, 0.43f);
                line(0.58f, 0.28f, 0.58f, 0.59f);
                line(0.78f, 0.28f, 0.68f, 0.28f);
                line(0.68f, 0.28f, 0.68f, 0.59f);
                line(0.68f, 0.59f, 0.78f, 0.59f);
                line(0.36f, 0.75f, 0.64f, 0.75f);
                break;
            }
            case PlatformKind::HiRez:
                draw->AddRectFilled(point(0.05f, 0.12f), point(0.95f, 0.71f), color, size * 0.08f);
                draw->AddRectFilled(point(0.14f, 0.21f), point(0.86f, 0.60f), cutout, size * 0.025f);
                draw->AddRectFilled(point(0.43f, 0.68f), point(0.57f, 0.84f), color);
                draw->AddLine(point(0.27f, 0.88f), point(0.73f, 0.88f), color, thickness);
                break;
        }
    }

    void ChampionPortrait(const std::string& champion, const ImVec2& position, float size, ImU32 border, bool pending) {
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImVec2 maximum(position.x + size, position.y + size);
        constexpr float rounding = 5.0f;
        if (pending) border = WithAlpha(border, 70);
        if (const ImTextureID portrait = ChampionPortraits::Get(champion)) {
            const ImU32 tint = pending ? IM_COL32(150, 150, 150, 110) : IM_COL32_WHITE;
            draw->AddImageRounded(portrait, position, maximum, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), tint, rounding);
        } else {
            draw->AddRectFilled(position, maximum, OverlayMenuTheme::Palette::Fill, rounding);
            const ImVec2 textSize = ImGui::CalcTextSize("?");
            draw->AddText(ImVec2(position.x + (size - textSize.x) * 0.5f, position.y + (size - textSize.y) * 0.5f), OverlayMenuTheme::Palette::TextMuted, "?");
        }
        draw->AddRect(position, maximum, border, rounding);
    }

    void PlayerPortrait(const Scoreboard::PlayerEntry& player, const ImVec2& position, const float size, const ImU32 border) {
        std::optional<Audience::Only> only;
        if (player.championUnrevealed && !player.champion.empty() && ProductExtension::Viewers()) {
            only.emplace(ImGui::GetWindowDrawList(), Audience::Who::Viewers);
            ChampionPortrait({}, position, size, border);
            only.reset();
            only.emplace(ImGui::GetWindowDrawList(), Audience::Who::Player);
        }
        ChampionPortrait(player.champion, position, size, border, player.championPending);
    }

    void CopyOnClick(const char* id, const ImVec2& minimum, const ImVec2& maximum, float underlineY, ImU32 color, const std::string& text) {
        static ImGuiID copiedItem = 0;
        static double copiedAt = 0.0;
        if (text.empty() || maximum.x <= minimum.x || maximum.y <= minimum.y) return;
        ImGui::SetCursorScreenPos(minimum);
        const bool clicked = ImGui::InvisibleButton(id, ImVec2(maximum.x - minimum.x, maximum.y - minimum.y));
        const ImGuiID item = ImGui::GetItemID();
        if (clicked) {
            ImGui::SetClipboardText(text.c_str());
            copiedItem = item;
            copiedAt = ImGui::GetTime();
        }
        const bool copied = copiedItem == item && ImGui::GetTime() - copiedAt < 1.0;
        const bool hovered = ImGui::IsItemHovered();
        if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (!hovered && !copied) return;
        ImGui::GetWindowDrawList()->AddLine(ImVec2(minimum.x, underlineY), ImVec2(maximum.x, underlineY), copied ? ScoreboardTheme::Ally : color, 1.0f);
    }
} // namespace ScoreboardWidgets
