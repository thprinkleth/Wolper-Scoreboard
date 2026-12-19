#include "ScoreboardLoadoutView.h"

#include <algorithm>
#include <cfloat>
#include <span>

#include "ext/imgui/imgui.h"
#include "src/Features/ScoreboardFormat.h"
#include "src/Features/ScoreboardLoadoutIcons.h"
#include "src/Features/ScoreboardTheme.h"
#include "src/Game/LoadoutCatalogue.h"
#include "src/Overlay/OverlayMenuTheme.h"
#include "src/Overlay/UiColor.h"

namespace {
    using LoadoutCatalogue::Entry;
    using LoadoutCatalogue::ItemCategory;
    using LoadoutCatalogue::Kind;
    using ScoreboardWidgets::PortraitSize;
    using UiColor::WithAlpha;

    namespace Palette = OverlayMenuTheme::Palette;

    constexpr float kIconRounding = 5.0f;
    constexpr float kTooltipPadding = 10.0f;
    constexpr float kTooltipWidth = 250.0f;
    constexpr float kTooltipIconSize = 40.0f;
    constexpr float kTooltipTextSize = 13.0f;
    constexpr float kTooltipNameSize = 15.0f;
    constexpr float kMinTooltipNameSize = 11.0f;
    constexpr float kMaxTooltipScale = 1.15f;
    constexpr float kBadgeHeight = 13.0f;
    constexpr ImU32 kCardBorder = IM_COL32(196, 202, 214, 72);
    constexpr ImU32 kEmptySlotFill = IM_COL32(9, 12, 20, 145);
    constexpr ImU32 kEmptySlotBorder = IM_COL32(255, 255, 255, 20);

    struct LevelSegmentStyle {
        float width;
        float height;
        float gap;
        float bottomInset;
    };

    constexpr LevelSegmentStyle kItemSegments{6.5f, 2.5f, 2.0f, 2.5f};

    // The wiki's category colors, brightened to read on the dark scoreboard.
    ImU32 CategoryColor(const ItemCategory category) {
        switch (category) {
            case ItemCategory::Defense:
                return IM_COL32(56, 168, 226, 255);
            case ItemCategory::Utility:
                return IM_COL32(239, 186, 21, 255);
            case ItemCategory::Healing:
                return IM_COL32(0, 196, 160, 255);
            case ItemCategory::Offense:
                return IM_COL32(226, 74, 66, 255);
            case ItemCategory::None:
                break;
        }
        return ScoreboardTheme::Muted();
    }

    const Entry* FindEntry(const int deviceId, const Kind kind) {
        const Entry* entry = LoadoutCatalogue::Find(deviceId);
        return entry && entry->kind == kind ? entry : nullptr;
    }

    bool IsHovered(const bool describe, const ImVec2& minimum, const ImVec2& maximum) {
        return describe && ImGui::IsMouseHoveringRect(minimum, maximum);
    }

    void DrawEmptySlotPlaceholder(ImDrawList* draw, const ImVec2& minimum, const ImVec2& maximum, const float size) {
        const float rounding = std::min(kIconRounding, size * 0.2f);
        draw->AddRectFilled(minimum, maximum, kEmptySlotFill, rounding);
        draw->AddRect(minimum, maximum, kEmptySlotBorder, rounding, 0, 1.0f);
    }

    // A blank tile while game art loads, or a question mark when it is unknown.
    void DrawIconPlaceholder(ImDrawList* draw, const ImVec2& minimum, const ImVec2& maximum, const bool loading) {
        draw->AddRectFilled(minimum, maximum, OverlayMenuTheme::Palette::Fill, kIconRounding);
        if (loading) return;
        const ImVec2 textSize = ImGui::CalcTextSize("?");
        draw->AddText(ImVec2((minimum.x + maximum.x - textSize.x) * 0.5f, (minimum.y + maximum.y - textSize.y) * 0.5f), OverlayMenuTheme::Palette::TextMuted, "?");
    }

    void DrawIcon(ImDrawList* draw, const Entry* entry, const ImVec2& minimum, const float size) {
        const ImVec2 maximum(minimum.x + size, minimum.y + size);
        const ScoreboardLoadoutIcons::Icon icon = entry ? ScoreboardLoadoutIcons::Get(*entry, size) : ScoreboardLoadoutIcons::Icon{};
        if (!icon.texture) {
            DrawIconPlaceholder(draw, minimum, maximum, icon.loading);
            return;
        }
        draw->AddImageRounded(icon.texture, minimum, maximum, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), IM_COL32_WHITE, kIconRounding);
    }

    // `levels` segments along the bottom edge of an icon; filled segments show the level.
    void DrawLevelSegments(ImDrawList* draw, const ImVec2& iconMinimum, const float iconSize, const int level, const int levels, const ImU32 color, const LevelSegmentStyle& style) {
        const float width = style.width * levels + style.gap * (levels - 1);
        const float left = iconMinimum.x + (iconSize - width) * 0.5f;
        const float top = iconMinimum.y + iconSize - style.height - style.bottomInset;
        const float rounding = style.height * 0.5f;
        draw->AddRectFilled(ImVec2(left - 1.5f, top - 1.5f), ImVec2(left + width + 1.5f, top + style.height + 1.5f), ScoreboardTheme::MarkerFill, rounding + 1.5f);
        for (int index = 0; index < levels; ++index) {
            const float x = left + static_cast<float>(index) * (style.width + style.gap);
            draw->AddRectFilled(ImVec2(x, top), ImVec2(x + style.width, top + style.height), index < level ? color : IM_COL32(255, 255, 255, 48), rounding);
        }
    }

    // The card's level in the bottom-right corner, as loadouts show it in game.
    void DrawLevelBadge(ImDrawList* draw, const ImVec2& iconMinimum, const float iconSize, const int level, const bool) {
        if (level <= 0) return;
        const float scale = iconSize / PortraitSize;
        const float height = kBadgeHeight * scale;
        const ScoreboardFormat::Text label = ScoreboardFormat::Integer(level);
        ImGui::PushFont(OverlayMenuTheme::StrongFont(), 11.5f * scale);
        const ImVec2 textSize = ImGui::CalcTextSize(label.c_str());
        const float width = std::max(height, textSize.x + 5.0f * scale);
        const ImVec2 maximum(iconMinimum.x + iconSize - 1.0f, iconMinimum.y + iconSize - 1.0f);
        const ImVec2 minimum(maximum.x - width, maximum.y - height);
        draw->AddRectFilled(minimum, maximum, ScoreboardTheme::MarkerFill, 3.0f * scale);
        draw->AddText(ImVec2(minimum.x + (width - textSize.x) * 0.5f, minimum.y + (height - textSize.y) * 0.5f), ImGui::GetColorU32(ScoreboardTheme::TitleText), label.c_str());
        ImGui::PopFont();
    }

    // Every tooltip size is set here, since the scoreboard's own font size would otherwise carry into them.
    bool BeginLoadoutTooltip(const float scale) {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(kTooltipPadding * scale, kTooltipPadding * scale));
        const bool open = ImGui::BeginTooltip();
        ImGui::PopStyleVar();
        if (open) ImGui::PushFont(nullptr, kTooltipTextSize * scale);
        return open;
    }

    void EndLoadoutTooltip() {
        ImGui::PopFont();
        ImGui::EndTooltip();
    }

    // A small icon beside the name and level, with the description under both.
    void LoadoutTooltip(const Entry& entry, const int level, const int levels, const float scale) {
        if (!BeginLoadoutTooltip(scale)) return;
        const float width = kTooltipWidth * scale;
        const float iconSize = kTooltipIconSize * scale;
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        DrawIcon(draw, &entry, origin, iconSize);

        const float textLeft = origin.x + iconSize + 10.0f * scale;
        const float textWidth = origin.x + width - textLeft;
        ImFont* strong = OverlayMenuTheme::StrongFont();
        const float naturalName = strong->CalcTextSizeA(kTooltipNameSize * scale, FLT_MAX, 0.0f, entry.name).x;
        const float nameSize = naturalName > textWidth ? std::max(kMinTooltipNameSize * scale, kTooltipNameSize * scale * textWidth / naturalName) : kTooltipNameSize * scale;
        const bool showLevel = level > 0 && levels > 0;
        const float pipHeight = 4.0f * scale;
        const float blockHeight = nameSize + (showLevel ? 7.0f * scale + pipHeight : 0.0f);
        const float nameTop = origin.y + (iconSize - blockHeight) * 0.5f;
        draw->PushClipRect(ImVec2(textLeft, origin.y), ImVec2(origin.x + width, origin.y + iconSize), true);
        draw->AddText(strong, nameSize, ImVec2(textLeft, nameTop), ImGui::GetColorU32(ScoreboardTheme::TitleText), entry.name);
        draw->PopClipRect();
        if (showLevel) {
            const float pipWidth = 12.0f * scale;
            const float pipGap = 3.0f * scale;
            const float pipTop = nameTop + nameSize + 7.0f * scale;
            for (int index = 0; index < levels; ++index) {
                const float x = textLeft + static_cast<float>(index) * (pipWidth + pipGap);
                draw->AddRectFilled(ImVec2(x, pipTop), ImVec2(x + pipWidth, pipTop + pipHeight), index < level ? ScoreboardTheme::Neutral : IM_COL32(255, 255, 255, 48), pipHeight * 0.5f);
            }
        }
        ImGui::Dummy(ImVec2(width, iconSize + 8.0f * scale));

        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
        ImGui::TextUnformatted(LoadoutCatalogue::Description(entry, level).c_str());
        ImGui::PopTextWrapPos();
        EndLoadoutTooltip();
    }

    const char* KindLabel(const Kind kind) {
        switch (kind) {
            case Kind::Item:
                return "item";
            case Kind::Talent:
                return "talent";
            case Kind::Card:
                return "card";
            case Kind::Passive:
                return "passive";
        }
        return "";
    }

    // Tooltips follow the scoreboard's size only a little, and never shrink below their base, so
    // the menu's small preview stays readable and a large scoreboard's stay modest.
    void EntryTooltip(const Entry* entry, const Kind kind, const int deviceId, const int level, const float scoreboardScale) {
        const float scale = std::clamp(scoreboardScale, 1.0f, kMaxTooltipScale);
        if (!entry) {
            if (!BeginLoadoutTooltip(scale)) return;
            ImGui::Text("Unknown %s", KindLabel(kind));
            ImGui::TextDisabled("Device %d is not in the loadout catalogue.", deviceId);
            EndLoadoutTooltip();
            return;
        }
        LoadoutTooltip(*entry, kind == Kind::Item || kind == Kind::Card ? level : 0, kind == Kind::Card ? LoadoutCatalogue::CardLevels : 0, scale);
    }

    // A row of card or item icons with their levels, starting at `start`.
    void SlotRow(const std::span<const Scoreboard::LoadoutSlot> slots, const Kind kind, const ImVec2& start, const float size, const float gap, const float scoreboardScale, const bool describe, const bool showPlaceholders, const bool highlightMaxCards) {
        const float left = start.x;
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const float scale = size / PortraitSize;
        const LevelSegmentStyle segments{kItemSegments.width * scale, kItemSegments.height * scale, kItemSegments.gap * scale, kItemSegments.bottomInset * scale};

        for (std::size_t index = 0; index < slots.size(); ++index) {
            const Scoreboard::LoadoutSlot& slot = slots[index];
            const ImVec2 minimum(left + static_cast<float>(index) * (size + gap), start.y);
            const ImVec2 maximum(minimum.x + size, minimum.y + size);
            if (slot.deviceId <= 0) {
                if (showPlaceholders) DrawEmptySlotPlaceholder(draw, minimum, maximum, size);
                continue;
            }

            const Entry* entry = FindEntry(slot.deviceId, kind);
            DrawIcon(draw, entry, minimum, size);
            if (kind == Kind::Item) {
                const ImU32 color = entry ? CategoryColor(entry->category) : ScoreboardTheme::Muted();
                draw->AddRect(minimum, maximum, WithAlpha(color, 165), kIconRounding, 0, 1.1f);
                DrawLevelSegments(draw, minimum, size, slot.level, LoadoutCatalogue::ItemLevels, color, segments);
            } else {
                draw->AddRect(minimum, maximum, kCardBorder, kIconRounding);
                DrawLevelBadge(draw, minimum, size, slot.level, highlightMaxCards);
            }
            if (IsHovered(describe, minimum, maximum)) EntryTooltip(entry, kind, slot.deviceId, slot.level, scoreboardScale);
        }
    }
} // namespace

namespace ScoreboardLoadoutView {
    void PassiveIcon(const Scoreboard::PlayerEntry& player, const ImVec2& minimum, const float size, const float scoreboardScale, const bool describe) {
        const Entry* passive = FindEntry(player.passiveId, Kind::Passive);
        const ImVec2 maximum(minimum.x + size, minimum.y + size);
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(minimum, maximum, Palette::Raised, kIconRounding);
        DrawIcon(draw, passive, minimum, size);
        if (IsHovered(describe, minimum, maximum)) EntryTooltip(passive, Kind::Passive, player.passiveId, 0, scoreboardScale);
    }

    void TalentAt(const Scoreboard::PlayerEntry& player, const ImVec2& minimum, const float iconSize, const float scoreboardScale, const bool describe) {
        if (player.talentId <= 0) return;
        const Entry* talent = FindEntry(player.talentId, Kind::Talent);
        DrawIcon(ImGui::GetWindowDrawList(), talent, minimum, iconSize);
        if (IsHovered(describe, minimum, ImVec2(minimum.x + iconSize, minimum.y + iconSize))) EntryTooltip(talent, Kind::Talent, player.talentId, 0, scoreboardScale);
    }

    void CardsAt(const Scoreboard::PlayerEntry& player, const ImVec2& minimum, const float iconSize, const float gap, const float scoreboardScale, const bool describe, const bool showPlaceholders, const bool highlightMaxCards) {
        SlotRow(player.cards, Kind::Card, minimum, iconSize, gap, scoreboardScale, describe, showPlaceholders, highlightMaxCards);
    }

    void ItemsAt(const Scoreboard::PlayerEntry& player, const ImVec2& minimum, const float iconSize, const float gap, const float scoreboardScale, const bool describe, const bool showPlaceholders) {
        SlotRow(player.items, Kind::Item, minimum, iconSize, gap, scoreboardScale, describe, showPlaceholders, false);
    }
} // namespace ScoreboardLoadoutView
