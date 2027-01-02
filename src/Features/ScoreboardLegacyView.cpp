#include "ScoreboardLegacyView.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "ext/imgui/imgui.h"
#include "src/Features/PlayerProfileClient.h"
#include "src/Features/ScoreboardFormat.h"
#include "src/Features/ScoreboardLegacyWidgets.h"
#include "src/Features/ScoreboardLoadoutView.h"
#include "src/Features/ScoreboardMute.h"
#include "src/Features/ScoreboardTheme.h"
#include "src/Features/ScoreboardWidgets.h"
#include "src/Overlay/Audience.h"
#include "src/Overlay/OverlayMenuTheme.h"
#include "src/Overlay/UiColor.h"
#include "src/Overlay/UiWidgets.h"
#include "src/ScoreboardState.h"
#include "src/State/StreamerMode.h"

namespace {
    using namespace ScoreboardLegacyWidgets;
    using ScoreboardFormat::Text;
    using ScoreboardWidgets::PortraitSize;
    using ScoreboardWidgets::RowVerticalPad;
    using UiColor::WithAlpha;

    const ImVec4 kAllyText(0.27f, 0.62f, 1.00f, 1.00f);
    const ImVec4 kEnemyText(1.00f, 0.34f, 0.40f, 1.00f);
    constexpr ImU32 kCreditsColor = IM_COL32(255, 205, 92, 255);

    // Sizes below are at scale 1, as 5.0.0 drew them.
    constexpr float kStatusBubbleRadius = 4.0f;
    constexpr float kTau = 6.28318530717958647692f;
    constexpr float kPlatformIconWidth = 18.0f;
    constexpr float kPlatformIconGap = 7.0f;
    constexpr float kMuteButtonSize = 24.0f;
    constexpr float kMuteButtonGap = 3.0f;
    constexpr float kSlotGap = 6.0f;

    float g_scale = 1.0f;

    float S(const float value) {
        return value * g_scale;
    }

    struct Totals {
        int kills = 0;
        int deaths = 0;
        int assists = 0;
        long long credits = 0;
        long long damage = 0;
        long long healing = 0;
        // Matchmaking ratings of the players who have one.
        double ratingSum = 0.0;
        int rated = 0;
    };

    // ---- Cells ---------------------------------------------------------

    // Reserves the cell and returns where a row of `count` icons starts, centered in it.
    ImVec2 SlotRowStart(const int count) {
        ImGui::TableNextColumn();
        const ImVec2 start = ImGui::GetCursorScreenPos();
        const float width = ImGui::GetContentRegionAvail().x;
        ImGui::Dummy(ImVec2(width, S(PortraitSize)));
        const float rowWidth = ScoreboardLoadoutView::SlotRowWidth(count, S(PortraitSize), S(kSlotGap));
        return ImVec2(start.x + std::max(0.0f, (width - rowWidth) * 0.5f), start.y);
    }

    void TalentCell(const Scoreboard::PlayerEntry& player) {
        ScoreboardLoadoutView::TalentAt(player, SlotRowStart(1), S(PortraitSize), g_scale, true);
    }

    void CardsCell(const Scoreboard::PlayerEntry& player) {
        ScoreboardLoadoutView::CardsAt(player, SlotRowStart(Scoreboard::CardSlotCount), S(PortraitSize), S(kSlotGap), g_scale, true, true, false);
    }

    void ItemsCell(const Scoreboard::PlayerEntry& player) {
        ScoreboardLoadoutView::ItemsAt(player, SlotRowStart(Scoreboard::ItemSlotCount), S(PortraitSize), S(kSlotGap), g_scale, true, true);
    }

    // ---- Columns -------------------------------------------------------

    enum class Column {
        Kda,
        Credits,
        Objective,
        Damage,
        Shielding,
        Healing,
        Ping,
        Talent,
        Cards,
        Items,
    };

    struct ColumnSpec {
        Column id;
        const char* header;
        float width;
        const char* secondaryHeader = nullptr;
    };

    constexpr float kTalentColumnWidth = 56.0f;
    constexpr float kCardsColumnWidth = ScoreboardLoadoutView::SlotRowWidth(Scoreboard::CardSlotCount, PortraitSize, kSlotGap);
    constexpr float kItemsColumnWidth = ScoreboardLoadoutView::SlotRowWidth(Scoreboard::ItemSlotCount, PortraitSize, kSlotGap);

    constexpr ColumnSpec kFullColumns[] = {
        {Column::Kda, "K / D / A", 104.0f}, {Column::Credits, "CREDITS", 66.0f}, {Column::Objective, "OBJ", 48.0f}, {Column::Damage, "DAMAGE", 76.0f, "TAKEN"}, {Column::Shielding, "SHIELD", 76.0f}, {Column::Healing, "HEALING", 76.0f, "SELF"}, {Column::Ping, "PING", 52.0f},
    };
    constexpr ColumnSpec kCompactColumns[] = {
        {Column::Kda, "K / D / A", 86.0f},
        {Column::Damage, "DAMAGE", 74.0f, "TAKEN"},
        {Column::Healing, "HEALING", 74.0f, "SELF"},
        {Column::Ping, "PING", 48.0f},
    };
    constexpr ColumnSpec kNarrowColumns[] = {
        {Column::Kda, "K / D / A", 76.0f},
        {Column::Damage, "DAMAGE", 60.0f, "TAKEN"},
        {Column::Ping, "PING", 42.0f},
    };

    constexpr float kFullLayoutWidth = 900.0f;
    constexpr float kNarrowLayoutWidth = 660.0f;

    // The scoreboard sheds columns rather than squeezing them on small displays.
    // Widths here are at scale 1.
    std::span<const ColumnSpec> ColumnsFor(const float width) {
        if (width < kNarrowLayoutWidth) return kNarrowColumns;
        if (width < kFullLayoutWidth) return kCompactColumns;
        return kFullColumns;
    }

    // The items tab keeps the stats tab's K / D / A column and replaces the rest.
    constexpr ColumnSpec kLoadoutColumns[] = {
        kFullColumns[0],
        {Column::Talent, "TALENT", kTalentColumnWidth},
        {Column::Cards, "CARDS", kCardsColumnWidth},
        {Column::Items, "ITEMS", kItemsColumnWidth},
    };
    constexpr ColumnSpec kCompactLoadoutColumns[] = {
        kCompactColumns[0],
        {Column::Talent, "TALENT", kTalentColumnWidth},
        {Column::Items, "ITEMS", kItemsColumnWidth},
    };
    constexpr ColumnSpec kNarrowLoadoutColumns[] = {
        kNarrowColumns[0],
        {Column::Items, "ITEMS", kItemsColumnWidth},
    };

    std::span<const ColumnSpec> LoadoutColumnsFor(const float width) {
        if (width < kNarrowLayoutWidth) return kNarrowLoadoutColumns;
        if (width < kFullLayoutWidth) return kCompactLoadoutColumns;
        return kLoadoutColumns;
    }

    float ColumnsWidth(const std::span<const ColumnSpec> columns) {
        float total = 0.0f;
        for (const ColumnSpec& column : columns) {
            total += S(column.width) + ImGui::GetStyle().CellPadding.x * 2.0f;
        }
        return total;
    }

    // ---- Rows ----------------------------------------------------------

    void Accumulate(Totals& totals, const Scoreboard::PlayerEntry& player) {
        totals.kills += player.kills;
        totals.deaths += player.deaths;
        totals.assists += player.assists;
        totals.credits += player.credits;
        totals.damage += player.damageDealt;
        totals.healing += player.healingDone;
        if (player.lobby.HasRating()) {
            totals.ratingSum += player.lobby.rating;
            ++totals.rated;
        }
    }

    void SortPlayers(std::vector<const Scoreboard::PlayerEntry*>& players, const ScoreboardProduct::SortMode mode) {
        const auto by = [&players](auto&& rank) {
            std::sort(players.begin(), players.end(), [&rank](const Scoreboard::PlayerEntry* left, const Scoreboard::PlayerEntry* right) {
                if (left->redacted != right->redacted) return !left->redacted;
                const auto leftRank = rank(*left);
                const auto rightRank = rank(*right);
                if (leftRank != rightRank) return leftRank > rightRank;
                if (left->name != right->name) return left->name < right->name;
                return left->playerId < right->playerId;
            });
        };
        switch (mode) {
            case ScoreboardProduct::SortMode::Kda:
                by([](const Scoreboard::PlayerEntry& player) { return ScoreboardFormat::KdaRatio(player.kills, player.deaths, player.assists); });
                break;
            case ScoreboardProduct::SortMode::Credits:
                by([](const Scoreboard::PlayerEntry& player) { return player.credits; });
                break;
            case ScoreboardProduct::SortMode::Damage:
                by([](const Scoreboard::PlayerEntry& player) { return player.damageDealt; });
                break;
            case ScoreboardProduct::SortMode::Rating:
                by([](const Scoreboard::PlayerEntry& player) { return player.lobby.rating; });
                break;
            case ScoreboardProduct::SortMode::None:
                std::stable_sort(players.begin(), players.end(), [](const Scoreboard::PlayerEntry* left, const Scoreboard::PlayerEntry* right) { return !left->redacted && right->redacted; });
                break;
        }
    }

    void CommunicationIcon(ImDrawList* draw, const ImVec2 center, const float size, ImU32 color, const int flags) {
        const bool voice = (flags & 1) != 0;
        const bool muted = (flags & 2) != 0;
        if (muted) color = WithAlpha(OverlayMenuTheme::Palette::Danger, static_cast<int>(255.0f * ImGui::GetStyle().Alpha));
        if (voice) {
            const ImVec2 speaker[] = {{center.x - size, center.y - size * 0.35f}, {center.x - size * 0.4f, center.y - size * 0.35f}, {center.x + size * 0.2f, center.y - size}, {center.x + size * 0.2f, center.y + size}, {center.x - size * 0.4f, center.y + size * 0.35f}, {center.x - size, center.y + size * 0.35f}};
            draw->AddConvexPolyFilled(speaker, 6, color);
            if (!muted) {
                draw->PathArcTo(ImVec2(center.x + size * 0.2f, center.y), size * 0.9f, -0.8f, 0.8f, 8);
                draw->PathStroke(color, 0, 1.4f);
            }
        } else {
            draw->AddRect(ImVec2(center.x - size, center.y - size * 0.8f), ImVec2(center.x + size, center.y + size * 0.55f), color, 2.0f, 0, 1.4f);
            draw->AddLine(ImVec2(center.x - size * 0.55f, center.y + size * 0.55f), ImVec2(center.x - size * 0.55f, center.y + size), color, 1.4f);
            draw->AddLine(ImVec2(center.x - size * 0.55f, center.y + size), ImVec2(center.x, center.y + size * 0.55f), color, 1.4f);
        }
        if (muted) draw->AddLine(ImVec2(center.x - size * 1.1f, center.y + size * 1.1f), ImVec2(center.x + size * 1.1f, center.y - size * 1.1f), color, 1.7f);
    }

    void MuteButton(const Scoreboard::PlayerEntry& player, const ScoreboardMute::Channel channel, const ImVec2 position) {
        const bool voice = channel == ScoreboardMute::Channel::Voice;
        const bool available = voice ? player.canMuteVoice : player.canMuteChat;
        const bool muted = voice ? player.voiceMuted : player.chatMuted;
        const char* label = available ? (voice ? (muted ? "Unmute voice" : "Mute voice") : (muted ? "Unmute chat" : "Mute chat")) : (voice ? "Voice mute unavailable" : "Chat mute unavailable");
        ImGui::SetCursorScreenPos(position);
        ImGui::BeginDisabled(!available);
        if (UiWidgets::ChoiceTile(voice ? "##muteVoice" : "##muteChat", label, false, ImVec2(S(kMuteButtonSize), S(kMuteButtonSize)), CommunicationIcon, (voice ? 1 : 0) | (muted ? 2 : 0))) {
            ScoreboardMute::QueueToggle(player, channel);
        }
        ImGui::EndDisabled();
        if (!available && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled | ImGuiHoveredFlags_DelayShort)) {
            UiWidgets::Tooltip((std::string(label) + " for this player in the current session.").c_str());
        }
    }

    // The player's party from the draft lobby, with its other members on hover.
    void DrawPartyTag(const Scoreboard::PlayerEntry& player, const std::span<const Scoreboard::PlayerEntry* const> team) {
        ImGui::SameLine(0.0f, S(7.0f));
        ImGui::PushStyleColor(ImGuiCol_Text, ScoreboardTheme::Party(player.partyNumber));
        ImGui::Text("[P%d]", player.partyNumber);
        ImGui::PopStyleColor();
        if (!ImGui::IsItemHovered()) return;

        ImGui::BeginTooltip();
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(ScoreboardTheme::Party(player.partyNumber)), "PARTY P%d", player.partyNumber);
        ImGui::Separator();
        for (const Scoreboard::PlayerEntry* member : team) {
            if (member != &player && member->partyNumber == player.partyNumber) Audience::NameText(StreamerMode::NamesOf(member->name, member->isLocal, member->isAlly));
        }
        ImGui::EndTooltip();
    }

    void DrawCheaterBubble(const float x, const float centerY, const PlayerProfileClient::MarkDetails* marks) {
        const float radius = S(kStatusBubbleRadius);
        const ImVec2 center(x + radius, centerY);
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddCircleFilled(center, radius, ScoreboardTheme::Loss);
        draw->AddCircle(center, radius, IM_COL32(12, 14, 18, 210));
        ScoreboardWidgets::CheaterTooltip(ImVec2(center.x - radius, center.y - radius), ImVec2(center.x + radius, center.y + radius), marks);
    }

    // An account shared with a cheater, and how often the player queued with one; a cheater's own bubble says more.
    void DrawCheaterContactMarks(const PlayerProfileClient::ProfileSummary& summary, float x, const float top, const float lineHeight) {
        const float iconSize = std::min(S(15.0f), lineHeight - 1.0f);
        const float iconTop = top + (lineHeight - iconSize) * 0.5f;
        if (summary.shared) {
            ScoreboardWidgets::SharedAccountIcon(ImVec2(x, iconTop), iconSize, ScoreboardTheme::SharedAccount);
            ScoreboardWidgets::SharedAccountTooltip(ImVec2(x, iconTop), ImVec2(x + iconSize, iconTop + iconSize));
            x += iconSize + S(kPlatformIconGap);
        }
        if (summary.queuedWithCheaters > 0) {
            ScoreboardWidgets::QueuedWithCheatersIcon(ImVec2(x, iconTop), iconSize, ScoreboardTheme::QueuedWithCheaters);
            ScoreboardWidgets::QueuedWithCheatersTooltip(ImVec2(x, iconTop), ImVec2(x + iconSize, iconTop + iconSize), summary.queuedWithCheaters, summary.marks.get());
        }
    }

    // The line under the name: the level and the draft lobby's matchmaking
    // rating from the game, then the win rate and KDA the website knows.
    void DrawProfileMeta(const Scoreboard::PlayerEntry& player, const PlayerProfileClient::ProfileSummary* summary, const int level, const float x, const float rowBottom) {
        Text meta;
        std::size_t length = 0;
        const auto append = [&meta, &length](const char* format, auto... values) {
            const int written = std::snprintf(meta.value + length, sizeof(meta.value) - length, format, length ? "  " : "", values...);
            if (written > 0) length = std::min(length + static_cast<std::size_t>(written), sizeof(meta.value) - 1);
        };
        if (level > 0) append("%sLVL %d", level);
        if (player.lobby.HasRating()) append("%sRATING %.0f", player.lobby.rating);
        if (summary) append("%sWR %s", ScoreboardFormat::WinRate(summary->wins, summary->losses).c_str());
        if (summary && summary->kills >= 0 && summary->deaths >= 0 && summary->assists >= 0) append("%sKDA %.2f", ScoreboardFormat::KdaRatio(summary->kills, summary->deaths, summary->assists));

        ImGui::PushFont(nullptr, S(12.0f));
        ImGui::SetCursorScreenPos(ImVec2(x, rowBottom - ImGui::GetTextLineHeight()));
        ImGui::TextColored(ScoreboardTheme::MutedText, "%s", meta.c_str());
        ImGui::PopFont();
    }

    void DrawSelectionRail(const ImVec2& rowStart, const ImU32 accent) {
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const float top = rowStart.y - S(RowVerticalPad) + S(3.0f);
        const float bottom = rowStart.y + S(PortraitSize) + S(RowVerticalPad) - S(3.0f);
        const float railX = rowStart.x - S(8.0f);
        draw->AddRectFilled(ImVec2(railX - S(2.0f), top), ImVec2(railX + S(5.0f), bottom), WithAlpha(accent, 28), S(3.5f));
        draw->AddRectFilled(ImVec2(railX, top), ImVec2(railX + S(3.0f), bottom), WithAlpha(accent, 220), S(1.5f));
    }

    void DrawStatCells(const Scoreboard::PlayerEntry& player, const std::span<const ColumnSpec> columns) {
        const float cellHeight = S(PortraitSize);
        for (const ColumnSpec& column : columns) {
            switch (column.id) {
                case Column::Kda:
                    KdaCell(player.kills, player.deaths, player.assists, cellHeight, player.killStreak);
                    break;
                case Column::Credits:
                    NumberCell(kCreditsColor, ScoreboardFormat::Thousands(player.credits).c_str(), cellHeight);
                    break;
                case Column::Objective:
                    NumberCell(ScoreboardTheme::Neutral, ScoreboardFormat::Integer(std::max(0, player.objectiveTime)).c_str(), cellHeight);
                    break;
                case Column::Damage:
                    PairedNumberCell(ScoreboardTheme::Damage, player.damageDealt, player.damageTaken, true, cellHeight);
                    break;
                case Column::Shielding:
                    NumberCell(ScoreboardTheme::Shielding, ScoreboardFormat::Thousands(player.shielding).c_str(), cellHeight);
                    break;
                case Column::Healing:
                    PairedNumberCell(ScoreboardTheme::Healing, player.healingDone, player.selfHealing, player.selfHealingObserved, cellHeight);
                    break;
                case Column::Ping:
                    if (player.isBot) {
                        NumberCell(ScoreboardTheme::Muted(), "BOT", cellHeight);
                    } else {
                        NumberCell(ScoreboardTheme::Ping(player.pingMs), player.pingMs > 0 ? ScoreboardFormat::Integer(player.pingMs).c_str() : "--", cellHeight);
                    }
                    break;
                case Column::Talent:
                    TalentCell(player);
                    break;
                case Column::Cards:
                    CardsCell(player);
                    break;
                case Column::Items:
                    ItemsCell(player);
                    break;
            }
        }
    }

    struct TeamContext {
        std::span<const ColumnSpec> columns;
        // The full stats columns at this width, whose total every tab keeps.
        std::span<const ColumnSpec> statsColumns;
        std::span<const Scoreboard::PlayerEntry* const> players;
        const std::string* selectedPlayerId = nullptr;
        const PlayerProfileClient::RosterSnapshot* roster = nullptr;
        ImU32 accent = 0;
        bool itemsTab = false;
        bool interactive = false;
    };

    void DrawPlayerRow(const Scoreboard::PlayerEntry& player, const int rowIndex, const TeamContext& team) {
        const float portrait = S(PortraitSize);
        ImGui::TableNextRow(ImGuiTableRowFlags_None, portrait + S(RowVerticalPad) * 2.0f);
        const bool selectable = team.interactive && !player.playerId.empty() && !player.isBot;
        const bool selected = selectable && player.playerId == *team.selectedPlayerId;

        if (player.partyNumber) {
            ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, WithAlpha(ScoreboardTheme::Party(player.partyNumber), 38));
        } else if (rowIndex & 1) {
            ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, ScoreboardTheme::StripeFill);
        }
        if (player.isLocal) ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, WithAlpha(team.accent, 48));

        ImGui::TableNextColumn();
        const ImVec2 rowStart = ImGui::GetCursorScreenPos();
        const float cellRight = rowStart.x + ImGui::GetContentRegionAvail().x;
        const float muteSize = S(kMuteButtonSize);
        const bool canShowMute = team.interactive && team.itemsTab && !player.isLocal && !player.isBot && !player.playerId.empty();
        const ImVec2 mutePosition(cellRight - muteSize * 2.0f - S(kMuteButtonGap), rowStart.y + (portrait - muteSize) * 0.5f);
        const bool overMute = canShowMute && ImGui::IsMouseHoveringRect(mutePosition, ImVec2(cellRight, mutePosition.y + muteSize));
        if (selected) DrawSelectionRail(rowStart, team.accent);

        bool hovered = false;
        bool clicked = false;
        ImGui::PushID(rowIndex);
        if (selectable) {
            clicked = ImGui::Selectable("##playerProfile", false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap, ImVec2(0.0f, portrait));
            hovered = ImGui::IsItemHovered() || overMute;
        }
        ImGui::PopID();

        if (hovered) {
            ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, WithAlpha(team.accent, 42));
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
        if (clicked && !overMute) {
            if (selected) {
                PlayerProfileClient::ClearSelection();
            } else {
                PlayerProfileClient::Select(player.playerId, player.name);
            }
        }

        const PlayerProfileClient::ProfileSummary* summary = nullptr;
        if (!player.playerId.empty() && team.roster) {
            const auto cached = team.roster->profiles.find(player.playerId);
            if (cached != team.roster->profiles.end()) summary = &cached->second;
        }
        const bool showPortraits = ScoreboardProduct::state.showPortraits;
        const float lineHeight = ImGui::GetTextLineHeight();
        ImVec2 namePosition = rowStart;
        if (showPortraits) {
            ScoreboardWidgets::ChampionPortrait(player.champion, rowStart, portrait, WithAlpha(team.accent, player.isLocal ? 255 : 150), player.championPending);
            namePosition.x += portrait + S(10.0f);
        }
        // The game caps other players' level at 999 while the profile can know more.
        const int level = std::max(player.level, summary ? summary->level : 0);
        const bool hasMeta = summary || level > 0 || player.lobby.HasRating();
        namePosition.y += hasMeta ? S(0.5f) : (portrait - lineHeight) * 0.5f;

        if (player.passiveId > 0) {
            if (showPortraits) {
                const float badgeSize = S(20.0f);
                ScoreboardLoadoutView::PassiveIcon(player, ImVec2(rowStart.x + portrait - badgeSize + S(6.0f), rowStart.y + portrait - badgeSize), badgeSize, g_scale, true);
            } else {
                const float iconSize = S(ScoreboardLoadoutView::PassiveIconSize);
                ScoreboardLoadoutView::PassiveIcon(player, ImVec2(namePosition.x, rowStart.y + (portrait - iconSize) * 0.5f), iconSize, g_scale, true);
                namePosition.x += iconSize + S(kSlotGap);
            }
        }

        const bool showMute = canShowMute && (hovered || player.chatMuted || player.voiceMuted);
        const float textRight = showMute ? mutePosition.x - S(5.0f) : cellRight;
        ImGui::PushClipRect(rowStart, ImVec2(std::max(rowStart.x, textRight), rowStart.y + portrait), true);
        ImGui::SetCursorScreenPos(namePosition);
        const ImVec4& nameColor = player.isLocal ? ScoreboardTheme::LocalNameText : (player.isBot || player.redacted ? ScoreboardTheme::MutedText : ScoreboardTheme::NameText);
        ImGui::PushStyleColor(ImGuiCol_Text, nameColor);
        Audience::NameText(player.redacted ? StreamerMode::Names{player.name, player.name} : StreamerMode::NamesOf(player.name, player.isLocal, player.isAlly));
        ImGui::PopStyleColor();
        if (summary) {
            const float iconWidth = S(kPlatformIconWidth);
            const float iconSize = std::min(S(17.0f), lineHeight - 1.0f);
            const ImVec2 iconMinimum(ImGui::GetItemRectMax().x + S(kPlatformIconGap) + (iconWidth - iconSize) * 0.5f, namePosition.y + (lineHeight - iconSize) * 0.5f);
            ScoreboardWidgets::PlatformIcon(summary->platform, iconMinimum, iconSize, ScoreboardTheme::Platform);
            ImGui::SameLine(0.0f, S(kPlatformIconGap));
            ImGui::Dummy(ImVec2(iconWidth, lineHeight));
        }
        if (summary && summary->privateProfile) {
            const float iconSize = std::min(S(15.0f), lineHeight - 1.0f);
            ScoreboardWidgets::EyeOffIcon(ImVec2(ImGui::GetItemRectMax().x + S(kPlatformIconGap), namePosition.y + (lineHeight - iconSize) * 0.5f), iconSize, ScoreboardTheme::Platform);
            ImGui::SameLine(0.0f, S(kPlatformIconGap));
            ImGui::Dummy(ImVec2(iconSize, lineHeight));
        }
        if (player.partyNumber) DrawPartyTag(player, team.players);
        if (player.knownCheater || (summary && summary->cheater)) {
            DrawCheaterBubble(ImGui::GetItemRectMax().x + S(6.0f), namePosition.y + lineHeight * 0.5f, summary ? summary->marks.get() : nullptr);
        } else if (summary) {
            DrawCheaterContactMarks(*summary, ImGui::GetItemRectMax().x + S(6.0f), namePosition.y, lineHeight);
        }
        if (hasMeta) DrawProfileMeta(player, summary, level, namePosition.x, rowStart.y + portrait);
        ImGui::PopClipRect();
        if (showMute) {
            ImGui::PushID(rowIndex);
            MuteButton(player, ScoreboardMute::Channel::Chat, mutePosition);
            MuteButton(player, ScoreboardMute::Channel::Voice, ImVec2(mutePosition.x + muteSize + S(kMuteButtonGap), mutePosition.y));
            ImGui::PopID();
        }

        if (!player.redacted) DrawStatCells(player, team.columns);
    }

    void DrawTeamTotals(const char* label, const Totals& totals, const ImU32 accent, const ImVec4& accentText, const float width, const bool compact) {
        // Large totals outgrow a Text buffer and would cut off the rating.
        char summary[160] = {};
        const Text damage = ScoreboardFormat::Thousands(totals.damage);
        if (compact) {
            std::snprintf(summary, sizeof(summary), "%d / %d / %d      DMG %s", totals.kills, totals.deaths, totals.assists, damage.c_str());
        } else {
            std::snprintf(summary, sizeof(summary), "%d / %d / %d      DMG %s      HEAL %s      CR %s", totals.kills, totals.deaths, totals.assists, damage.c_str(), ScoreboardFormat::Thousands(totals.healing).c_str(), ScoreboardFormat::Thousands(totals.credits).c_str());
        }
        if (totals.rated > 0) {
            const std::size_t length = std::strlen(summary);
            std::snprintf(summary + length, sizeof(summary) - length, "      RATING %.0f", totals.ratingSum / totals.rated);
        }
        TeamBanner(label, summary, accent, accentText, width, S(30.0f), g_scale);
    }

    void DrawTeam(const char* label, const char* tableId, const Totals& totals, const ImVec4& accentText, const float width, const TeamContext& team) {
        DrawTeamTotals(label, totals, team.accent, accentText, width, team.statsColumns.data() != kFullColumns);

        constexpr ImGuiTableFlags flags = ImGuiTableFlags_NoBordersInBody | ImGuiTableFlags_PadOuterX;
        if (!ImGui::BeginTable(tableId, static_cast<int>(team.columns.size()) + 1, flags, ImVec2(width, 0.0f))) return;

        // Both tabs keep the stats tab's player column, K / D / A column and
        // header height, so switching tabs only swaps the cells after K / D / A.
        const float extraWidth = std::max(0.0f, ColumnsWidth(team.statsColumns) - ColumnsWidth(team.columns)) / static_cast<float>(team.columns.size() - 1);
        ImGui::TableSetupColumn("PLAYER", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        for (const ColumnSpec& column : team.columns) {
            ImGui::TableSetupColumn(column.header, ImGuiTableColumnFlags_WidthFixed, S(column.width) + (column.id == Column::Kda ? 0.0f : extraWidth));
        }
        ImGui::TableNextRow(ImGuiTableRowFlags_None, PairedHeaderRowHeight());
        HeaderCell("PLAYER / PARTY", false);
        for (const ColumnSpec& column : team.columns) {
            if (column.secondaryHeader) {
                PairedHeaderCell(column.header, column.secondaryHeader);
            } else {
                HeaderCell(column.header, true);
            }
        }

        int rowIndex = 0;
        for (const Scoreboard::PlayerEntry* player : team.players) {
            DrawPlayerRow(*player, rowIndex++, team);
        }
        ImGui::EndTable();
    }

    // "MATCH 1282704781" at the bottom right, copied on click.
    void DrawMatchId(const std::uint32_t matchId, const float width) {
        if (matchId == 0 || StreamerMode::HidesFromPlayer()) return;
        const Audience::Private player(ImGui::GetWindowDrawList());
        const std::string id = std::to_string(matchId);
        const std::string label = "MATCH " + id;
        ImGui::Dummy(ImVec2(0.0f, S(4.0f)));
        const ImVec2 start = ImGui::GetCursorScreenPos();
        const float labelWidth = ImGui::CalcTextSize(label.c_str()).x;
        const float idWidth = ImGui::CalcTextSize(id.c_str()).x;
        const ImVec2 labelPosition(start.x + width - labelWidth, start.y);
        ImGui::GetWindowDrawList()->AddText(labelPosition, ScoreboardTheme::Muted(), label.c_str());
        const ImVec2 idPosition(labelPosition.x + labelWidth - idWidth, start.y);
        ScoreboardWidgets::CopyOnClick("##copyMatchId", idPosition, ImVec2(idPosition.x + idWidth, idPosition.y + ImGui::GetTextLineHeight()), idPosition.y + ImGui::GetFontSize(), ScoreboardTheme::Muted(), id);
        ImGui::SetCursorScreenPos(start);
        ImGui::Dummy(ImVec2(width, ImGui::GetTextLineHeight()));
    }

    // ---- Header --------------------------------------------------------

    void DrawLoadingIndicator(const ImVec2& titleEnd, const float titleHeight, const PlayerProfileClient::RosterSnapshot* roster) {
        if (!roster) return;
        const PlayerProfileClient::PrefetchStats& stats = roster->prefetch;
        if (stats.profilesCached >= stats.total) return;

        const float radius = S(8.0f);
        constexpr int segmentCount = 12;
        const ImVec2 center(titleEnd.x + radius + S(4.0f), titleEnd.y - titleHeight * 0.5f);
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const float startAngle = static_cast<float>(ImGui::GetTime() * 7.0);
        for (int segment = 0; segment < segmentCount; ++segment) {
            const float angle = startAngle + static_cast<float>(segment) * kTau / segmentCount;
            const auto alpha = static_cast<unsigned char>(45 + segment * 17);
            const ImVec2 from(center.x + std::cos(angle) * (radius - S(3.0f)), center.y + std::sin(angle) * (radius - S(3.0f)));
            const ImVec2 to(center.x + std::cos(angle) * radius, center.y + std::sin(angle) * radius);
            draw->AddLine(from, to, WithAlpha(IM_COL32_WHITE, alpha), S(2.0f));
        }

        ImGui::SetCursorScreenPos(ImVec2(center.x - radius, center.y - radius));
        ImGui::InvisibleButton("##scoreboardLoading", ImVec2(radius * 2.0f, radius * 2.0f));
        if (!ImGui::IsItemHovered()) return;
        ImGui::BeginTooltip();
        ImGui::TextUnformatted("PLAYER DATA LOADING");
        ImGui::Separator();
        ImGui::Text("Profiles: %d / %d", stats.profilesCached, stats.total);
        ImGui::EndTooltip();
    }

    enum class Tab {
        Stats,
        Items,
    };

    constexpr const char* kTabLabels[] = {"STATS", "ITEMS"};
    constexpr int kTabCount = static_cast<int>(std::size(kTabLabels));
    constexpr float kTabSwitchHeight = 26.0f;
    constexpr float kTabSwitchInset = 2.0f;
    constexpr float kTabLabelPadding = 14.0f;
    constexpr float kHeaderStatusGap = 18.0f;
    // Keeps the match time clear of the title's loading indicator.
    constexpr float kHeaderStatusClearance = 30.0f;

    // The game thread switches the tab while the overlay draws it.
    std::atomic<Tab> g_tab{Tab::Stats};
    float g_tabHighlight = 0.0f;

    // Draws the STATS / ITEMS switch ending at `right` and returns its left edge.
    float DrawTabSwitch(const float right, const float centerY) {
        ImGui::PushFont(nullptr, S(13.0f));
        const float height = S(kTabSwitchHeight);
        const float inset = S(kTabSwitchInset);
        float segmentWidth = 0.0f;
        for (const char* label : kTabLabels) {
            segmentWidth = std::max(segmentWidth, ImGui::CalcTextSize(label).x + S(kTabLabelPadding) * 2.0f);
        }
        const ImVec2 minimum(right - segmentWidth * static_cast<float>(kTabCount) - inset * 2.0f, centerY - height * 0.5f);
        const ImVec2 maximum(right, centerY + height * 0.5f);
        const float rounding = height * 0.5f;
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(minimum, maximum, ScoreboardTheme::BubbleFill, rounding);
        draw->AddRect(minimum, maximum, ScoreboardTheme::BubbleBorder, rounding);

        const int selected = static_cast<int>(g_tab.load(std::memory_order_relaxed));
        g_tabHighlight += (static_cast<float>(selected) - g_tabHighlight) * std::clamp(ImGui::GetIO().DeltaTime * 18.0f, 0.0f, 1.0f);
        const ImVec2 highlight(minimum.x + inset + g_tabHighlight * segmentWidth, minimum.y + inset);
        draw->AddRectFilled(highlight, ImVec2(highlight.x + segmentWidth, maximum.y - inset), IM_COL32(255, 255, 255, 34), rounding - inset);

        for (int index = 0; index < kTabCount; ++index) {
            const ImVec2 segment(minimum.x + inset + segmentWidth * static_cast<float>(index), minimum.y);
            ImGui::SetCursorScreenPos(segment);
            ImGui::PushID(index);
            if (ImGui::InvisibleButton("##liveTab", ImVec2(segmentWidth, height))) g_tab.store(static_cast<Tab>(index), std::memory_order_relaxed);
            const bool segmentHovered = ImGui::IsItemHovered();
            ImGui::PopID();
            if (segmentHovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

            const ImVec4& color = index == selected ? ScoreboardTheme::TitleText : (segmentHovered ? ScoreboardTheme::NameText : ScoreboardTheme::MutedText);
            const ImVec2 textSize = ImGui::CalcTextSize(kTabLabels[index]);
            draw->AddText(ImVec2(segment.x + (segmentWidth - textSize.x) * 0.5f, centerY - textSize.y * 0.5f), ImGui::GetColorU32(color), kTabLabels[index]);
        }
        ImGui::PopFont();
        return minimum.x;
    }

    void DrawHeader(const Scoreboard::Snapshot& snapshot, const float width, const PlayerProfileClient::RosterSnapshot* roster) {
        const ImVec2 start = ImGui::GetCursorScreenPos();
        ImGui::PushFont(nullptr, S(27.0f));
        const float titleHeight = ImGui::GetTextLineHeight();
        ImGui::TextColored(ScoreboardTheme::TitleText, "SCOREBOARD");
        const ImVec2 titleEnd = ImGui::GetItemRectMax();
        ImGui::PopFont();
        DrawLoadingIndicator(titleEnd, titleHeight, roster);
        const float switchLeft = DrawTabSwitch(start.x + width, start.y + titleHeight * 0.5f);

        const Text elapsed = ScoreboardFormat::Duration(snapshot.matchSeconds);
        const char* statusLabel = "MATCH TIME  ";
        const char* statusValue = elapsed.c_str();
#if WOLPER_SCOREBOARD_DRAFT
        if (snapshot.isInDraft) {
            statusLabel = "PHASE  ";
            statusValue = "DRAFT";
        }
#endif

        ImGui::PushFont(nullptr, S(20.0f));
        ImFont* font = ImGui::GetFont();
        const float fontSize = ImGui::GetFontSize();
        // Narrow scoreboards drop the label, then the whole status, rather than overlap the title.
        const float minimumX = titleEnd.x + S(kHeaderStatusClearance);
        const float valueWidth = ImGui::CalcTextSize(statusValue).x;
        float labelWidth = ImGui::CalcTextSize(statusLabel).x;
        float blockX = switchLeft - S(kHeaderStatusGap) - labelWidth - valueWidth;
        if (blockX < minimumX) {
            labelWidth = 0.0f;
            blockX = switchLeft - S(kHeaderStatusGap) - valueWidth;
        }
        const float blockY = std::floor(start.y + (titleHeight - fontSize) * 0.5f);
        ImDrawList* draw = ImGui::GetWindowDrawList();
        if (blockX >= minimumX) {
            if (labelWidth > 0.0f) draw->AddText(font, fontSize, ImVec2(blockX, blockY), ScoreboardTheme::Muted(), statusLabel);
            draw->AddText(font, fontSize, ImVec2(blockX + labelWidth, blockY), ImGui::GetColorU32(ScoreboardTheme::TitleText), statusValue);
        }
        ImGui::PopFont();

        const float dividerY = start.y + titleHeight + S(8.0f);
        constexpr unsigned char dividerAlpha = 170;
        draw->AddRectFilledMultiColor(ImVec2(start.x, dividerY), ImVec2(start.x + width, dividerY + S(2.0f)), WithAlpha(ScoreboardTheme::Ally, dividerAlpha), WithAlpha(ScoreboardTheme::Enemy, dividerAlpha), WithAlpha(ScoreboardTheme::Enemy, dividerAlpha), WithAlpha(ScoreboardTheme::Ally, dividerAlpha));
        ImGui::SetCursorScreenPos(ImVec2(start.x, dividerY + S(2.0f)));
    }
} // namespace

namespace ScoreboardLegacyView {
    float NaturalHeight(const Scoreboard::Snapshot& snapshot) {
        const float fontSize = ImGui::GetFontSize();
        const float line = ImGui::GetTextLineHeight();
        const float spacing = ImGui::GetStyle().ItemSpacing.y;
        const int allies = static_cast<int>(std::count_if(snapshot.players.begin(), snapshot.players.end(), [](const Scoreboard::PlayerEntry& player) { return player.isAlly; }));
        const int enemies = static_cast<int>(snapshot.players.size()) - allies;

        const float title = line * 27.0f / fontSize;
        const float header = title + 8.0f + 2.0f + 6.0f + spacing + 2.0f + spacing;
        const float tableHeader = line + std::ceil(fontSize * 0.85f) + RowVerticalPad * 2.0f;
        const float row = PortraitSize + RowVerticalPad * 2.0f;
        const auto team = [&](const int rows) { return 30.0f + 6.0f + tableHeader + static_cast<float>(rows) * row + spacing; };
        const float matchId = snapshot.matchId != 0 && !StreamerMode::HidesFromPlayer() ? 4.0f + spacing + line + spacing : 0.0f;
        return WindowPadding.y * 2.0f + header + team(allies) + 10.0f + spacing + team(enemies) + matchId;
    }

    void ToggleTab() {
        g_tab.store(g_tab.load(std::memory_order_relaxed) == Tab::Stats ? Tab::Items : Tab::Stats, std::memory_order_relaxed);
    }

    void Draw(const Scoreboard::Snapshot& snapshot, const Selection& selection, const float width, const bool interactive, const float scale) {
        g_scale = scale;
        const ImGuiStyle& style = ImGui::GetStyle();
        ImGui::PushFont(nullptr, ImGui::GetFontSize() * scale);
        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(S(10.0f), S(RowVerticalPad)));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(style.ItemSpacing.x * scale, style.ItemSpacing.y * scale));

        const std::shared_ptr<const PlayerProfileClient::RosterSnapshot> roster = PlayerProfileClient::GetRosterSnapshot();
        DrawHeader(snapshot, width, roster.get());
        ImGui::Dummy(ImVec2(0.0f, S(6.0f)));

        Totals allyTotals;
        Totals enemyTotals;
        std::vector<const Scoreboard::PlayerEntry*> allies;
        std::vector<const Scoreboard::PlayerEntry*> enemies;
        for (const Scoreboard::PlayerEntry& player : snapshot.players) {
            if (player.isAlly) {
                allies.push_back(&player);
                Accumulate(allyTotals, player);
            } else {
                enemies.push_back(&player);
                Accumulate(enemyTotals, player);
            }
        }
        SortPlayers(allies, ScoreboardProduct::state.sortMode);
        SortPlayers(enemies, ScoreboardProduct::state.sortMode);

        if (selection.showCloseButton && UiWidgets::SmallButton("Close profile##narrowDisplay")) {
            PlayerProfileClient::ClearSelection();
        }
        ImGui::Dummy(ImVec2(0.0f, S(2.0f)));

        // Columns are chosen for the width at scale 1, so a scaled-down scoreboard keeps them all.
        const float layoutWidth = width / scale;
        const bool itemsTab = g_tab.load(std::memory_order_relaxed) == Tab::Items;
        TeamContext team;
        team.statsColumns = ColumnsFor(layoutWidth);
        team.columns = itemsTab ? LoadoutColumnsFor(layoutWidth) : team.statsColumns;
        team.selectedPlayerId = &selection.playerId;
        team.roster = roster.get();
        team.itemsTab = itemsTab;
        team.interactive = interactive;

        team.players = allies;
        team.accent = ScoreboardTheme::Ally;
        DrawTeam("ALLIES", "##legacyAllyTable", allyTotals, kAllyText, width, team);
        ImGui::Dummy(ImVec2(0.0f, S(10.0f)));
        team.players = enemies;
        team.accent = ScoreboardTheme::Enemy;
        DrawTeam("ENEMIES", "##legacyEnemyTable", enemyTotals, kEnemyText, width, team);
        DrawMatchId(snapshot.matchId, width);

        ImGui::PopStyleVar(2);
        ImGui::PopFont();
    }
} // namespace ScoreboardLegacyView
