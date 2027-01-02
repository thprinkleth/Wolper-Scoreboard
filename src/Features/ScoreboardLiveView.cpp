#include "ScoreboardLiveView.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <memory>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

#include "ext/imgui/imgui.h"
#include "src/Features/PlayerProfileClient.h"
#include "src/Features/ScoreboardFormat.h"
#include "src/Features/ScoreboardLoadoutIcons.h"
#include "src/Features/ScoreboardLoadoutView.h"
#include "src/Features/ScoreboardMute.h"
#include "src/Features/ScoreboardTheme.h"
#include "src/Features/ScoreboardWidgets.h"
#include "src/Input/InputBinding.h"
#include "src/Overlay/Audience.h"
#include "src/Overlay/OverlayMenuTheme.h"
#include "src/Overlay/UiColor.h"
#include "src/Overlay/UiWidgets.h"
#include "src/ScoreboardState.h"
#include "src/State/StreamerMode.h"

namespace {
    using ScoreboardFormat::Text;
    using ScoreboardProduct::MuteVisibility;
    using ScoreboardProduct::NumberStyle;
    using ScoreboardProduct::RowDensity;
    using ScoreboardProduct::ScaleMode;
    using ScoreboardProduct::SortMode;
    using ScoreboardProduct::StatColumn;
    using ScoreboardProduct::StatColumnConfig;
    using ScoreboardProduct::TeamStyle;
    using ScoreboardWidgets::CenteredText;
    using ScoreboardWidgets::PortraitBaseSize;
    using ScoreboardWidgets::PutText;
    using ScoreboardWidgets::RowBaseHeight;
    using ScoreboardWidgets::TextWidth;
    using ScoreboardWidgets::TrackedWidth;
    using ScoreboardWidgets::VerticalLabel;
    using UiColor::WithAlpha;

    constexpr float kMarginShare = 0.12f;
    constexpr float kMinimumMargin = 28.0f;
    constexpr float kSideMargin = 24.0f;
    constexpr int kMinimumRows = 10;
    constexpr std::size_t kTeamSize = 5;

    constexpr float kBasePlayerWidth = 250.0f;
    constexpr float kMinimumPlayerWidth = 185.0f;
    constexpr float kTeamRailWidth = 26.0f;
    constexpr float kTeamBannerHeight = 26.0f;
    constexpr float kTeamTotalsRowHeight = 22.0f;
    constexpr float kMiddleHeaderHeight = 32.0f;
    constexpr float kBottomBarHeight = 28.0f;
    constexpr float kCellPaddingX = 6.0f;
    constexpr float kMuteButtonSize = 20.0f;
    constexpr float kMuteButtonGap = 2.0f;

    constexpr float kBodyFontSize = 15.0f;
    constexpr float kSmallFontSize = 12.0f;
    constexpr float kHeaderFontSize = 12.0f;
    constexpr float kChipFontSize = 11.0f;
    constexpr float kTeamRailFontSize = 11.5f;
    constexpr float kTeamRailTracking = 0.26f;
    constexpr float kEloRailTracking = 0.14f;
    constexpr int kKillStreakMinimum = 5;

    // The switch key steps it from the input thread; ActiveTab wraps it into the
    // tab list.
    std::atomic_int g_activeTab{0};
    float g_scale = 1.0f;
    double g_matchIdCopiedAt = -10.0;

    float S(const float value) {
        return value * g_scale;
    }

    float LoadoutIconBaseSize() {
        switch (ScoreboardProduct::state.rowDensity) {
            case RowDensity::Compact:
                return 26.0f;
            case RowDensity::Spacious:
                return 34.0f;
            case RowDensity::Standard:
            default:
                return 30.0f;
        }
    }

    enum class DisplayColumnKind {
        Player,
        Elo,
        Rank,
        Talent,
        Credits,
        Kda,
        Objective,
        Damage,
        Shielding,
        Healing,
        Ping,
        Cards,
        Items,
        HitRate,
        HeadshotRate,
    };

    struct DisplayColumn {
        DisplayColumnKind kind;
        const char* header;
        float baseWidth;
        // Set by FitColumns: how much baseWidth grew, and whether every tab shows the
        // column.
        float growth = 1.0f;
        bool shared = false;
    };

    DisplayColumn SpecForStatColumn(const StatColumn column) {
        switch (column) {
            case StatColumn::Player:
                return {DisplayColumnKind::Player, "Player", 0.0f};
            case StatColumn::Elo:
                return {DisplayColumnKind::Elo, "Elo", 48.0f};
            case StatColumn::Rank:
                return {DisplayColumnKind::Rank, "Rank", 48.0f};
            case StatColumn::Talent:
                return {DisplayColumnKind::Talent, "Talent", 48.0f};
            case StatColumn::Credits:
                return {DisplayColumnKind::Credits, "Credits", 68.0f};
            case StatColumn::Kda:
                return {DisplayColumnKind::Kda, "K / D / A", 104.0f};
            case StatColumn::Objective:
                return {DisplayColumnKind::Objective, "Objective", 68.0f};
            case StatColumn::Damage:
                return {DisplayColumnKind::Damage, "Damage", 82.0f};
            case StatColumn::Shielding:
                return {DisplayColumnKind::Shielding, "Shielding", 76.0f};
            case StatColumn::Healing:
                return {DisplayColumnKind::Healing, "Healing", 78.0f};
            case StatColumn::Ping:
                return {DisplayColumnKind::Ping, "Ping", 48.0f};
            case StatColumn::Cards:
                return {DisplayColumnKind::Cards, "Cards", 180.0f};
            case StatColumn::Items:
                return {DisplayColumnKind::Items, "Items", 140.0f};
            case StatColumn::HitRate:
                return {DisplayColumnKind::HitRate, "Hit rate", 60.0f};
            case StatColumn::HeadshotRate:
                return {DisplayColumnKind::HeadshotRate, "Headshots", 76.0f};
        }
        return {DisplayColumnKind::Credits, "Credits", 68.0f};
    }

    const char* ColumnDisplayName(const StatColumn column) {
        return SpecForStatColumn(column).header;
    }

    bool IsStatColumn(const DisplayColumnKind kind, StatColumn& out) {
        switch (kind) {
            case DisplayColumnKind::Player:
                out = StatColumn::Player;
                return true;
            case DisplayColumnKind::Elo:
                out = StatColumn::Elo;
                return true;
            case DisplayColumnKind::Rank:
                out = StatColumn::Rank;
                return true;
            case DisplayColumnKind::Talent:
                out = StatColumn::Talent;
                return true;
            case DisplayColumnKind::Credits:
                out = StatColumn::Credits;
                return true;
            case DisplayColumnKind::Kda:
                out = StatColumn::Kda;
                return true;
            case DisplayColumnKind::Objective:
                out = StatColumn::Objective;
                return true;
            case DisplayColumnKind::Damage:
                out = StatColumn::Damage;
                return true;
            case DisplayColumnKind::Shielding:
                out = StatColumn::Shielding;
                return true;
            case DisplayColumnKind::Healing:
                out = StatColumn::Healing;
                return true;
            case DisplayColumnKind::Ping:
                out = StatColumn::Ping;
                return true;
            case DisplayColumnKind::Cards:
                out = StatColumn::Cards;
                return true;
            case DisplayColumnKind::Items:
                out = StatColumn::Items;
                return true;
            case DisplayColumnKind::HitRate:
                out = StatColumn::HitRate;
                return true;
            case DisplayColumnKind::HeadshotRate:
                out = StatColumn::HeadshotRate;
                return true;
        }
        return false;
    }

    bool IsStatColumnAvailable(const StatColumn col) {
        return !(col == StatColumn::Elo && ScoreboardProduct::state.showPlayerElo);
    }

    ScoreboardProduct::StatColumnList& ActiveTabColumns() {
        return ScoreboardProduct::state.tabs[ScoreboardLiveView::ActiveTab()].columns;
    }

    bool IsSlotColumn(const DisplayColumnKind kind) {
        return kind == DisplayColumnKind::Cards || kind == DisplayColumnKind::Items;
    }

    // Icon rows still fit their slots at this share of their base width.
    constexpr float kSlotColumnMinimumShare = 0.62f;

    std::vector<DisplayColumn> ShownColumns(const ScoreboardProduct::StatColumnList& columns, const bool draggedWidths = true) {
        std::vector<DisplayColumn> result;
        for (const StatColumnConfig& entry : columns) {
            if (!IsStatColumnAvailable(entry.id)) continue;
            if (entry.id != StatColumn::Player && !entry.visible) continue;
            DisplayColumn column = SpecForStatColumn(entry.id);
            if (entry.id == StatColumn::Player) column.baseWidth = kBasePlayerWidth;
            if (draggedWidths && entry.width > 0.0f) column.baseWidth = entry.width;
            result.push_back(column);
        }
        return result;
    }

    bool OnEveryTab(const DisplayColumnKind kind) {
        for (const ScoreboardProduct::ScoreboardTab& tab : ScoreboardProduct::state.tabs) {
            const std::vector<DisplayColumn> shown = ShownColumns(tab.columns);
            if (std::none_of(shown.begin(), shown.end(), [kind](const DisplayColumn& column) { return column.kind == kind; })) return false;
        }
        return true;
    }

    // The card's width less its rail and cell padding.
    float ContentRoom(const std::vector<DisplayColumn>& columns, const float availableWidth) {
        const float rail = ScoreboardProduct::state.teamStyle == TeamStyle::SideRail ? kTeamRailWidth : 0.0f;
        return availableWidth - rail - static_cast<float>(columns.size()) * kCellPaddingX * 2.0f;
    }

    float ContentWidth(const std::vector<DisplayColumn>& columns) {
        float sum = 0.0f;
        for (const DisplayColumn& column : columns) {
            sum += column.baseWidth;
        }
        return sum;
    }

    float MinimumColumnWidth(const DisplayColumn& column) {
        if (column.kind == DisplayColumnKind::Player) return kMinimumPlayerWidth;
        StatColumn id{};
        if (IsSlotColumn(column.kind) && IsStatColumn(column.kind, id)) return SpecForStatColumn(id).baseWidth * kSlotColumnMinimumShare;
        return 40.0f;
    }

    // Everything but the player column's own width.
    float FixedSpan(const std::vector<DisplayColumn>& columns) {
        float sum = ScoreboardProduct::state.teamStyle == TeamStyle::SideRail ? kTeamRailWidth : 0.0f;
        for (const DisplayColumn& column : columns) {
            sum += (column.kind == DisplayColumnKind::Player ? 0.0f : column.baseWidth) + kCellPaddingX * 2.0f;
        }
        return sum;
    }

    float PlayerColumnWidth(const std::vector<DisplayColumn>& columns) {
        const auto player = std::find_if(columns.begin(), columns.end(), [](const DisplayColumn& column) { return column.kind == DisplayColumnKind::Player; });
        return player != columns.end() ? player->baseWidth : 0.0f;
    }

    // Columns every tab shows grow by one share on all tabs, as much as the fullest
    // tab allows, so they keep their place and width when switching. A tab's other
    // columns share the rest of the card. With `alignWithTabs` off every column
    // grows alike. When the columns would end up narrower than they can be, Cards
    // and Items give up room first, and only then do columns drop out.
    void FitColumns(std::vector<DisplayColumn>& columns, const float availableWidth, const bool alignWithTabs) {
        float sharedContent = 0.0f;
        float ownContent = 0.0f;
        for (DisplayColumn& column : columns) {
            column.shared = alignWithTabs && OnEveryTab(column.kind);
            (column.shared ? sharedContent : ownContent) += column.baseWidth;
        }
        const float room = ContentRoom(columns, availableWidth);
        float sharedGrowth = sharedContent + ownContent > 0.0f ? room / (sharedContent + ownContent) : 1.0f;
        if (alignWithTabs) {
            for (const ScoreboardProduct::ScoreboardTab& tab : ScoreboardProduct::state.tabs) {
                const std::vector<DisplayColumn> tabColumns = ShownColumns(tab.columns);
                const float content = ContentWidth(tabColumns);
                if (content > 0.0f) sharedGrowth = std::min(sharedGrowth, ContentRoom(tabColumns, availableWidth) / content);
            }
        }
        // Without columns of its own, the player column takes what the shared ones
        // leave.
        const float ownGrowth = ownContent > 0.0f ? (room - sharedGrowth * sharedContent) / ownContent : sharedGrowth;
        const bool fits = std::all_of(columns.begin(), columns.end(), [&](const DisplayColumn& column) { return column.baseWidth * (column.shared ? sharedGrowth : ownGrowth) >= MinimumColumnWidth(column); });
        if (fits) {
            for (DisplayColumn& column : columns) {
                column.growth = column.shared ? sharedGrowth : ownGrowth;
                column.baseWidth *= column.growth;
            }
            return;
        }

        const float spare = availableWidth - FixedSpan(columns) - PlayerColumnWidth(columns);
        float slotWidth = 0.0f;
        for (const DisplayColumn& column : columns) {
            if (IsSlotColumn(column.kind)) slotWidth += column.baseWidth;
        }
        if (slotWidth > 0.0f) {
            for (DisplayColumn& column : columns) {
                if (IsSlotColumn(column.kind)) column.baseWidth = std::max(column.baseWidth * kSlotColumnMinimumShare, column.baseWidth + spare * column.baseWidth / slotWidth);
            }
        }

        constexpr DisplayColumnKind kShedOrder[] = {
            DisplayColumnKind::Elo, DisplayColumnKind::Rank, DisplayColumnKind::HeadshotRate, DisplayColumnKind::HitRate, DisplayColumnKind::Objective, DisplayColumnKind::Shielding, DisplayColumnKind::Credits, DisplayColumnKind::Talent, DisplayColumnKind::Ping, DisplayColumnKind::Healing, DisplayColumnKind::Items, DisplayColumnKind::Damage, DisplayColumnKind::Cards,
        };
        for (const DisplayColumnKind candidate : kShedOrder) {
            if (FixedSpan(columns) + kMinimumPlayerWidth <= availableWidth || columns.size() <= 2) break;
            std::erase_if(columns, [candidate](const DisplayColumn& column) { return column.kind == candidate; });
        }
    }

    // The fullest tab's at the columns' own widths, so neither switching tabs nor
    // resizing columns changes the card's size.
    float NaturalWidth() {
        const ScoreboardProduct::State& state = ScoreboardProduct::state;
        float base = 0.0f;
        for (const ScoreboardProduct::ScoreboardTab& tab : state.tabs) {
            const std::vector<DisplayColumn> columns = ShownColumns(tab.columns, false);
            base = std::max(base, FixedSpan(columns) + PlayerColumnWidth(columns));
        }
        return std::max(560.0f, base * state.widthScale);
    }

    float NaturalHeightFor(const int playerRows, const Scoreboard::Snapshot&) {
        const ScoreboardProduct::State& state = ScoreboardProduct::state;
        float height = RowBaseHeight() * static_cast<float>(playerRows) + kMiddleHeaderHeight + kBottomBarHeight;
        if (state.teamStyle == TeamStyle::Banner) height += kTeamBannerHeight * 2.0f;
        if (state.showTeamTotals) height += kTeamTotalsRowHeight * 2.0f;
        return height;
    }

    // In percent, or -1 while there is too little to tell.
    double HitRate(const Scoreboard::HitCounts& counts) {
        return counts.shots >= 20 ? counts.hits * 100.0 / counts.shots : -1.0;
    }

    // Weapons without headshots never have one.
    double HeadshotRate(const Scoreboard::HitCounts& counts) {
        return counts.hits >= 10 && counts.headshots > 0 ? counts.headshots * 100.0 / counts.hits : -1.0;
    }

    struct Best {
        int credits = 0;
        int kills = 0;
        int objective = 0;
        int damage = 0;
        int shielding = 0;
        int healing = 0;
        double hitRate = 0.0;
        double headshotRate = 0.0;
    };

    Best BestOf(const std::span<const Scoreboard::PlayerEntry> players) {
        Best best;
        for (const Scoreboard::PlayerEntry& player : players) {
            best.credits = std::max(best.credits, player.credits);
            best.kills = std::max(best.kills, player.kills);
            best.objective = std::max(best.objective, player.objectiveTime);
            best.damage = std::max(best.damage, player.damageDealt);
            best.shielding = std::max(best.shielding, player.shielding);
            best.healing = std::max(best.healing, player.healingDone);
            best.hitRate = std::max(best.hitRate, HitRate(player.hitCounts));
            best.headshotRate = std::max(best.headshotRate, HeadshotRate(player.hitCounts));
        }
        return best;
    }

    bool IsBest(const double value, const double best) {
        return ScoreboardProduct::state.highlightBest && best > 0 && value == best;
    }

    bool PlayerNameBefore(const Scoreboard::PlayerEntry* left, const Scoreboard::PlayerEntry* right) {
        if (left->name != right->name) return left->name < right->name;
        return left->playerId < right->playerId;
    }

    void SortPlayers(std::vector<const Scoreboard::PlayerEntry*>& players, const SortMode mode) {
        const auto by = [&players](auto&& rank) {
            std::sort(players.begin(), players.end(), [&rank](const Scoreboard::PlayerEntry* left, const Scoreboard::PlayerEntry* right) {
                if (left->redacted != right->redacted) return !left->redacted;
                const auto leftRank = rank(*left);
                const auto rightRank = rank(*right);
                if (leftRank != rightRank) return leftRank > rightRank;
                return PlayerNameBefore(left, right);
            });
        };
        switch (mode) {
            case SortMode::Kda:
                by([](const Scoreboard::PlayerEntry& player) { return ScoreboardFormat::KdaRatio(player.kills, player.deaths, player.assists); });
                break;
            case SortMode::Credits:
                by([](const Scoreboard::PlayerEntry& player) { return player.credits; });
                break;
            case SortMode::Damage:
                by([](const Scoreboard::PlayerEntry& player) { return player.damageDealt; });
                break;
            case SortMode::Rating:
                by([](const Scoreboard::PlayerEntry& player) { return player.lobby.rating; });
                break;
            case SortMode::None:
                std::stable_sort(players.begin(), players.end(), [](const Scoreboard::PlayerEntry* left, const Scoreboard::PlayerEntry* right) { return !left->redacted && right->redacted; });
                break;
        }
    }

    std::vector<Scoreboard::PlayerEntry> PracticeRoster(const Scoreboard::Snapshot& snapshot) {
        const bool practice = !snapshot.players.empty() && std::all_of(snapshot.players.begin(), snapshot.players.end(), [](const Scoreboard::PlayerEntry& player) { return player.isLocal || player.isBot; });
        if (!practice) return {};

        std::vector<Scoreboard::PlayerEntry> allies;
        std::vector<Scoreboard::PlayerEntry> enemies;
        for (const Scoreboard::PlayerEntry& player : snapshot.players) {
            (player.isAlly ? allies : enemies).push_back(player);
        }
        while (enemies.size() > kTeamSize) {
            if (allies.size() < kTeamSize) {
                allies.push_back(enemies.back());
                allies.back().isAlly = true;
            }
            enemies.pop_back();
        }
        allies.insert(allies.end(), enemies.begin(), enemies.end());
        return allies;
    }

    std::span<const Scoreboard::PlayerEntry> ShownPlayers(const Scoreboard::Snapshot& snapshot, const std::vector<Scoreboard::PlayerEntry>& practice) {
        return practice.empty() ? std::span<const Scoreboard::PlayerEntry>(snapshot.players) : std::span<const Scoreboard::PlayerEntry>(practice);
    }

    void CommunicationIcon(ImDrawList* draw, const ImVec2 center, const float size, ImU32 color, const int flags) {
        const bool voice = (flags & 1) != 0;
        const bool muted = (flags & 2) != 0;
        if (muted) color = WithAlpha(OverlayMenuTheme::Palette::Danger, (color & IM_COL32_A_MASK) >> IM_COL32_A_SHIFT);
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

    // Chat and voice in place of a cell's content. Without a player it is the
    // edit-mode preview.
    void DrawMuteButtons(const Scoreboard::PlayerEntry* player, const float left, const float width, const float centerY, const float opacity, const ScoreboardTheme::ResolvedPalette& palette) {
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const float gap = S(kMuteButtonGap);
        const float button = std::min(S(kMuteButtonSize), (width - gap) * 0.5f);
        const float rounding = S(5.0f);
        const float alpha = opacity * ImGui::GetStyle().Alpha;
        const auto faded = [alpha](const ImU32 color) { return UiColor::ScaleAlpha(color, alpha); };
        const float firstLeft = left + (width - button * 2.0f - gap) * 0.5f;

        for (int index = 0; index < 2; ++index) {
            const bool voice = index == 1;
            const bool available = player && (voice ? player->canMuteVoice : player->canMuteChat);
            const bool muted = player && (voice ? player->voiceMuted : player->chatMuted);
            const ImVec2 buttonMin(firstLeft + static_cast<float>(index) * (button + gap), centerY - button * 0.5f);
            const ImVec2 buttonMax(buttonMin.x + button, buttonMin.y + button);
            bool hovered = false;
            if (player && opacity > 0.5f) {
                ImGui::SetCursorScreenPos(buttonMin);
                ImGui::PushID(index);
                const bool pressed = ImGui::InvisibleButton("##mute", ImVec2(button, button));
                hovered = ImGui::IsItemHovered();
                ImGui::PopID();
                if (hovered) {
                    if (available) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    UiWidgets::Tooltip(voice ? (muted ? "Unmute voice" : "Mute voice") : (muted ? "Unmute chat" : "Mute chat"));
                }
                if (pressed && available) ScoreboardMute::QueueToggle(*player, voice ? ScoreboardMute::Channel::Voice : ScoreboardMute::Channel::Chat);
            }
            if (hovered && available) draw->AddRectFilled(buttonMin, buttonMax, faded(WithAlpha(IM_COL32_WHITE, 26)), rounding);
            const ImU32 iconColor = player && !available ? palette.textFaint : (hovered ? palette.text : palette.textMuted);
            CommunicationIcon(draw, ImVec2((buttonMin.x + buttonMax.x) * 0.5f, (buttonMin.y + buttonMax.y) * 0.5f), S(5.5f), faded(iconColor), (voice ? 1 : 0) | (muted ? 2 : 0));
        }
    }

    void DrawSpinner(ImDrawList* draw, const ImVec2& center, const float radius, const ImU32 color) {
        constexpr float kTau = 6.28318530717958647692f;
        const float startAngle = static_cast<float>(ImGui::GetTime() * 7.0);
        for (int segment = 0; segment < 8; ++segment) {
            const float angle = startAngle + static_cast<float>(segment) * kTau / 8.0f;
            const auto alpha = static_cast<unsigned>(45 + segment * 26);
            draw->AddLine(ImVec2(center.x + std::cos(angle) * (radius - S(2.0f)), center.y + std::sin(angle) * (radius - S(2.0f))), ImVec2(center.x + std::cos(angle) * radius, center.y + std::sin(angle) * radius), WithAlpha(color, alpha), S(1.6f));
        }
    }

    float Chip(const float x, const float centerY, const char* label, const ImU32 textColor, const ImU32 fill) {
        return ScoreboardWidgets::Chip(x, centerY, label, textColor, fill, g_scale);
    }

    constexpr const char* kPrivateChipLabel = "Private";

    float PrivateChipWidth() {
        return S(6.0f) + S(11.0f) + S(4.0f) + TextWidth(OverlayMenuTheme::StrongFont(), S(kChipFontSize), kPrivateChipLabel) + S(6.0f);
    }

    // As Tempest Stats marks a private profile that the player's own match history
    // named.
    float PrivateChip(const float x, const float centerY, const ScoreboardTheme::ResolvedPalette& palette) {
        const float height = S(17.0f);
        const float iconSize = S(11.0f);
        const ImVec2 minimum(x, centerY - height * 0.5f);
        const ImVec2 maximum(x + PrivateChipWidth(), centerY + height * 0.5f);
        ImGui::GetWindowDrawList()->AddRectFilled(minimum, maximum, WithAlpha(palette.textMuted, 36), S(5.0f));
        ScoreboardWidgets::EyeOffIcon(ImVec2(x + S(6.0f), centerY - iconSize * 0.5f), iconSize, palette.textMuted);
        PutText(OverlayMenuTheme::StrongFont(), S(kChipFontSize), ImVec2(x + S(6.0f) + iconSize + S(4.0f), centerY - S(kChipFontSize) * 0.5f), palette.textMuted, kPrivateChipLabel);
        return maximum.x;
    }

    // Whether there is anything for the line under the name: Elo, level, win rate and career KDA.
    bool HasProfileMeta(const Scoreboard::PlayerEntry& player, const PlayerProfileClient::ProfileSummary* summary, const int level) {
        const ScoreboardProduct::State& state = ScoreboardProduct::state;
        if (state.showPlayerElo && player.lobby.HasRating()) return true;
        if (state.showLevel && level > 0) return true;
        if (state.showWinRate && summary) return true;
        if (state.showCareerKda && summary && summary->kills >= 0 && summary->deaths >= 0 && summary->assists >= 0) return true;
        return false;
    }

    void DrawProfileMeta(const Scoreboard::PlayerEntry& player, const PlayerProfileClient::ProfileSummary* summary, const int level, const ImVec2& position, const float width, const float smallSize, const ScoreboardTheme::ResolvedPalette& palette) {
        const ScoreboardProduct::State& state = ScoreboardProduct::state;
        std::vector<UiWidgets::Fact> facts;
        if (state.showPlayerElo && player.lobby.HasRating()) {
            Text elo;
            std::snprintf(elo.value, sizeof(elo.value), "%.0f Elo", player.lobby.rating);
            facts.push_back({elo.c_str(), palette.text});
        }
        if (state.showLevel && level > 0) facts.push_back({"Lvl " + std::to_string(level), palette.textMuted});
        if (state.showWinRate && summary) {
            Text wr;
            std::snprintf(wr.value, sizeof(wr.value), "%s WR", ScoreboardFormat::WinRate(summary->wins, summary->losses).c_str());
            facts.push_back({wr.c_str(), ScoreboardTheme::WinRate(summary->wins, summary->losses)});
        }
        if (state.showCareerKda && summary && summary->kills >= 0 && summary->deaths >= 0 && summary->assists >= 0) {
            Text kda;
            std::snprintf(kda.value, sizeof(kda.value), "%.2f KDA", ScoreboardFormat::KdaRatio(summary->kills, summary->deaths, summary->assists));
            // Beside the level, with no win rate between them, it takes the other tone.
            const bool afterLevel = !facts.empty() && facts.back().color == palette.textMuted;
            facts.push_back({kda.c_str(), afterLevel ? palette.text : palette.textMuted});
        }
        UiWidgets::FactLine(position, width, facts, smallSize / ImGui::GetFontSize());
    }

    void DrawIdentity(const Scoreboard::PlayerEntry& player, const PlayerProfileClient::ProfileSummary* summary, const ScoreboardTheme::ResolvedPalette& palette, const float x, const float maxRight, const float centerY, const bool showMutedTags, const bool hovered) {
        const ScoreboardProduct::State& state = ScoreboardProduct::state;
        ImFont* font = ImGui::GetFont();
        const float bodySize = S(kBodyFontSize);
        const float smallSize = S(kSmallFontSize - 0.5f);
        const float lineGap = S(1.5f);
        const int displayLevel = std::max(player.level, summary ? summary->level : 0);
        const bool hasMeta = HasProfileMeta(player, summary, displayLevel);
        const float nameY = hasMeta ? centerY - (bodySize + lineGap + smallSize) * 0.5f : centerY - bodySize * 0.5f;
        const bool cheater = player.knownCheater || (summary && summary->cheater);
        // A cheater's own badge says more than either.
        const bool sharedChip = state.showReportBadges && !cheater && (player.knownShared || (summary && summary->shared));
        const int queuedWithCheaters = state.showReportBadges && !cheater ? std::max(player.knownQueuedWithCheaters, summary ? summary->queuedWithCheaters : 0) : 0;
        const PlayerProfileClient::MarkDetails* marks = summary && summary->marks ? summary->marks.get() : player.knownMarks.get();

        // Reserve space for trailing platform icon and badges so long names never
        // clip them off.
        float trailingWidth = 0.0f;
        const bool showPlatform = state.showPlatformIcon && summary;
        const float iconSize = S(13.0f);
        if (showPlatform) trailingWidth += iconSize + S(7.0f);
        // A history line the game hid has the Private chip instead.
        const bool privateIcon = summary && summary->privateProfile && !player.privateProfile;
        if (privateIcon) trailingWidth += iconSize + S(5.0f);
        const bool chatMutedTag = showMutedTags && player.chatMuted;
        const bool voiceMutedTag = showMutedTags && player.voiceMuted;
        if (chatMutedTag) trailingWidth += iconSize + S(5.0f);
        if (voiceMutedTag) trailingWidth += iconSize + S(5.0f);
        const bool namedPrivate = player.privateProfile && !player.name.empty();
        if (namedPrivate) trailingWidth += PrivateChipWidth() + S(5.0f);
        if (state.showReportBadges && cheater) trailingWidth += ScoreboardWidgets::IconChipWidth(g_scale) + S(5.0f);
        if (sharedChip) trailingWidth += ScoreboardWidgets::IconChipWidth(g_scale) + S(5.0f);
        if (queuedWithCheaters > 0) trailingWidth += iconSize + S(5.0f);
        if (state.showPartyBadges && player.partyNumber > 0) {
            Text party;
            std::snprintf(party.value, sizeof(party.value), "Party %d", player.partyNumber);
            trailingWidth += TextWidth(OverlayMenuTheme::StrongFont(), S(kChipFontSize), party.c_str()) + S(18.0f);
        }

        // A private profile nobody has named yet reads as Tempest Stats shows it.
        const bool unnamedPrivate = player.privateProfile && player.name.empty();
        StreamerMode::Names names{player.name, player.name};
        if (unnamedPrivate)
            names = {"Private profile", "Private profile"};
        else if (!player.redacted)
            names = StreamerMode::NamesOf(player.name, player.isLocal, player.isAlly);
        float nameX = x;
        if (unnamedPrivate) {
            ScoreboardWidgets::EyeOffIcon(ImVec2(x, nameY + (bodySize - iconSize) * 0.5f), iconSize, palette.textMuted);
            nameX += iconSize + S(6.0f);
        }
        const ImU32 nameColor = cheater ? OverlayMenuTheme::Palette::Danger : (player.isLocal ? palette.local : (player.isBot || unnamedPrivate || player.redacted ? palette.textMuted : palette.text));
        ImFont* nameFont = player.isLocal ? OverlayMenuTheme::StrongFont() : font;
        const float fullNameW = Audience::NameWidth(names, [&](const char* name) { return TextWidth(nameFont, bodySize, name); });
        const float maxNameW = std::max(S(48.0f), maxRight - nameX - trailingWidth - S(6.0f));
        const float drawnNameW = std::min(fullNameW, maxNameW);
        ImGui::GetWindowDrawList()->PushClipRect(ImVec2(nameX, nameY - S(2.0f)), ImVec2(nameX + drawnNameW, nameY + bodySize + S(2.0f)), true);
        Audience::DrawName(ImGui::GetWindowDrawList(), names, [&](const char* name) { PutText(nameFont, bodySize, ImVec2(nameX, nameY), nameColor, name); });
        ImGui::GetWindowDrawList()->PopClipRect();

        const float tagY = nameY + bodySize * 0.5f;
        float tagX = nameX + drawnNameW + S(7.0f);
        if (showPlatform) {
            ScoreboardWidgets::PlatformIcon(summary->platform, ImVec2(tagX, nameY + (bodySize - iconSize) * 0.5f), iconSize, palette.textMuted);
            tagX += iconSize + S(7.0f);
        }
        if (privateIcon) {
            ScoreboardWidgets::EyeOffIcon(ImVec2(tagX, nameY + (bodySize - iconSize) * 0.5f), iconSize, palette.textMuted);
            tagX += iconSize + S(5.0f);
        }
        for (const int channel : {0, 1}) {
            if (!(channel == 0 ? chatMutedTag : voiceMutedTag)) continue;
            CommunicationIcon(ImGui::GetWindowDrawList(), ImVec2(tagX + iconSize * 0.5f, tagY), S(5.0f), WithAlpha(palette.textMuted, static_cast<unsigned>(255.0f * ImGui::GetStyle().Alpha)), channel | 2);
            tagX += iconSize + S(5.0f);
        }
        if (namedPrivate) tagX = PrivateChip(tagX, tagY, palette) + S(5.0f);
        if (state.showReportBadges && cheater) {
            const float right = ScoreboardWidgets::CheaterChip(tagX, tagY, palette.panelBg, g_scale);
            if (hovered) ScoreboardWidgets::CheaterTooltip(ImVec2(tagX, tagY - S(8.5f)), ImVec2(right, tagY + S(8.5f)), marks);
            tagX = right + S(5.0f);
        }
        if (sharedChip) {
            const float right = ScoreboardWidgets::SharedAccountChip(tagX, tagY, g_scale);
            if (hovered) ScoreboardWidgets::SharedAccountTooltip(ImVec2(tagX, tagY - S(8.5f)), ImVec2(right, tagY + S(8.5f)));
            tagX = right + S(5.0f);
        }
        if (queuedWithCheaters > 0) {
            const ImVec2 iconMinimum(tagX, nameY + (bodySize - iconSize) * 0.5f);
            ScoreboardWidgets::QueuedWithCheatersIcon(iconMinimum, iconSize, ScoreboardTheme::QueuedWithCheaters);
            if (hovered) ScoreboardWidgets::QueuedWithCheatersTooltip(iconMinimum, ImVec2(iconMinimum.x + iconSize, iconMinimum.y + iconSize), queuedWithCheaters, marks);
            tagX += iconSize + S(5.0f);
        }
        if (state.showPartyBadges && player.partyNumber > 0) {
            Text party;
            std::snprintf(party.value, sizeof(party.value), "Party %d", player.partyNumber);
            const ImU32 color = ScoreboardTheme::Party(player.partyNumber);
            Chip(tagX, tagY, party.c_str(), color, WithAlpha(color, 36));
        }
        if (hasMeta) DrawProfileMeta(player, summary, displayLevel, ImVec2(x, nameY + bodySize + lineGap), maxRight - x, smallSize, palette);
    }

    Text FormatStatNumber(const long long value, ImFont* font, const float size, const float width) {
        Text text;
        if (ScoreboardProduct::state.numberStyle == NumberStyle::Compact) {
            std::snprintf(text.value, sizeof(text.value), "%s", ScoreboardFormat::Compact(value).c_str());
            return text;
        }
        std::snprintf(text.value, sizeof(text.value), "%s", ScoreboardFormat::Thousands(value).c_str());
        if (TextWidth(font, size, text.c_str()) > width) {
            std::snprintf(text.value, sizeof(text.value), "%s", ScoreboardFormat::Compact(value).c_str());
        }
        return text;
    }

    void ValueCell(const float left, const float width, const float centerY, const long long value, const bool best, const ImU32 baseColor, const ScoreboardTheme::ResolvedPalette& palette, const char* detailSuffix = nullptr, const long long detailValue = 0) {
        ImFont* font = best ? OverlayMenuTheme::StrongFont() : ImGui::GetFont();
        const ImU32 color = best ? palette.bestStat : baseColor;
        const float bodySize = S(kBodyFontSize);
        const float smallSize = S(kSmallFontSize - 0.5f);
        const Text text = FormatStatNumber(value, font, bodySize, width);
        if (!detailSuffix) {
            CenteredText(font, bodySize, left, width, centerY, color, text.c_str());
            return;
        }
        Text detail;
        std::snprintf(detail.value, sizeof(detail.value), "%s%s", FormatStatNumber(detailValue, ImGui::GetFont(), smallSize, width).c_str(), detailSuffix);
        const float top = centerY - (bodySize + S(1.0f) + smallSize) * 0.5f;
        CenteredText(font, bodySize, left, width, top + bodySize * 0.5f, color, text.c_str());
        CenteredText(ImGui::GetFont(), smallSize, left, width, top + bodySize + S(1.0f) + smallSize * 0.5f, palette.textMuted, detail.c_str());
    }

    void DrawRate(ImFont* font, const float size, const float left, const float width, const float centerY, const double rate, const ImU32 color, const ScoreboardTheme::ResolvedPalette& palette) {
        if (rate < 0.0) {
            CenteredText(ImGui::GetFont(), size, left, width, centerY, palette.textFaint, "--");
            return;
        }
        Text text;
        std::snprintf(text.value, sizeof(text.value), "%.1f%%", rate);
        CenteredText(font, size, left, width, centerY, color, text.c_str());
    }

    void RateCell(const float left, const float width, const float centerY, const double rate, const bool best, const ScoreboardTheme::ResolvedPalette& palette) {
        DrawRate(best ? OverlayMenuTheme::StrongFont() : ImGui::GetFont(), S(kBodyFontSize), left, width, centerY, rate, best ? palette.bestStat : palette.text, palette);
    }

    void KdaCell(const float left, const float width, const float centerY, const Scoreboard::PlayerEntry& player, const bool bestKills, const ScoreboardTheme::ResolvedPalette& palette) {
        const ScoreboardProduct::State& state = ScoreboardProduct::state;
        ImFont* strong = OverlayMenuTheme::StrongFont();
        const float bodySize = S(kBodyFontSize);
        const float smallSize = S(kSmallFontSize - 0.5f);
        const Text kills = ScoreboardFormat::Integer(player.kills);
        const Text deaths = ScoreboardFormat::Integer(player.deaths);
        const Text assists = ScoreboardFormat::Integer(player.assists);
        constexpr const char* slash = " / ";
        const float slashWidth = TextWidth(strong, bodySize, slash);
        const float lineWidth = TextWidth(strong, bodySize, kills.c_str()) + TextWidth(strong, bodySize, deaths.c_str()) + TextWidth(strong, bodySize, assists.c_str()) + slashWidth * 2.0f;

        const bool hasStreak = state.showKillStreak && player.killStreak >= kKillStreakMinimum;
        const bool showSub = state.showKdaRatio || hasStreak;
        const float top = showSub ? centerY - (bodySize + S(1.0f) + smallSize) * 0.5f : centerY - bodySize * 0.5f;
        float x = left + (width - lineWidth) * 0.5f;
        const auto run = [&](const char* text, const ImU32 color) {
            PutText(strong, bodySize, ImVec2(x, top), color, text);
            x += TextWidth(strong, bodySize, text);
        };

        const ImU32 killColor = bestKills ? palette.bestStat : (palette.colorizeStats ? ScoreboardTheme::Kills : palette.text);
        const ImU32 deathColor = palette.colorizeStats ? ScoreboardTheme::Deaths : palette.text;
        const ImU32 assistColor = palette.colorizeStats ? ScoreboardTheme::Assists : palette.text;
        run(kills.c_str(), killColor);
        run(slash, palette.textFaint);
        run(deaths.c_str(), deathColor);
        run(slash, palette.textFaint);
        run(assists.c_str(), assistColor);

        if (!showSub) return;
        Text detail;
        ImU32 detailColor = palette.textMuted;
        if (hasStreak) {
            std::snprintf(detail.value, sizeof(detail.value), "%d streak", player.killStreak);
            detailColor = OverlayMenuTheme::Palette::Success;
        } else {
            std::snprintf(detail.value, sizeof(detail.value), "%.2f KDA", ScoreboardFormat::KdaRatio(player.kills, player.deaths, player.assists));
        }
        CenteredText(ImGui::GetFont(), smallSize, left, width, top + bodySize + S(1.0f) + smallSize * 0.5f, detailColor, detail.c_str());
    }

    // Inline editor state used only when `editMode == true`.
    struct InlineEditorState {
        bool openPlayerPopup = false;
        bool openTeamPopup = false;
        bool openAddColPopup = false;
        bool openFooterPopup = false;
        bool openColumnPopup = false;
        StatColumn popupColumn = StatColumn::Player;
        int draggingStat = -1;
        bool draggedDuringPress = false;
        DisplayColumnKind draggingKind = DisplayColumnKind::Kda;
        float dragGrabOffsetX = 0.0f;
        float dragCurrentX = 0.0f;
        float dragWidth = 0.0f;
        float resizeStartMouseX = 0.0f;
        float resizeStartLeft = 0.0f;
        float resizeStartRight = 0.0f;
        float resizeGrowthLeft = 1.0f;
        float resizeGrowthRight = 1.0f;
        float middleHeaderY = 0.0f;
        float allyBannerTop = -1.0f;
        float enemyBannerTop = -1.0f;
        float allyTotalsTop = -1.0f;
        float enemyTotalsTop = -1.0f;
        float bottomBarTop = -1.0f;
        std::array<float, ScoreboardProduct::StatColumnCount> slideOffsets{};
        // The team whose totals row is lifted: 0 for allies, 1 for enemies.
        int draggingTotals = -1;
        float totalsGrabOffsetY = 0.0f;
        float totalsDragY = 0.0f;
        // Per team: how far a dropped totals row and the rows it moved past
        // still are from their places.
        std::array<float, 2> totalsSlide{};
        std::array<float, 2> rowsSlide{};
        std::vector<float> allyRowTops;
        std::vector<float> enemyRowTops;
        ImVec2 popupAnchor{};
    };

    const std::unordered_map<std::string, PlayerProfileClient::ProfileSummary>& MockProfiles() {
        static const std::unordered_map<std::string, PlayerProfileClient::ProfileSummary> profiles = {
            {"101", {412, 642, 498, 7210, 4120, 6890, 26, "steam", false}}, {"102", {287, 390, 355, 2940, 2610, 5120, 18, "epic", false}},  {"103", {194, 210, 224, 1180, 1490, 3880, 0, "psn", false, true}}, {"104", {320, 488, 392, 4820, 3010, 4190, 22, "steam", false}}, {"105", {158, 145, 160, 990, 1020, 2340, 9, "xbox", false}},
            {"201", {504, 815, 620, 5600, 3800, 9400, 25, "steam", false}}, {"202", {389, 530, 441, 2120, 2400, 8120, 20, "steam", false}}, {"203", {621, 980, 710, 11400, 5900, 7200, 27, "epic", false}},    {"204", {275, 304, 312, 3420, 2980, 3100, 13, "hirez", false}}, {"205", {210, 245, 218, 2910, 2050, 3600, 4, "steam", false}},
        };
        return profiles;
    }

    struct TableContext {
        std::span<const DisplayColumn> columns;
        Best best;
        std::string selectedPlayerId;
        const PlayerProfileClient::RosterSnapshot* roster = nullptr;
        bool useMockProfiles = false;
        ScoreboardTheme::ResolvedPalette palette;
        bool interactive = true;
        bool editMode = false;
        InlineEditorState* editor = nullptr;
        const ScoreboardLiveView::History* history = nullptr;
        // The cell a hovered row trades for its mute buttons: Ping, or the row's
        // last.
        DisplayColumnKind muteColumn = DisplayColumnKind::Ping;
    };

    // Pads every team out to five rows.
    const Scoreboard::PlayerEntry kBlankAlly = [] {
        Scoreboard::PlayerEntry blank;
        blank.isAlly = true;
        return blank;
    }();
    const Scoreboard::PlayerEntry kBlankEnemy{};

    // Padding rows, or history rows still being read.
    bool IsBlankRow(const Scoreboard::PlayerEntry& player, const TableContext& table) {
        if (&player == &kBlankAlly || &player == &kBlankEnemy) return true;
        return table.history && (table.history->placeholder || (player.playerId.empty() && player.name.empty() && !player.privateProfile));
    }

    // Null for bots and until the player's stats have been fetched.
    const PlayerProfileClient::ProfileSummary* FindSummary(const Scoreboard::PlayerEntry& player, const TableContext& table) {
        if (!player.playerId.empty() && !player.isBot && table.roster) {
            const auto cached = table.roster->profiles.find(player.playerId);
            if (cached != table.roster->profiles.end()) return &cached->second;
        }
        if (table.useMockProfiles) {
            const auto& mockMap = MockProfiles();
            const auto found = mockMap.find(player.playerId);
            if (found != mockMap.end()) return &found->second;
        }
        return nullptr;
    }

    float FittedSlotSize(const float availableWidth, const int count, const float desiredSize, const float gap) {
        if (count <= 0) return desiredSize;
        const float needed = desiredSize * static_cast<float>(count) + gap * static_cast<float>(count - 1);
        if (needed <= availableWidth) return desiredSize;
        return std::max(S(16.0f), (availableWidth - gap * static_cast<float>(count - 1)) / static_cast<float>(count));
    }

    void DrawSingleCell(const Scoreboard::PlayerEntry& player, const DisplayColumnKind kind, const float left, const float width, const float centerY, const TableContext& table) {
        const ScoreboardProduct::State& state = ScoreboardProduct::state;
        const float iconSize = S(std::min(38.0f, RowBaseHeight() - 6.0f));
        const float baseSlotSize = S(LoadoutIconBaseSize());
        const float slotGap = S(5.0f);
        const ScoreboardTheme::ResolvedPalette& p = table.palette;
        if (IsBlankRow(player, table) || player.redacted) return;
        const bool history = table.history != nullptr;

        switch (kind) {
            case DisplayColumnKind::Player:
                break;
            case DisplayColumnKind::Elo:
                if (player.lobby.HasRating()) {
                    Text rating;
                    std::snprintf(rating.value, sizeof(rating.value), "%.0f", player.lobby.rating);
                    CenteredText(ImGui::GetFont(), S(kBodyFontSize), left, width, centerY, p.text, rating.c_str());
                } else {
                    CenteredText(ImGui::GetFont(), S(kBodyFontSize), left, width, centerY, p.textFaint, "--");
                }
                break;
            case DisplayColumnKind::Rank: {
                const PlayerProfileClient::ProfileSummary* summary = FindSummary(player, table);
                if (!summary) {
                    CenteredText(ImGui::GetFont(), S(kBodyFontSize), left, width, centerY, p.textFaint, "--");
                    break;
                }
                const ImVec2 minimum(left + (width - iconSize) * 0.5f, centerY - iconSize * 0.5f);
                const ImVec2 maximum(minimum.x + iconSize, minimum.y + iconSize);
                if (const ScoreboardLoadoutIcons::Icon icon = ScoreboardLoadoutIcons::Rank(summary->rankTier, iconSize); icon.texture) ImGui::GetWindowDrawList()->AddImage(icon.texture, minimum, maximum);
                if (table.interactive && ImGui::IsMouseHoveringRect(minimum, maximum)) UiWidgets::Tooltip(ScoreboardTheme::RankFor(summary->rankTier).name.c_str());
                break;
            }
            case DisplayColumnKind::Talent:
                // Talent never draws a placeholder when empty.
                ScoreboardLoadoutView::TalentAt(player, ImVec2(left + (width - iconSize) * 0.5f, centerY - iconSize * 0.5f), iconSize, g_scale, table.interactive);
                break;
            case DisplayColumnKind::Credits:
                ValueCell(left, width, centerY, player.credits, IsBest(player.credits, table.best.credits), p.text, p);
                break;
            case DisplayColumnKind::Kda:
                KdaCell(left, width, centerY, player, IsBest(player.kills, table.best.kills), p);
                break;
            case DisplayColumnKind::Objective:
                ValueCell(left, width, centerY, std::max(0, player.objectiveTime), IsBest(player.objectiveTime, table.best.objective), p.text, p);
                break;
            case DisplayColumnKind::Damage: {
                const ImU32 color = p.colorizeStats ? ScoreboardTheme::Damage : p.text;
                const bool showTaken = state.showDamageTaken && !history;
                ValueCell(left, width, centerY, player.damageDealt, IsBest(player.damageDealt, table.best.damage), color, p, showTaken ? " taken" : nullptr, player.damageTaken);
                break;
            }
            case DisplayColumnKind::Shielding:
                if (!state.hideZeroHealShield || player.shielding > 0) {
                    const ImU32 color = p.colorizeStats ? ScoreboardTheme::Shielding : p.text;
                    ValueCell(left, width, centerY, player.shielding, IsBest(player.shielding, table.best.shielding), color, p);
                }
                break;
            case DisplayColumnKind::Healing:
                if (!state.hideZeroHealShield || player.healingDone > 0) {
                    const ImU32 color = p.colorizeStats ? ScoreboardTheme::Healing : p.text;
                    const bool showSelf = state.showSelfHealing && player.selfHealingObserved;
                    ValueCell(left, width, centerY, player.healingDone, IsBest(player.healingDone, table.best.healing), color, p, showSelf ? " self" : nullptr, player.selfHealing);
                }
                break;
            case DisplayColumnKind::Ping: {
                const char* fallback = player.isBot ? "Bot" : "--";
                const Text ping = ScoreboardFormat::Integer(player.pingMs);
                const bool known = !player.isBot && player.pingMs > 0;
                CenteredText(ImGui::GetFont(), S(kBodyFontSize), left, width, centerY, known ? ScoreboardTheme::Ping(player.pingMs) : p.textMuted, known ? ping.c_str() : fallback);
                break;
            }
            case DisplayColumnKind::Cards: {
                const float size = FittedSlotSize(width - S(10.0f), Scoreboard::CardSlotCount, baseSlotSize, slotGap);
                const float rowW = ScoreboardLoadoutView::SlotRowWidth(Scoreboard::CardSlotCount, size, slotGap);
                ScoreboardLoadoutView::CardsAt(player, ImVec2(left + (width - rowW) * 0.5f, centerY - size * 0.5f), size, slotGap, g_scale, table.interactive, state.showLoadoutPlaceholders, state.highlightMaxCards);
                break;
            }
            case DisplayColumnKind::Items: {
                const float size = FittedSlotSize(width - S(10.0f), Scoreboard::ItemSlotCount, baseSlotSize, slotGap);
                const float rowW = ScoreboardLoadoutView::SlotRowWidth(Scoreboard::ItemSlotCount, size, slotGap);
                ScoreboardLoadoutView::ItemsAt(player, ImVec2(left + (width - rowW) * 0.5f, centerY - size * 0.5f), size, slotGap, g_scale, table.interactive, state.showLoadoutPlaceholders);
                break;
            }
            case DisplayColumnKind::HitRate: {
                const double rate = HitRate(player.hitCounts);
                RateCell(left, width, centerY, rate, IsBest(rate, table.best.hitRate), p);
                break;
            }
            case DisplayColumnKind::HeadshotRate: {
                const double rate = HeadshotRate(player.hitCounts);
                RateCell(left, width, centerY, rate, IsBest(rate, table.best.headshotRate), p);
                break;
            }
        }
    }

    struct RowLook {
        bool hovered = false;
        bool selected = false;
        float rounding = 0.0f;
        ImDrawFlags corners = ImDrawFlags_RoundCornersNone;
    };

    // At full strength a column's cells go this far toward black or white.
    constexpr float kColumnShadeStrength = 0.4f;

    // The row's rounded corners that fall in this cell.
    ImDrawFlags CellCorners(const ImDrawFlags rowCorners, const bool firstCell, const bool lastCell) {
        ImDrawFlags corners = ImDrawFlags_None;
        if (firstCell) corners |= rowCorners & ImDrawFlags_RoundCornersLeft;
        if (lastCell) corners |= rowCorners & ImDrawFlags_RoundCornersRight;
        return corners != ImDrawFlags_None ? corners : ImDrawFlags_RoundCornersNone;
    }

    constexpr float kColumnShadeFade = 3.0f;

    float ColumnShade(const DisplayColumnKind kind) {
        StatColumn id{};
        if (!IsStatColumn(kind, id)) return 0.0f;
        return std::clamp(ScoreboardProduct::state.columnShades[static_cast<int>(id)], -1.0f, 1.0f);
    }

    // Over the row's background and under the cell's content. The faded sides
    // stay inside the cell because the table clips each column to its cell.
    void DrawColumnShade(const DisplayColumnKind kind, const ImVec2& minimum, const ImVec2& maximum, const float rounding, const ImDrawFlags corners, const bool fadeLeft = false, const bool fadeRight = false) {
        const float shade = ColumnShade(kind);
        if (shade == 0.0f) return;
        const auto alpha = static_cast<unsigned>(std::lround(std::abs(shade) * kColumnShadeStrength * 255.0f));
        const ImU32 color = WithAlpha(shade < 0.0f ? IM_COL32_BLACK : IM_COL32_WHITE, alpha);
        const ImU32 clear = WithAlpha(color, 0u);
        const float fade = std::min(S(kColumnShadeFade), (maximum.x - minimum.x) * 0.25f);
        const float solidLeft = fadeLeft ? minimum.x + fade : minimum.x;
        const float solidRight = fadeRight ? maximum.x - fade : maximum.x;
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(ImVec2(solidLeft, minimum.y), ImVec2(solidRight, maximum.y), color, rounding, corners);
        if (fadeLeft) draw->AddRectFilledMultiColor(minimum, ImVec2(solidLeft, maximum.y), clear, color, color, clear);
        if (fadeRight) draw->AddRectFilledMultiColor(ImVec2(solidRight, minimum.y), maximum, color, clear, clear, color);
    }

    // The whole cell the table cursor is in, padding included. Sides next to a
    // differently shaded column fade; the row's outer edges stay hard.
    void DrawCellShade(const std::span<const DisplayColumn> columns, const std::size_t columnIndex, const float left, const float width, const float top, const float height, const float rounding, const ImDrawFlags rowCorners) {
        const DisplayColumnKind kind = columns[columnIndex].kind;
        const float shade = ColumnShade(kind);
        if (shade == 0.0f) return;
        const bool first = columnIndex == 0;
        const bool last = columnIndex + 1 == columns.size();
        const bool fadeLeft = !first && ColumnShade(columns[columnIndex - 1].kind) != shade;
        const bool fadeRight = !last && ColumnShade(columns[columnIndex + 1].kind) != shade;
        const float padding = ImGui::GetStyle().CellPadding.x;
        DrawColumnShade(kind, ImVec2(left - padding, top), ImVec2(left + width + padding, top + height), rounding, CellCorners(rowCorners, first, last), fadeLeft, fadeRight);
    }

    void DrawRowBackground(const Scoreboard::PlayerEntry& player, const int rowIndex, const ImU32 teamAccent, const ImVec2& minimum, const ImVec2& maximum, const RowLook& look, const ScoreboardTheme::ResolvedPalette& palette, const bool drawTopHairline, const float rounding, const ImDrawFlags corners) {
        const ScoreboardProduct::State& state = ScoreboardProduct::state;
        ImU32 base = (rowIndex & 1) ? palette.rowOddBg : palette.rowEvenBg;
        if (state.showPartyBadges && player.partyNumber > 0) {
            base = UiColor::Lerp(base, ScoreboardTheme::Party(player.partyNumber), 0.08f);
        }
        if (player.isLocal) {
            base = UiColor::Lerp(base, palette.local, 0.14f);
        }

        ImU32 fill = UiColor::Lerp(base, teamAccent, 0.22f * std::clamp(state.teamTint, 0.0f, 1.0f));
        if (look.selected) {
            fill = UiColor::Lerp(fill, palette.bestStat, 0.16f);
        } else if (look.hovered) {
            fill = UiColor::Lerp(fill, palette.rowHoverBg, 0.55f);
        }

        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(minimum, maximum, fill, rounding, corners);
        if (drawTopHairline) {
            draw->AddLine(ImVec2(minimum.x, minimum.y), ImVec2(maximum.x, minimum.y), palette.hairline, 1.0f);
        }
    }

    void DrawPlayerIdentityCell(const Scoreboard::PlayerEntry& player, const int rowIndex, const float left, const float width, const float rowTop, const TableContext& table, const RowLook& look, const bool interactiveWidgets) {
        const ScoreboardProduct::State& state = ScoreboardProduct::state;
        const float rowHeight = S(RowBaseHeight());
        const ImVec2 cell(left, rowTop);
        const float cellRight = left + width;
        const float centerY = rowTop + rowHeight * 0.5f;

        if (IsBlankRow(player, table)) return;
        const bool live = table.history == nullptr;
        const bool selectable = live && interactiveWidgets && table.interactive && !player.playerId.empty() && !player.isBot;

        const bool anyDrag = table.editor && table.editor->draggingStat >= 0;
        if (interactiveWidgets) {
            ImGui::PushID(rowIndex);
            if (table.editMode && table.editor) {
                ImGui::SetCursorScreenPos(cell);
                if (ImGui::InvisibleButton("##editPlayerRow", ImVec2(std::max(1.0f, width), rowHeight)) && !anyDrag) {
                    table.editor->openPlayerPopup = true;
                    table.editor->popupAnchor = ImVec2(left, rowTop + rowHeight + S(4.0f));
                }
                if (!anyDrag && ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            } else if (selectable && ImGui::Selectable("##playerProfile", false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap, ImVec2(0.0f, rowHeight))) {
                if (look.selected) {
                    PlayerProfileClient::ClearSelection();
                } else {
                    PlayerProfileClient::Select(player.playerId, player.name);
                }
            }
            ImGui::PopID();
            if (selectable && look.hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }

        const PlayerProfileClient::ProfileSummary* summary = FindSummary(player, table);

        float textX = left + S(4.0f);
        if (state.showPortraits) {
            const float portrait = S(PortraitBaseSize());
            const ImVec2 position(textX, centerY - portrait * 0.5f);
            const ImU32 border = player.knownCheater || (summary && summary->cheater) ? OverlayMenuTheme::Palette::Danger : IM_COL32(255, 255, 255, 24);
            ScoreboardWidgets::ChampionPortrait(player.champion, position, portrait, border, player.championPending);
            if (state.showPassiveIcon && player.passiveId > 0) {
                const float badge = S(18.0f);
                ScoreboardLoadoutView::PassiveIcon(player, ImVec2(position.x + portrait - badge + S(5.0f), position.y + portrait - badge), badge, g_scale, interactiveWidgets && table.interactive);
            }
            textX += portrait + S(10.0f);
        } else if (state.showPassiveIcon && player.passiveId > 0) {
            const float size = S(22.0f);
            ScoreboardLoadoutView::PassiveIcon(player, ImVec2(textX, centerY - size * 0.5f), size, g_scale, interactiveWidgets && table.interactive);
            textX += size + S(6.0f);
        }

        // Always-shown mute buttons carry the muted state themselves.
        const bool showMutedTags = live && (state.muteVisibility != MuteVisibility::Always || table.muteColumn == DisplayColumnKind::Player);
        ImGui::PushClipRect(cell, ImVec2(cellRight, rowTop + rowHeight), true);
        DrawIdentity(player, summary, table.palette, textX, std::max(textX, cellRight), centerY, showMutedTags, look.hovered);
        ImGui::PopClipRect();
    }

    // 1 while a row shows its mute buttons, fading in and out with the row's hover.
    float MuteOpacity(const Scoreboard::PlayerEntry& player, const int rowIndex, const TableContext& table, const RowLook& look) {
        const MuteVisibility visibility = ScoreboardProduct::state.muteVisibility;
        const bool canMute = !table.history && table.interactive && !player.isLocal && !player.isBot && !player.playerId.empty();
        if (!canMute || visibility == MuteVisibility::Hidden) return 0.0f;
        if (visibility == MuteVisibility::Always) return 1.0f;

        ImGui::PushID(rowIndex);
        const ImGuiID key = ImGui::GetID("##muteFade");
        ImGui::PopID();
        ImGuiStorage* storage = ImGui::GetStateStorage();
        const float target = look.hovered ? 1.0f : 0.0f;
        float fade = storage->GetFloat(key, 0.0f);
        fade += (target - fade) * std::clamp(ImGui::GetIO().DeltaTime * 16.0f, 0.0f, 1.0f);
        if (std::abs(target - fade) < 0.02f) fade = target;
        storage->SetFloat(key, fade);
        return fade;
    }

    // Fades whatever the current draw channel received since `firstVertex`.
    void FadeVerticesSince(ImDrawList* draw, const int firstVertex, const float alpha) {
        for (int index = firstVertex; index < draw->VtxBuffer.Size; ++index) {
            draw->VtxBuffer[index].col = UiColor::ScaleAlpha(draw->VtxBuffer[index].col, alpha);
        }
    }

    void DrawPlayerRow(const Scoreboard::PlayerEntry& player, const int rowIndex, const float rowTop, const TableContext& table, const RowLook& look) {
        const float rowHeight = S(RowBaseHeight());
        const float centerY = rowTop + rowHeight * 0.5f;
        ImGui::TableNextRow(ImGuiTableRowFlags_None, rowHeight);
        const float muteOpacity = MuteOpacity(player, rowIndex, table, look);
        const bool previewMute = table.editMode && !player.isLocal && !player.isBot && !IsBlankRow(player, table) && ScoreboardProduct::state.muteVisibility == MuteVisibility::Always;

        for (std::size_t columnIndex = 0; columnIndex < table.columns.size(); ++columnIndex) {
            const DisplayColumn& column = table.columns[columnIndex];
            ImGui::TableNextColumn();
            const float left = ImGui::GetCursorScreenPos().x;
            const float width = ImGui::GetContentRegionAvail().x;

            StatColumn statId{};
            const bool isStat = IsStatColumn(column.kind, statId);
            if (table.editMode && table.editor && isStat && table.editor->draggingStat == static_cast<int>(statId)) {
                continue;
            }
            const float slideX = (table.editMode && table.editor && isStat) ? table.editor->slideOffsets[static_cast<int>(statId)] : 0.0f;
            DrawCellShade(table.columns, columnIndex, left + slideX, width, rowTop, rowHeight, look.rounding, look.corners);
            if (column.kind == DisplayColumnKind::Player) {
                DrawPlayerIdentityCell(player, rowIndex, left + slideX, width, rowTop, table, look, true);
                continue;
            }

            const bool muteCell = column.kind == table.muteColumn && (muteOpacity > 0.0f || previewMute);
            if (!muteCell) {
                DrawSingleCell(player, column.kind, left + slideX, width, centerY, table);
                continue;
            }
            const float buttonsOpacity = previewMute ? 0.7f : muteOpacity;
            ImDrawList* draw = ImGui::GetWindowDrawList();
            if (buttonsOpacity < 1.0f) {
                const int firstVertex = draw->VtxBuffer.Size;
                DrawSingleCell(player, column.kind, left + slideX, width, centerY, table);
                FadeVerticesSince(draw, firstVertex, 1.0f - buttonsOpacity);
            }
            ImGui::PushID(rowIndex);
            DrawMuteButtons(previewMute ? nullptr : &player, left + slideX, width, centerY, buttonsOpacity, table.palette);
            ImGui::PopID();
        }
    }

    void SetupColumns(const std::span<const DisplayColumn> columns) {
        for (const DisplayColumn& column : columns) {
            if (column.kind == DisplayColumnKind::Player) {
                ImGui::TableSetupColumn("Player", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            } else {
                ImGui::TableSetupColumn(column.header, ImGuiTableColumnFlags_WidthFixed, S(column.baseWidth));
            }
        }
    }

    constexpr ImGuiTableFlags kTableFlags = ImGuiTableFlags_NoBordersInBody | ImGuiTableFlags_PadOuterX;

    struct TeamView {
        const char* label;
        const char* tableId;
        ImU32 accent;
        std::vector<const Scoreboard::PlayerEntry*> players;
        double ratingSum = 0.0;
        int rated = 0;
        // A history match's final points, shown where the live view puts the team's
        // Elo.
        int score = -1;
    };

    struct TeamTotals {
        int kills = 0;
        int deaths = 0;
        int assists = 0;
        long long credits = 0;
        long long objective = 0;
        long long damage = 0;
        long long shielding = 0;
        long long healing = 0;
        Scoreboard::HitCounts hitCounts;
    };

    TeamTotals ComputeTeamTotals(const TeamView& team, const TableContext& table) {
        TeamTotals totals;
        for (const Scoreboard::PlayerEntry* player : team.players) {
            if (!player || IsBlankRow(*player, table)) continue;
            totals.kills += player->kills;
            totals.deaths += player->deaths;
            totals.assists += player->assists;
            totals.credits += player->credits;
            totals.objective += std::max(0, player->objectiveTime);
            totals.damage += player->damageDealt;
            totals.shielding += player->shielding;
            totals.healing += player->healingDone;
            totals.hitCounts.shots += player->hitCounts.shots;
            totals.hitCounts.hits += player->hitCounts.hits;
        }
        return totals;
    }

    bool TotalsAbove(const bool upper) {
        const ScoreboardProduct::State& state = ScoreboardProduct::state;
        return upper ? state.allyTotalsAbove : state.enemyTotalsAbove;
    }

    void DrawDragGrip(ImDrawList* draw, const float x, const float centerY, const ImU32 color) {
        const float stepX = S(3.0f);
        const float stepY = S(3.0f);
        const float r = S(1.05f);
        for (int col = 0; col < 2; ++col) {
            for (int row = -1; row <= 1; ++row) {
                draw->AddCircleFilled(ImVec2(x + static_cast<float>(col) * stepX, centerY + static_cast<float>(row) * stepY), r, color, 8);
            }
        }
    }

    // The hairline goes on the edge that faces the team's players.
    void DrawTeamTotalsBackground(const ImU32 teamAccent, const ImVec2& minimum, const ImVec2& maximum, const bool above, const ScoreboardTheme::ResolvedPalette& palette, const bool drawLeftAccent = true, const float rounding = 0.0f, const ImDrawFlags corners = ImDrawFlags_RoundCornersNone) {
        const unsigned alpha = (palette.dividerBg >> IM_COL32_A_SHIFT) & 0xFFu;
        const ImU32 fill = WithAlpha(UiColor::Lerp(palette.dividerBg, teamAccent, 0.06f), alpha);
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(minimum, maximum, fill, rounding, corners);
        if (drawLeftAccent) {
            // The row's own shape cut down to the stripe follows a rounded corner.
            draw->PushClipRect(minimum, ImVec2(minimum.x + S(3.0f), maximum.y), true);
            draw->AddRectFilled(minimum, maximum, teamAccent, rounding, corners);
            draw->PopClipRect();
        }
        const float lineY = above ? maximum.y : minimum.y;
        draw->AddLine(ImVec2(minimum.x, lineY), ImVec2(maximum.x, lineY), palette.hairline, 1.0f);
    }

    void DrawTeamTotalsCell(const TeamTotals& totals, const DisplayColumnKind kind, const float left, const float width, const float centerY, const TableContext& table) {
        ImFont* font = ImGui::GetFont();
        const float fontSize = S(kSmallFontSize - 1.0f);
        const ScoreboardTheme::ResolvedPalette& p = table.palette;

        switch (kind) {
            case DisplayColumnKind::Player:
                break;
            case DisplayColumnKind::Kda: {
                const Text kills = ScoreboardFormat::Integer(totals.kills);
                const Text deaths = ScoreboardFormat::Integer(totals.deaths);
                const Text assists = ScoreboardFormat::Integer(totals.assists);
                constexpr const char* slash = " / ";
                const float slashWidth = TextWidth(font, fontSize, slash);
                const float lineWidth = TextWidth(font, fontSize, kills.c_str()) + TextWidth(font, fontSize, deaths.c_str()) + TextWidth(font, fontSize, assists.c_str()) + slashWidth * 2.0f;
                const float top = centerY - fontSize * 0.5f;
                float x = left + (width - lineWidth) * 0.5f;
                const auto run = [&](const char* text, const ImU32 color) {
                    PutText(font, fontSize, ImVec2(x, top), color, text);
                    x += TextWidth(font, fontSize, text);
                };
                run(kills.c_str(), p.colorizeStats ? ScoreboardTheme::Kills : p.text);
                run(slash, p.textFaint);
                run(deaths.c_str(), p.colorizeStats ? ScoreboardTheme::Deaths : p.text);
                run(slash, p.textFaint);
                run(assists.c_str(), p.colorizeStats ? ScoreboardTheme::Assists : p.text);
                break;
            }
            case DisplayColumnKind::Credits:
                CenteredText(font, fontSize, left, width, centerY, p.text, FormatStatNumber(totals.credits, font, fontSize, width).c_str());
                break;
            case DisplayColumnKind::Objective:
                CenteredText(font, fontSize, left, width, centerY, p.text, FormatStatNumber(totals.objective, font, fontSize, width).c_str());
                break;
            case DisplayColumnKind::Damage:
                CenteredText(font, fontSize, left, width, centerY, p.colorizeStats ? ScoreboardTheme::Damage : p.text, FormatStatNumber(totals.damage, font, fontSize, width).c_str());
                break;
            case DisplayColumnKind::Shielding:
                CenteredText(font, fontSize, left, width, centerY, p.colorizeStats ? ScoreboardTheme::Shielding : p.text, FormatStatNumber(totals.shielding, font, fontSize, width).c_str());
                break;
            case DisplayColumnKind::Healing:
                CenteredText(font, fontSize, left, width, centerY, p.colorizeStats ? ScoreboardTheme::Healing : p.text, FormatStatNumber(totals.healing, font, fontSize, width).c_str());
                break;
            case DisplayColumnKind::HitRate:
                DrawRate(font, fontSize, left, width, centerY, HitRate(totals.hitCounts), p.text, p);
                break;
            // Hits of weapons without headshots would water down a team's share.
            case DisplayColumnKind::HeadshotRate:
            case DisplayColumnKind::Elo:
            case DisplayColumnKind::Rank:
            case DisplayColumnKind::Talent:
            case DisplayColumnKind::Ping:
            case DisplayColumnKind::Cards:
            case DisplayColumnKind::Items:
                break;
        }
    }

    struct TotalsCell {
        DisplayColumnKind kind;
        float left;
        float width;
    };

    // Steps the table through the totals row and returns where its cells are. A
    // lifted row leaves its cells empty; the team draws it over its rows.
    std::vector<TotalsCell> DrawTeamTotalsRow(const TeamTotals& totals, const float rowTop, const float rowHeight, const bool lifted, const float rounding, const ImDrawFlags corners, const TableContext& table) {
        const float centerY = rowTop + rowHeight * 0.5f;
        ImGui::TableNextRow(ImGuiTableRowFlags_None, rowHeight);
        std::vector<TotalsCell> cells;
        cells.reserve(table.columns.size());
        for (std::size_t columnIndex = 0; columnIndex < table.columns.size(); ++columnIndex) {
            const DisplayColumn& column = table.columns[columnIndex];
            ImGui::TableNextColumn();
            const float left = ImGui::GetCursorScreenPos().x;
            const float width = ImGui::GetContentRegionAvail().x;
            cells.push_back({column.kind, left, width});
            StatColumn statId{};
            const bool isStat = IsStatColumn(column.kind, statId);
            if (lifted || (table.editMode && table.editor && isStat && table.editor->draggingStat == static_cast<int>(statId))) {
                continue;
            }
            const float slideX = (table.editMode && table.editor && isStat) ? table.editor->slideOffsets[static_cast<int>(statId)] : 0.0f;
            DrawCellShade(table.columns, columnIndex, left + slideX, width, rowTop, rowHeight, rounding, corners);
            DrawTeamTotalsCell(totals, column.kind, left + slideX, width, centerY, table);
        }
        return cells;
    }

    // The place a lifted totals row will drop into.
    void DrawTeamTotalsSlot(const ImVec2& minimum, const ImVec2& maximum, const ScoreboardTheme::ResolvedPalette& palette) {
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImVec2 slotMin(minimum.x + S(3.0f), minimum.y + S(2.5f));
        const ImVec2 slotMax(maximum.x - S(3.0f), maximum.y - S(2.5f));
        draw->AddRectFilled(slotMin, slotMax, WithAlpha(palette.headerBg, 210), S(4.0f));
        draw->AddRect(slotMin, slotMax, WithAlpha(palette.hairline, 180), S(4.0f), 0, 1.0f);
    }

    // A totals row being moved, over its team's rows. Its shadow stays within the
    // team.
    void DrawLiftedTeamTotals(const TeamTotals& totals, const std::span<const TotalsCell> cells, const ImU32 teamAccent, const ImVec2& minimum, const ImVec2& maximum, const float teamTop, const float teamBottom, const TableContext& table) {
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->PushClipRect(ImVec2(minimum.x, teamTop), ImVec2(maximum.x, teamBottom), true);
        UiWidgets::DrawShadow(draw, minimum, maximum, 0.0f, 0.45f);
        draw->AddRectFilled(minimum, maximum, table.palette.panelBg);
        DrawTeamTotalsBackground(teamAccent, minimum, maximum, false, table.palette);
        draw->AddRect(minimum, maximum, WithAlpha(teamAccent, 115u), 0.0f, 0, 1.0f);
        const float centerY = (minimum.y + maximum.y) * 0.5f;
        DrawDragGrip(draw, minimum.x + S(10.0f), centerY, WithAlpha(table.palette.textFaint, 165));
        for (const TotalsCell& cell : cells) {
            DrawTeamTotalsCell(totals, cell.kind, cell.left, cell.width, centerY, table);
        }
        draw->PopClipRect();
    }

    // A drag lifts a team's totals row and puts it at whichever end of the team
    // it is held nearer; a click opens the team options.
    void EditTeamTotals(const TeamView& team, const bool upper, const ImVec2& slotMin, const ImVec2& slotMax, const float teamTop, const float teamBottom, InlineEditorState& editor) {
        const int teamIndex = upper ? 0 : 1;
        const float rowHeight = slotMax.y - slotMin.y;
        const float mouseY = ImGui::GetIO().MousePos.y;
        ImGui::PushID(team.tableId);
        ImGui::SetCursorScreenPos(slotMin);
        const bool clicked = ImGui::InvisibleButton("##editTotals", ImVec2(slotMax.x - slotMin.x, rowHeight));
        ImGui::PopID();

        const bool idle = editor.draggingTotals < 0 && editor.draggingStat < 0;
        if (idle && ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 4.0f)) {
            editor.draggingTotals = teamIndex;
            editor.totalsGrabOffsetY = mouseY - (slotMin.y + editor.totalsSlide[teamIndex]);
        }
        if (editor.draggingTotals != teamIndex) {
            if (idle && clicked) {
                editor.openTeamPopup = true;
                editor.popupAnchor = ImVec2(slotMin.x + S(8.0f), slotMax.y + S(4.0f));
            }
            if (idle && ImGui::IsItemHovered()) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                UiWidgets::Tooltip("Drag above or below the team.");
            }
            return;
        }
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            // Let go, it glides from there into its place.
            editor.totalsSlide[teamIndex] = editor.totalsDragY - slotMin.y;
            editor.draggingTotals = -1;
            return;
        }

        editor.totalsDragY = std::clamp(mouseY - editor.totalsGrabOffsetY, teamTop, teamBottom - rowHeight);
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
        const bool above = editor.totalsDragY + rowHeight * 0.5f < (teamTop + teamBottom) * 0.5f;
        bool& placement = upper ? ScoreboardProduct::state.allyTotalsAbove : ScoreboardProduct::state.enemyTotalsAbove;
        if (above == placement) return;
        placement = above;
        // The players move the other way by one totals row, gliding from where
        // they are.
        editor.rowsSlide[teamIndex] += above ? -rowHeight : rowHeight;
    }

    void DrawTeamRail(const TeamView& team, const ImVec2& minimum, const ImVec2& maximum, const float rounding, const ImDrawFlags corners, const TableContext& table) {
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const bool anyDrag = table.editor && table.editor->draggingStat >= 0;
        if (table.editMode && table.editor) {
            ImGui::SetCursorScreenPos(minimum);
            ImGui::PushID(team.tableId);
            if (ImGui::InvisibleButton("##editRail", ImVec2(maximum.x - minimum.x, maximum.y - minimum.y)) && !anyDrag) {
                table.editor->openTeamPopup = true;
                table.editor->popupAnchor = ImVec2(maximum.x + S(6.0f), minimum.y);
            }
            if (!anyDrag && ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImGui::PopID();
        }

        draw->AddRectFilled(minimum, maximum, WithAlpha(team.accent, 34u), rounding, corners);
        draw->AddLine(ImVec2(maximum.x - 1.0f, minimum.y), ImVec2(maximum.x - 1.0f, maximum.y), WithAlpha(team.accent, 95u), 1.0f);
        if (table.editMode) {
            draw->AddRect(ImVec2(minimum.x + 1.0f, minimum.y + 1.0f), ImVec2(maximum.x - 1.0f, maximum.y - 1.0f), WithAlpha(team.accent, 115u), rounding, corners, 1.0f);
        }

        ImFont* strong = OverlayMenuTheme::StrongFont();
        const float size = S(kTeamRailFontSize);
        const ImVec2 center((minimum.x + maximum.x) * 0.5f, (minimum.y + maximum.y) * 0.5f);

        Text elo;
        if (team.score >= 0) {
            std::snprintf(elo.value, sizeof(elo.value), "%d", team.score);
        } else if (ScoreboardProduct::state.showTeamAvgElo && team.rated > 0) {
            std::snprintf(elo.value, sizeof(elo.value), "%.0f", team.ratingSum / team.rated);
        }
        const float labelWidth = TrackedWidth(strong, size, kTeamRailTracking, team.label);
        const float eloWidth = elo.value[0] ? TrackedWidth(strong, size, kEloRailTracking, elo.c_str()) : 0.0f;
        const float gap = S(10.0f);
        const bool showElo = eloWidth > 0.0f && labelWidth + gap + eloWidth <= maximum.y - minimum.y - S(14.0f);

        if (!showElo) {
            VerticalLabel(draw, strong, size, center, team.accent, team.label, kTeamRailTracking);
            return;
        }
        const float start = center.y + (labelWidth + gap + eloWidth) * 0.5f;
        VerticalLabel(draw, strong, size, ImVec2(center.x, start - labelWidth * 0.5f), team.accent, team.label, kTeamRailTracking);
        VerticalLabel(draw, strong, size, ImVec2(center.x, start - labelWidth - gap - eloWidth * 0.5f), team.score >= 0 ? table.palette.text : table.palette.textMuted, elo.c_str(), kEloRailTracking);
    }

    void DrawTeamBanner(const TeamView& team, const bool upper, const float width, const float rounding, const bool roundTop, const TableContext& table) {
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        if (table.editMode && table.editor) {
            if (upper)
                table.editor->allyBannerTop = origin.y;
            else
                table.editor->enemyBannerTop = origin.y;
        }
        const float height = S(kTeamBannerHeight);
        const ImVec2 maximum(origin.x + width, origin.y + height);
        const bool anyDrag = table.editor && table.editor->draggingStat >= 0;
        if (table.editMode && table.editor) {
            ImGui::PushID(team.tableId);
            if (ImGui::InvisibleButton("##editBanner", ImVec2(width, height)) && !anyDrag) {
                table.editor->openTeamPopup = true;
                table.editor->popupAnchor = ImVec2(origin.x + S(8.0f), maximum.y + S(4.0f));
            }
            if (!anyDrag && ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImGui::PopID();
        }
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImDrawFlags corners = roundTop ? ImDrawFlags_RoundCornersTop : ImDrawFlags_RoundCornersNone;
        draw->AddRectFilled(origin, maximum, WithAlpha(team.accent, 28u), roundTop ? rounding : 0.0f, corners);
        if (table.editMode) {
            draw->AddRect(ImVec2(origin.x + 1.0f, origin.y + 1.0f), ImVec2(maximum.x - 1.0f, maximum.y - 1.0f), WithAlpha(team.accent, 115u), roundTop ? rounding : 0.0f, corners, 1.0f);
        }
        draw->AddRectFilled(origin, ImVec2(origin.x + S(3.0f), maximum.y), team.accent, roundTop ? rounding : 0.0f, roundTop ? ImDrawFlags_RoundCornersTopLeft : ImDrawFlags_RoundCornersNone);
        draw->AddLine(ImVec2(origin.x, maximum.y), maximum, table.palette.hairline, 1.0f);

        ImFont* strong = OverlayMenuTheme::StrongFont();
        const float size = S(kSmallFontSize);
        const float centerY = origin.y + height * 0.5f;
        PutText(strong, size, ImVec2(origin.x + S(12.0f), centerY - size * 0.5f), team.accent, team.label);
        if (team.score >= 0) {
            Text score;
            std::snprintf(score.value, sizeof(score.value), "%d", team.score);
            PutText(strong, size, ImVec2(origin.x + S(12.0f) + TextWidth(strong, size, team.label) + S(8.0f), centerY - size * 0.5f), table.palette.text, score.c_str());
        }

        if (ScoreboardProduct::state.showTeamAvgElo && team.rated > 0) {
            Text elo;
            std::snprintf(elo.value, sizeof(elo.value), "Avg Elo %.0f", team.ratingSum / team.rated);
            PutText(ImGui::GetFont(), size, ImVec2(maximum.x - S(12.0f) - TextWidth(ImGui::GetFont(), size, elo.c_str()), centerY - size * 0.5f), table.palette.textMuted, elo.c_str());
        }
        ImGui::SetCursorScreenPos(origin);
        ImGui::Dummy(ImVec2(width, height));
    }

    void DrawTeam(const TeamView& team, const bool upper, const bool roundTop, const bool roundBottom, const float rounding, const float width, const TableContext& table) {
        const ScoreboardProduct::State& state = ScoreboardProduct::state;
        if (state.teamStyle == TeamStyle::Banner) {
            DrawTeamBanner(team, upper, width, rounding, roundTop, table);
        }

        const ImVec2 origin = ImGui::GetCursorScreenPos();
        const float railWidth = state.teamStyle == TeamStyle::SideRail ? S(kTeamRailWidth) : 0.0f;
        const float rowHeight = S(RowBaseHeight());
        const float playersHeight = rowHeight * static_cast<float>(team.players.size());
        const float totalsHeight = state.showTeamTotals ? S(kTeamTotalsRowHeight) : 0.0f;
        const bool totalsAbove = state.showTeamTotals && TotalsAbove(upper);
        const bool totalsBelow = state.showTeamTotals && !totalsAbove;
        const float height = playersHeight + totalsHeight;
        const ImVec2 maximum(origin.x + width, origin.y + height);
        const float totalsTop = totalsAbove ? origin.y : origin.y + playersHeight;
        const int teamIndex = upper ? 0 : 1;
        InlineEditorState* const editor = table.editMode ? table.editor : nullptr;
        const float playersTop = origin.y + (totalsAbove ? totalsHeight : 0.0f) + (editor ? editor->rowsSlide[teamIndex] : 0.0f);
        // A totals row at the card's edge takes that edge's rounding.
        const bool roundPlayersTop = roundTop && !totalsAbove;
        const bool roundPlayersBottom = roundBottom && !totalsBelow;

        if (editor && state.showTeamTotals) {
            EditTeamTotals(team, upper, ImVec2(origin.x, totalsTop), ImVec2(maximum.x, totalsTop + totalsHeight), origin.y, maximum.y, *editor);
        }
        const bool totalsLifted = editor && state.showTeamTotals && (editor->draggingTotals == teamIndex || editor->totalsSlide[teamIndex] != 0.0f);

        if (state.teamStyle == TeamStyle::SideRail) {
            ImDrawFlags corners = ImDrawFlags_RoundCornersNone;
            if (roundPlayersTop) corners |= ImDrawFlags_RoundCornersTopLeft;
            if (roundPlayersBottom) corners |= ImDrawFlags_RoundCornersBottomLeft;
            DrawTeamRail(team, ImVec2(origin.x, playersTop), ImVec2(origin.x + railWidth, playersTop + playersHeight), rounding, corners, table);
        }

        const float tableLeft = origin.x + railWidth;
        const bool anyDrag = table.editor && table.editor->draggingStat >= 0;
        // History rows open nothing, so they do not light up under the mouse.
        // A pressed mute button is the active item; the row must stay hovered under
        // it, or the button vanishes before the release that clicks it.
        const bool windowHovered = (table.interactive || table.editMode) && !anyDrag && !table.editMode && !table.history && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
        std::vector<RowLook> looks(team.players.size());
        if (editor) {
            auto& rowTops = upper ? editor->allyRowTops : editor->enemyRowTops;
            rowTops.reserve(team.players.size());
            for (std::size_t index = 0; index < team.players.size(); ++index) {
                rowTops.push_back(playersTop + rowHeight * static_cast<float>(index));
            }
        }
        for (std::size_t index = 0; index < team.players.size(); ++index) {
            const Scoreboard::PlayerEntry& player = *team.players[index];
            const float top = playersTop + rowHeight * static_cast<float>(index);
            RowLook& look = looks[index];
            look.hovered = windowHovered && !IsBlankRow(player, table) && !player.redacted && ImGui::IsMouseHoveringRect(ImVec2(tableLeft, top), ImVec2(maximum.x, top + rowHeight));
            look.selected = table.interactive && !player.playerId.empty() && !player.isBot && player.playerId == table.selectedPlayerId;
            ImDrawFlags rowCorners = ImDrawFlags_RoundCornersNone;
            if (roundPlayersTop && state.teamStyle != TeamStyle::Banner && index == 0) {
                rowCorners |= state.teamStyle == TeamStyle::SideRail ? ImDrawFlags_RoundCornersTopRight : ImDrawFlags_RoundCornersTop;
            }
            if (roundPlayersBottom && index + 1 == team.players.size()) {
                rowCorners |= state.teamStyle == TeamStyle::SideRail ? ImDrawFlags_RoundCornersBottomRight : ImDrawFlags_RoundCornersBottom;
            }
            look.rounding = rowCorners != ImDrawFlags_RoundCornersNone ? rounding : 0.0f;
            look.corners = rowCorners;
            DrawRowBackground(player, static_cast<int>(index), team.accent, ImVec2(tableLeft, top), ImVec2(maximum.x, top + rowHeight), look, table.palette, index > 0 || (upper && state.teamStyle == TeamStyle::Banner), look.rounding, rowCorners);
        }

        ImDrawFlags totalsCorners = ImDrawFlags_RoundCornersNone;
        if (totalsAbove && roundTop && state.teamStyle != TeamStyle::Banner) totalsCorners = ImDrawFlags_RoundCornersTop;
        if (totalsBelow && roundBottom) totalsCorners = ImDrawFlags_RoundCornersBottom;
        // The rail, not the table, holds a side-rail card's left corners.
        const ImDrawFlags totalsCellCorners = state.teamStyle == TeamStyle::SideRail ? CellCorners(totalsCorners, false, true) : totalsCorners;

        TeamTotals totals;
        if (state.showTeamTotals) {
            totals = ComputeTeamTotals(team, table);
            const ImVec2 totalsMin(origin.x, totalsTop);
            const ImVec2 totalsMax(maximum.x, totalsTop + totalsHeight);
            if (editor) {
                if (upper)
                    editor->allyTotalsTop = totalsTop;
                else
                    editor->enemyTotalsTop = totalsTop;
            }
            if (totalsLifted) {
                DrawTeamTotalsSlot(totalsMin, totalsMax, table.palette);
            } else {
                DrawTeamTotalsBackground(team.accent, totalsMin, totalsMax, totalsAbove, table.palette, true, rounding, totalsCorners);
                if (editor) {
                    ImDrawList* draw = ImGui::GetWindowDrawList();
                    draw->AddRect(ImVec2(totalsMin.x + 1.0f, totalsMin.y + 1.0f), ImVec2(totalsMax.x - 1.0f, totalsMax.y - 1.0f), WithAlpha(team.accent, 115u), rounding, totalsCorners, 1.0f);
                    DrawDragGrip(draw, totalsMin.x + S(10.0f), totalsTop + totalsHeight * 0.5f, WithAlpha(table.palette.textFaint, 130));
                }
            }
        }

        std::vector<TotalsCell> totalsCells;
        ImGui::SetCursorScreenPos(ImVec2(tableLeft, origin.y));
        if (ImGui::BeginTable(team.tableId, static_cast<int>(table.columns.size()), kTableFlags, ImVec2(width - railWidth, 0.0f))) {
            SetupColumns(table.columns);
            if (totalsAbove) {
                totalsCells = DrawTeamTotalsRow(totals, totalsTop, totalsHeight, totalsLifted, rounding, totalsCellCorners, table);
            }
            for (std::size_t index = 0; index < team.players.size(); ++index) {
                DrawPlayerRow(*team.players[index], static_cast<int>(index), playersTop + rowHeight * static_cast<float>(index), table, looks[index]);
            }
            if (totalsBelow) {
                totalsCells = DrawTeamTotalsRow(totals, totalsTop, totalsHeight, totalsLifted, rounding, totalsCellCorners, table);
            }
            ImGui::EndTable();
        }
        if (totalsLifted) {
            const float liftedTop = editor->draggingTotals == teamIndex ? editor->totalsDragY : totalsTop + editor->totalsSlide[teamIndex];
            DrawLiftedTeamTotals(totals, totalsCells, team.accent, ImVec2(origin.x, liftedTop), ImVec2(maximum.x, liftedTop + totalsHeight), origin.y, maximum.y, table);
        }

        ImGui::SetCursorScreenPos(origin);
        ImGui::Dummy(ImVec2(width, height));
    }

    Text TabLabel(const int index) {
        Text label;
        const char* name = ScoreboardProduct::state.tabs[index].name;
        if (name[0]) {
            std::snprintf(label.value, sizeof(label.value), "%s", name);
        } else {
            std::snprintf(label.value, sizeof(label.value), "Tab %d", index + 1);
        }
        return label;
    }

    // Clean pill segmented switch centered in the bottom bar. With too many tabs
    // for the room it shows only the active one, and a click steps to the next.
    void DrawInlineTabSwitch(const float centerX, const float minLeft, const float maxRight, const float barTop, const float barHeight, const ScoreboardTheme::ResolvedPalette& palette, const bool interactive, const bool allowHover) {
        const int tabCount = static_cast<int>(ScoreboardProduct::state.tabs.size());
        if (tabCount < 2) return;
        ImFont* font = ImGui::GetFont();
        ImFont* strong = OverlayMenuTheme::StrongFont();
        const float fontSize = S(kSmallFontSize - 0.5f);
        const float centerY = barTop + barHeight * 0.5f;
        const float inset = S(2.0f);
        const int active = ScoreboardLiveView::ActiveTab();
        float maxTextW = 0.0f;
        for (int index = 0; index < tabCount; ++index) {
            maxTextW = std::max(maxTextW, TextWidth(strong, fontSize, TabLabel(index).c_str()));
        }
        const float room = maxRight - minLeft;
        float segW = maxTextW + S(16.0f);
        if (segW * static_cast<float>(tabCount) + inset * 2.0f > room) {
            segW = maxTextW + S(8.0f);
        }
        const bool compact = segW * static_cast<float>(tabCount) + inset * 2.0f > room;
        const int shownCount = compact ? 1 : tabCount;
        const float totalW = segW * static_cast<float>(shownCount) + inset * 2.0f;
        if (totalW > room) return;

        const float pillH = std::min(barHeight - S(6.0f), S(20.0f));
        const float pillTop = centerY - pillH * 0.5f;
        const float trackLeft = std::clamp(centerX - totalW * 0.5f, minLeft, std::max(minLeft, maxRight - totalW));
        const float rounding = S(5.0f);

        ImDrawList* draw = ImGui::GetWindowDrawList();
        const int thumbIndex = compact ? 0 : active;
        static float g_tabSlide = static_cast<float>(thumbIndex);
        if (OverlayMenuTheme::ReduceMotion()) {
            g_tabSlide = static_cast<float>(thumbIndex);
        } else {
            g_tabSlide += (static_cast<float>(thumbIndex) - g_tabSlide) * std::clamp(ImGui::GetIO().DeltaTime * 20.0f, 0.0f, 1.0f);
        }

        draw->AddRectFilled(ImVec2(trackLeft, pillTop), ImVec2(trackLeft + totalW, pillTop + pillH), palette.slotFill, rounding);
        draw->AddRect(ImVec2(trackLeft, pillTop), ImVec2(trackLeft + totalW, pillTop + pillH), palette.hairline, rounding, 0, 1.0f);

        const ImVec2 thumbMin(trackLeft + inset + g_tabSlide * segW, pillTop + inset);
        const ImVec2 thumbMax(thumbMin.x + segW, pillTop + pillH - inset);
        const ImU32 thumbFill = UiColor::Lerp(palette.tabActiveBg, IM_COL32_WHITE, 0.05f);
        draw->AddRectFilled(thumbMin, thumbMax, thumbFill, std::max(2.0f, rounding - inset));
        draw->AddRect(thumbMin, thumbMax, WithAlpha(palette.text, 34), std::max(2.0f, rounding - inset), 0, 1.0f);

        for (int slot = 0; slot < shownCount; ++slot) {
            const int index = compact ? active : slot;
            const bool selected = index == active;
            const ImVec2 sMin(trackLeft + inset + segW * static_cast<float>(slot), pillTop);
            ImGui::SetCursorScreenPos(sMin);
            ImGui::PushID(slot);
            const bool pressed = ImGui::InvisibleButton("##inlineTab", ImVec2(segW, pillH));
            const bool hovered = interactive && allowHover && ImGui::IsItemHovered();
            ImGui::PopID();
            if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (interactive && pressed) {
                if (compact) {
                    ScoreboardLiveView::NextTab();
                } else {
                    ScoreboardLiveView::SetActiveTab(index);
                }
            }

            CenteredText(selected ? strong : font, fontSize, sMin.x, segW, centerY, selected ? palette.text : (hovered ? palette.text : palette.textMuted), TabLabel(index).c_str());
        }
    }

    // In a history match's bottom bar, where live puts the Stats / Loadouts switch. Its name is on the lighter half and
    // the match's date on the other.
    void DrawHistoryTag(const ScoreboardLiveView::History& history, const float centerX, const float minLeft, const float maxRight, const float centerY, const float barHeight, const ScoreboardTheme::ResolvedPalette& palette) {
        ImFont* strong = OverlayMenuTheme::StrongFont();
        const float fontSize = S(kSmallFontSize - 0.5f);
        const float padding = S(18.0f);
        const char* label = "MATCH HISTORY";
        float labelW = TextWidth(strong, fontSize, label) + padding;
        float dateW = history.date.empty() ? 0.0f : TextWidth(ImGui::GetFont(), fontSize, history.date.c_str()) + padding;
        if (labelW + dateW > maxRight - minLeft) {
            label = "HISTORY";
            labelW = TextWidth(strong, fontSize, label) + padding;
            dateW = 0.0f;
            if (labelW > maxRight - minLeft) return;
        }
        const float tagW = labelW + dateW;
        const float tagH = std::min(barHeight - S(6.0f), S(20.0f));
        const float tagLeft = std::clamp(centerX - tagW * 0.5f, minLeft, std::max(minLeft, maxRight - tagW));
        const ImVec2 tagMin(tagLeft, centerY - tagH * 0.5f);
        const ImVec2 tagMax(tagLeft + tagW, centerY + tagH * 0.5f);
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(tagMin, tagMax, palette.slotFill, S(5.0f));
        draw->AddRectFilled(tagMin, ImVec2(tagMin.x + labelW, tagMax.y), WithAlpha(palette.bestStat, 44), S(5.0f), dateW > 0.0f ? ImDrawFlags_RoundCornersLeft : ImDrawFlags_RoundCornersAll);
        draw->AddRect(tagMin, tagMax, WithAlpha(palette.bestStat, 120), S(5.0f), 0, 1.0f);
        CenteredText(strong, fontSize, tagMin.x, labelW, centerY, palette.bestStat, label);
        if (dateW > 0.0f) CenteredText(ImGui::GetFont(), fontSize, tagMin.x + labelW, dateW, centerY, palette.text, history.date.c_str());
    }

    int FindColumnConfigIndex(const StatColumn col) {
        const ScoreboardProduct::StatColumnList& columns = ActiveTabColumns();
        for (int i = 0; i < ScoreboardProduct::StatColumnCount; ++i) {
            if (columns[i].id == col) return i;
        }
        return -1;
    }

    // A column every tab shows has one width on all of them; 0 gives back its own.
    void SetColumnWidth(const DisplayColumn& column, const float width) {
        StatColumn id{};
        if (!IsStatColumn(column.kind, id)) return;
        const int active = ScoreboardLiveView::ActiveTab();
        for (int index = 0; index < static_cast<int>(ScoreboardProduct::state.tabs.size()); ++index) {
            if (!column.shared && index != active) continue;
            for (StatColumnConfig& entry : ScoreboardProduct::state.tabs[index].columns) {
                if (entry.id == id) entry.width = width;
            }
        }
    }

    // Any column but the player column, which never hides.
    bool IsOptionalColumn(const StatColumn col) {
        return col != StatColumn::Player && IsStatColumnAvailable(col);
    }

    bool HasHiddenStatColumn() {
        for (const StatColumnConfig& entry : ActiveTabColumns()) {
            if (!entry.visible && IsOptionalColumn(entry.id)) return true;
        }
        return false;
    }

    void DrawChevronDownGlyph(ImDrawList* draw, const float x, const float centerY, const ImU32 color) {
        const float halfWidth = S(3.5f);
        const float halfHeight = S(1.75f);
        const ImVec2 points[3] = {
            ImVec2(x, centerY - halfHeight),
            ImVec2(x + halfWidth, centerY + halfHeight),
            ImVec2(x + halfWidth * 2.0f, centerY - halfHeight),
        };
        draw->AddPolyline(points, 3, color, ImDrawFlags_None, S(1.5f));
    }

    void DrawMiddleHeaderBar(const float width, const float rounding, const bool roundTop, const TableContext& table, const PlayerProfileClient::RosterSnapshot* roster) {
        const ScoreboardProduct::State& state = ScoreboardProduct::state;
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        const float height = S(kMiddleHeaderHeight);
        const float railWidth = state.teamStyle == TeamStyle::SideRail ? S(kTeamRailWidth) : 0.0f;
        const ImVec2 maximum(origin.x + width, origin.y + height);

        ImDrawList* draw = ImGui::GetWindowDrawList();
        if (table.editMode && table.editor) table.editor->middleHeaderY = origin.y;
        draw->AddRectFilled(origin, maximum, table.palette.dividerBg, roundTop ? rounding : 0.0f, roundTop ? ImDrawFlags_RoundCornersTop : ImDrawFlags_RoundCornersNone);
        if (!roundTop) draw->AddLine(origin, ImVec2(maximum.x, origin.y), table.palette.hairline, 1.0f);
        draw->AddLine(ImVec2(origin.x, maximum.y), maximum, table.palette.hairline, 1.0f);

        if (railWidth > 0.0f && roster && roster->prefetch.profilesCached < roster->prefetch.total) {
            DrawSpinner(draw, ImVec2(origin.x + railWidth * 0.5f, origin.y + height * 0.5f), S(5.0f), table.palette.text);
        }

        // Capture column cell bounds for inline click and drag-to-reorder.
        struct HeaderCellBounds {
            DisplayColumnKind kind;
            float left;
            float right;
        };
        std::vector<HeaderCellBounds> cellBounds;
        cellBounds.reserve(table.columns.size());

        ImGui::SetCursorScreenPos(ImVec2(origin.x + railWidth, origin.y));
        if (ImGui::BeginTable("##middleHeaders", static_cast<int>(table.columns.size()), kTableFlags, ImVec2(width - railWidth, 0.0f))) {
            SetupColumns(table.columns);
            ImGui::TableNextRow(ImGuiTableRowFlags_None, height);
            ImFont* font = ImGui::GetFont();
            ImFont* strong = OverlayMenuTheme::StrongFont();
            const float size = S(kHeaderFontSize);
            const float centerY = origin.y + height * 0.5f;
            const bool anyDrag = table.editMode && table.editor && table.editor->draggingStat >= 0;

            int visibleStatsCount = 0;
            for (const StatColumnConfig& entry : ActiveTabColumns()) {
                if (entry.visible && IsOptionalColumn(entry.id)) ++visibleStatsCount;
            }

            for (int colIdx = 0; colIdx < static_cast<int>(table.columns.size()); ++colIdx) {
                const DisplayColumn& column = table.columns[colIdx];
                ImGui::TableNextColumn();
                const float colLeft = ImGui::GetCursorScreenPos().x;
                const float colWidth = ImGui::GetContentRegionAvail().x;
                cellBounds.push_back({column.kind, colLeft, colLeft + colWidth});

                StatColumn statId{};
                const bool isStat = IsStatColumn(column.kind, statId);
                const bool isPlayer = column.kind == DisplayColumnKind::Player;
                const bool isRemovable = isStat && !isPlayer && visibleStatsCount > 1;
                const float slideX = (table.editMode && table.editor && isStat) ? table.editor->slideOffsets[static_cast<int>(statId)] : 0.0f;
                const float drawnLeft = colLeft + slideX;

                if (table.editMode && table.editor && isStat && table.editor->draggingStat == static_cast<int>(statId)) {
                    const ImVec2 slotMin(colLeft, origin.y + S(4.5f));
                    const ImVec2 slotMax(colLeft + colWidth, origin.y + height - S(3.5f));
                    draw->AddRectFilled(slotMin, slotMax, WithAlpha(table.palette.headerBg, 210), S(4.0f));
                    draw->AddRect(slotMin, slotMax, WithAlpha(table.palette.hairline, 180), S(4.0f), 0, 1.0f);
                    continue;
                }
                DrawCellShade(table.columns, static_cast<std::size_t>(colIdx), drawnLeft, colWidth, origin.y, height, roundTop ? rounding : 0.0f, roundTop ? ImDrawFlags_RoundCornersTop : ImDrawFlags_RoundCornersNone);

                if (table.editMode && table.editor && isStat) {
                    const ImVec2 hMin(drawnLeft, origin.y + S(4.5f));
                    const ImVec2 hMax(drawnLeft + colWidth, origin.y + height - S(3.5f));
                    ImGui::PushID(colIdx + 100);
                    ImGui::SetCursorScreenPos(hMin);
                    ImGui::SetNextItemAllowOverlap();
                    ImGui::InvisibleButton("##editColHdr", ImVec2(std::max(1.0f, colWidth), hMax.y - hMin.y));
                    const bool hdrHovered = !anyDrag && ImGui::IsItemHovered();
                    const bool hdrActive = ImGui::IsItemActive();
                    const bool hdrDeactivated = ImGui::IsItemDeactivated();

                    bool removeHovered = false;
                    bool clickedRemove = false;
                    const ImVec2 xCenter(hMax.x, hMin.y);
                    const float xRadius = S(5.5f);
                    if (isRemovable) {
                        const float hitSize = S(14.0f);
                        ImGui::SetCursorScreenPos(ImVec2(xCenter.x - hitSize * 0.5f, xCenter.y - hitSize * 0.5f));
                        clickedRemove = ImGui::InvisibleButton("##removeCol", ImVec2(hitSize, hitSize)) && !anyDrag;
                        removeHovered = !anyDrag && ImGui::IsItemHovered();
                    }

                    if (hdrActive && table.editor->draggingStat < 0 && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 4.0f)) {
                        table.editor->draggingStat = static_cast<int>(statId);
                        table.editor->draggingKind = column.kind;
                        table.editor->draggedDuringPress = true;
                        table.editor->dragGrabOffsetX = ImGui::GetIO().MousePos.x - drawnLeft;
                        table.editor->dragCurrentX = drawnLeft;
                        table.editor->dragWidth = colWidth;
                    } else if (hdrDeactivated && !table.editor->draggedDuringPress && table.editor->draggingStat < 0) {
                        (isPlayer ? table.editor->openPlayerPopup : table.editor->openColumnPopup) = true;
                        table.editor->popupColumn = statId;
                        table.editor->popupAnchor = ImVec2(hMin.x, origin.y + height + S(4.0f));
                    }

                    if (clickedRemove) {
                        const int cfgIdx = FindColumnConfigIndex(statId);
                        if (cfgIdx >= 0) ActiveTabColumns()[cfgIdx].visible = false;
                    }

                    if (hdrHovered || removeHovered) {
                        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    }
                    if (hdrHovered && !removeHovered && !hdrActive) UiWidgets::Tooltip("Click for column options. Drag to move.");

                    draw->AddRectFilled(hMin, hMax, WithAlpha(table.palette.panelBg, 110), S(4.0f));
                    draw->AddRect(hMin, hMax, WithAlpha(table.palette.border, 190), S(4.0f), 0, 1.0f);

                    if (isPlayer) {
                        DrawDragGrip(draw, drawnLeft + S(6.0f), centerY, WithAlpha(table.palette.textFaint, 165));
                        const float textX = drawnLeft + S(16.0f);
                        PutText(strong, size, ImVec2(textX, centerY - size * 0.5f), table.palette.textMuted, column.header);
                        DrawChevronDownGlyph(draw, textX + TextWidth(strong, size, column.header) + S(6.0f), centerY, table.palette.textMuted);
                    } else {
                        if (colWidth >= S(56.0f)) {
                            DrawDragGrip(draw, drawnLeft + S(5.5f), centerY, WithAlpha(table.palette.textFaint, 130));
                        }
                        CenteredText(font, size, drawnLeft, colWidth, centerY, table.palette.textMuted, column.header);
                    }

                    if (isRemovable) {
                        draw->PushClipRectFullScreen();
                        const ImU32 circleBg = removeHovered ? OverlayMenuTheme::Palette::Danger : WithAlpha(OverlayMenuTheme::Palette::WindowBg, 248);
                        const ImU32 circleBorder = removeHovered ? OverlayMenuTheme::Palette::Danger : WithAlpha(table.palette.textMuted, 130);
                        const ImU32 xColor = removeHovered ? IM_COL32(255, 255, 255, 245) : table.palette.textMuted;
                        draw->AddCircleFilled(xCenter, xRadius, circleBg, 16);
                        draw->AddCircle(xCenter, xRadius, circleBorder, 16, 1.0f);
                        const float crossR = S(2.2f);
                        draw->AddLine(ImVec2(xCenter.x - crossR, xCenter.y - crossR), ImVec2(xCenter.x + crossR, xCenter.y + crossR), xColor, 1.25f);
                        draw->AddLine(ImVec2(xCenter.x - crossR, xCenter.y + crossR), ImVec2(xCenter.x + crossR, xCenter.y - crossR), xColor, 1.25f);
                        draw->PopClipRect();
                    }
                    ImGui::PopID();
                } else if (isPlayer) {
                    PutText(strong, size, ImVec2(drawnLeft + S(4.0f), centerY - size * 0.5f), table.palette.textMuted, column.header);
                } else {
                    CenteredText(font, size, drawnLeft, colWidth, centerY, table.palette.textMuted, column.header);
                }
            }
            ImGui::EndTable();
        }

        // Dragging the border between two pills trades width between just those
        // columns, so the others stay put; a double-click gives both their own widths
        // back.
        if (table.editMode && table.editor && table.editor->draggingStat < 0) {
            InlineEditorState& editor = *table.editor;
            for (std::size_t index = 0; index + 1 < cellBounds.size(); ++index) {
                const DisplayColumn& leftColumn = table.columns[index];
                const DisplayColumn& rightColumn = table.columns[index + 1];
                const float borderX = (cellBounds[index].right + cellBounds[index + 1].left) * 0.5f;
                const float hitWidth = S(8.0f);
                ImGui::PushID(static_cast<int>(index) + 300);
                ImGui::SetCursorScreenPos(ImVec2(borderX - hitWidth * 0.5f, origin.y + S(12.0f)));
                ImGui::InvisibleButton("##resizeColumn", ImVec2(hitWidth, std::max(1.0f, height - S(14.0f))));
                const bool hovered = ImGui::IsItemHovered();
                const bool active = ImGui::IsItemActive();
                if (ImGui::IsItemActivated()) {
                    editor.resizeStartMouseX = ImGui::GetIO().MousePos.x;
                    editor.resizeGrowthLeft = leftColumn.growth;
                    editor.resizeGrowthRight = rightColumn.growth;
                    editor.resizeStartLeft = leftColumn.baseWidth / leftColumn.growth;
                    editor.resizeStartRight = rightColumn.baseWidth / rightColumn.growth;
                }
                if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                    SetColumnWidth(leftColumn, 0.0f);
                    SetColumnWidth(rightColumn, 0.0f);
                } else if (active) {
                    // Moved in drawn widths, so the border follows the pointer and the
                    // other columns stay put.
                    const float drawnLeft = editor.resizeStartLeft * editor.resizeGrowthLeft;
                    const float drawnRight = editor.resizeStartRight * editor.resizeGrowthRight;
                    const float shift = std::clamp((ImGui::GetIO().MousePos.x - editor.resizeStartMouseX) / g_scale, MinimumColumnWidth(leftColumn) - drawnLeft, drawnRight - MinimumColumnWidth(rightColumn));
                    SetColumnWidth(leftColumn, std::clamp((drawnLeft + shift) / editor.resizeGrowthLeft, 1.0f, ScoreboardProduct::MaximumColumnWidth));
                    SetColumnWidth(rightColumn, std::clamp((drawnRight - shift) / editor.resizeGrowthRight, 1.0f, ScoreboardProduct::MaximumColumnWidth));
                }
                if (hovered || active) {
                    ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
                    draw->AddLine(ImVec2(borderX, origin.y + S(7.0f)), ImVec2(borderX, origin.y + height - S(6.0f)), WithAlpha(table.palette.text, active ? 230 : 160), S(2.0f));
                    if (!active) UiWidgets::Tooltip("Drag to resize. Double-click to reset.");
                }
                ImGui::PopID();
            }
        }

        // Track lifted column drag across all columns (including past narrow edge
        // columns), swap at neighbor midpoints, and slide smoothly on drop.
        if (table.editMode && table.editor && table.editor->draggingStat >= 0) {
            int idx = -1;
            for (int i = 0; i < static_cast<int>(cellBounds.size()); ++i) {
                StatColumn s{};
                if (IsStatColumn(cellBounds[i].kind, s) && static_cast<int>(s) == table.editor->draggingStat) {
                    idx = i;
                    break;
                }
            }

            const float minDragX = cellBounds.empty() ? (origin.x + railWidth) : cellBounds.front().left;
            const float maxRightX = cellBounds.empty() ? maximum.x : cellBounds.back().right;
            const float maxDragX = std::max(minDragX, maxRightX - table.editor->dragWidth);
            table.editor->dragCurrentX = std::clamp(ImGui::GetIO().MousePos.x - table.editor->dragGrabOffsetX, minDragX, maxDragX);

            if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) || idx < 0) {
                if (idx >= 0) {
                    table.editor->slideOffsets[table.editor->draggingStat] = table.editor->dragCurrentX - cellBounds[idx].left;
                }
                table.editor->draggingStat = -1;
            } else {
                const float dragLeft = table.editor->dragCurrentX;
                const float dragRight = dragLeft + table.editor->dragWidth;
                const auto curStat = static_cast<StatColumn>(table.editor->draggingStat);
                bool swapped = false;
                if (idx > 0) {
                    const float prevMid = (cellBounds[idx - 1].left + cellBounds[idx - 1].right) * 0.5f;
                    StatColumn prevStat{};
                    if (dragLeft < prevMid && IsStatColumn(cellBounds[idx - 1].kind, prevStat)) {
                        const int a = FindColumnConfigIndex(curStat);
                        const int b = FindColumnConfigIndex(prevStat);
                        if (a >= 0 && b >= 0) {
                            std::swap(ActiveTabColumns()[a], ActiveTabColumns()[b]);
                            table.editor->slideOffsets[static_cast<int>(prevStat)] -= cellBounds[idx].right - cellBounds[idx - 1].right;
                            swapped = true;
                        }
                    }
                }
                if (!swapped && idx + 1 < static_cast<int>(cellBounds.size())) {
                    const float nextMid = (cellBounds[idx + 1].left + cellBounds[idx + 1].right) * 0.5f;
                    StatColumn nextStat{};
                    if (dragRight > nextMid && IsStatColumn(cellBounds[idx + 1].kind, nextStat)) {
                        const int a = FindColumnConfigIndex(curStat);
                        const int b = FindColumnConfigIndex(nextStat);
                        if (a >= 0 && b >= 0) {
                            std::swap(ActiveTabColumns()[a], ActiveTabColumns()[b]);
                            table.editor->slideOffsets[static_cast<int>(nextStat)] += cellBounds[idx + 1].left - cellBounds[idx].left;
                        }
                    }
                }
            }
        }
        if (table.editMode && table.editor && !ImGui::IsMouseDown(ImGuiMouseButton_Left) && table.editor->draggingStat < 0) {
            table.editor->draggedDuringPress = false;
        }

        ImGui::SetCursorScreenPos(origin);
        ImGui::Dummy(ImVec2(width, height));
    }

    void DrawCopyIcon(ImDrawList* draw, const ImVec2& min, const float size, const ImU32 color) {
        const float backOffset = size * 0.24f;
        const float boxSize = size * 0.72f;
        draw->AddRect(ImVec2(min.x + backOffset, min.y), ImVec2(min.x + backOffset + boxSize, min.y + boxSize), WithAlpha(color, 150), S(1.5f), 0, 1.1f);
        draw->AddRectFilled(ImVec2(min.x, min.y + backOffset), ImVec2(min.x + boxSize, min.y + backOffset + boxSize), IM_COL32(18, 21, 32, 230), S(1.5f));
        draw->AddRect(ImVec2(min.x, min.y + backOffset), ImVec2(min.x + boxSize, min.y + backOffset + boxSize), color, S(1.5f), 0, 1.1f);
    }

    // The game's Cauterize icon: a healing cross cracked between its inner
    // corners. The crack is a gap between two pieces rather than a line in the
    // footer colour, which is translucent at lower opacities.
    void DrawCauterizeIcon(ImDrawList* draw, const ImVec2& center, const float size, const ImU32 color) {
        // Whole pixels keep the arms crisp. Points are in units of the arm's half thickness.
        const float half = std::round(size * 0.5f);
        const float arm = std::max(1.0f, std::round(half * 0.4f));
        const float tip = half / arm;
        const ImVec2 upperRight[] = {{-1.0f, -tip}, {1.0f, -tip}, {1.0f, -1.0f}, {tip, -1.0f}, {tip, 1.0f}};
        const ImVec2 lowerLeft[] = {{1.0f, tip}, {-1.0f, tip}, {-1.0f, 1.0f}, {-tip, 1.0f}, {-tip, -1.0f}};
        struct CrackPoint {
            ImVec2 at;
            // How far each piece pulls back there, in openings.
            float open;
        };
        // Jagged, gaping at the upper corner and narrowing to a hairline at the lower one.
        constexpr CrackPoint kCrack[] = {{{-1.0f, -1.0f}, 1.4f}, {{-0.15f, -0.8f}, 1.4f}, {{-0.4f, 0.1f}, 1.2f}, {{0.45f, 0.25f}, 0.95f}, {{1.0f, 1.0f}, 0.2f}};
        const float opening = std::max(1.5f, size * 0.14f) * 0.5f * 0.70710678f;
        const ImVec2 origin(std::round(center.x), std::round(center.y));
        // Clockwise on screen, as anti-aliased fills need.
        for (const float side : {-1.0f, 1.0f}) {
            const bool upper = side > 0.0f;
            const auto point = [&](const ImVec2& at, const float open) { return ImVec2(origin.x + at.x * arm + side * open, origin.y + at.y * arm - side * open); };
            for (const ImVec2& corner : upper ? std::span<const ImVec2>(upperRight) : std::span<const ImVec2>(lowerLeft))
                draw->PathLineTo(point(corner, 0.0f));
            for (int index = 0; index < IM_ARRAYSIZE(kCrack); ++index) {
                const CrackPoint& crack = kCrack[upper ? IM_ARRAYSIZE(kCrack) - 1 - index : index];
                draw->PathLineTo(point(crack.at, crack.open * opening));
            }
            draw->PathFillConcave(color);
        }
    }

    ImU32 CauterizeColor(const int percent) {
        constexpr ImU32 kYellow = IM_COL32(245, 205, 85, 255);
        constexpr ImU32 kOrange = IM_COL32(245, 130, 65, 255);
        constexpr ImU32 kDeepRed = IM_COL32(215, 45, 62, 255);
        const float t = std::clamp(static_cast<float>(percent) / 90.0f, 0.0f, 1.0f);
        return t < 0.5f ? UiColor::Lerp(kYellow, kOrange, t * 2.0f) : UiColor::Lerp(kOrange, kDeepRed, (t - 0.5f) * 2.0f);
    }

    // Integrated bottom bar inside the card's rounded lower edge (matches the
    // game scoreboard's clean corner Match ID placement without dangling pills).
    void DrawBottomBar(const float width, const float rounding, const Scoreboard::Snapshot& snapshot, const TableContext& table) {
        const ScoreboardProduct::State& state = ScoreboardProduct::state;
        const ScoreboardLiveView::History* history = table.history;
        const bool hasMatchInfo = snapshot.isInGame && !snapshot.isInDraft;
        const bool hasId = state.showMatchId && !StreamerMode::HidesFromPlayer() && (history ? !history->matchId.empty() : snapshot.matchId != 0);
        const bool anyDrag = table.editMode && table.editor && table.editor->draggingStat >= 0;

        const ImVec2 origin = ImGui::GetCursorScreenPos();
        if (table.editMode && table.editor) table.editor->bottomBarTop = origin.y;
        const float height = S(kBottomBarHeight);
        const ImVec2 maximum(origin.x + width, origin.y + height);
        const float centerY = origin.y + height * 0.5f;
        const float smallSize = S(kSmallFontSize - 0.5f);
        ImFont* font = ImGui::GetFont();
        ImFont* strong = OverlayMenuTheme::StrongFont();
        ImDrawList* draw = ImGui::GetWindowDrawList();

        draw->AddRectFilled(origin, maximum, table.palette.dividerBg, rounding, ImDrawFlags_RoundCornersBottom);
        draw->AddLine(origin, ImVec2(maximum.x, origin.y), table.palette.hairline, 1.0f);

        float leftEnd = origin.x + S(12.0f);
        float leftX = origin.x + S(12.0f);
        if (history && history->back) {
            const char* backLabel = "\xE2\x80\xB9 Back";
            const float pillH = std::min(height - S(6.0f), S(20.0f));
            const float pillW = TextWidth(strong, smallSize, backLabel) + S(16.0f);
            const ImVec2 pillMin(origin.x + S(6.0f), centerY - pillH * 0.5f);
            ImGui::SetCursorScreenPos(pillMin);
            const bool pressed = ImGui::InvisibleButton("##historyBack", ImVec2(pillW, pillH));
            const bool hovered = ImGui::IsItemHovered();
            if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            draw->AddRectFilled(pillMin, ImVec2(pillMin.x + pillW, pillMin.y + pillH), hovered ? table.palette.rowHoverBg : table.palette.slotFill, S(5.0f));
            draw->AddRect(pillMin, ImVec2(pillMin.x + pillW, pillMin.y + pillH), table.palette.hairline, S(5.0f), 0, 1.0f);
            CenteredText(strong, smallSize, pillMin.x, pillW, centerY, hovered ? table.palette.text : table.palette.textMuted, backLabel);
            if (pressed) history->back();
            leftX = pillMin.x + pillW + S(10.0f);
            leftEnd = leftX;
        }
        if (hasMatchInfo && state.showCauterize && !history) {
            const int cautPercent = snapshot.cauterizePercent;
            Text cautPct;
            if (cautPercent >= 0) {
                std::snprintf(cautPct.value, sizeof(cautPct.value), "%d%%", cautPercent);
            } else {
                std::snprintf(cautPct.value, sizeof(cautPct.value), "--");
            }
            const float iconSize = S(14.0f);
            const float partGap = S(7.0f);
            const float pctW = TextWidth(strong, smallSize, cautPct.c_str());
            constexpr int kSteps = 9;
            const float tickW = S(4.0f);
            const float tickH = S(9.0f);
            const float tickGap = S(2.0f);
            const float ticksW = static_cast<float>(kSteps) * tickW + static_cast<float>(kSteps - 1) * tickGap;
            const bool showTicks = cautPercent >= 0 && (leftX + iconSize + partGap + ticksW + partGap + pctW < origin.x + width * 0.42f);

            const float cautEndX = leftX + iconSize + partGap + (showTicks ? ticksW + partGap : 0.0f) + pctW;
            if (table.editMode && table.editor) {
                const float pillH = std::min(height - S(6.0f), S(20.0f));
                const ImVec2 hitMin(leftX - S(4.0f), centerY - pillH * 0.5f);
                const ImVec2 hitMax(cautEndX + S(4.0f), centerY + pillH * 0.5f);
                ImGui::SetCursorScreenPos(hitMin);
                if (ImGui::InvisibleButton("##editFooterCaut", ImVec2(hitMax.x - hitMin.x, pillH)) && !anyDrag) {
                    table.editor->openFooterPopup = true;
                    table.editor->popupAnchor = ImVec2(hitMin.x, origin.y - S(4.0f));
                }
                if (!anyDrag && ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                draw->AddRectFilled(hitMin, hitMax, table.palette.slotFill, S(5.0f));
                draw->AddRect(hitMin, hitMax, table.palette.hairline, S(5.0f), 0, 1.0f);
            }

            const ImU32 cautColor = cautPercent >= 0 ? CauterizeColor(cautPercent) : table.palette.textMuted;
            DrawCauterizeIcon(draw, ImVec2(leftX + iconSize * 0.5f, centerY), iconSize, cautColor);
            leftX += iconSize + partGap;

            if (showTicks) {
                const float tickTop = centerY - tickH * 0.5f;
                const ImU32 unlit = WithAlpha(table.palette.text, 24u);
                const ImU32 halfLit = WithAlpha(cautColor, 130u);
                for (int step = 0; step < kSteps; ++step) {
                    const int threshold = (step + 1) * 10;
                    const ImU32 fill = cautPercent >= threshold ? cautColor : (cautPercent >= threshold - 5 ? halfLit : unlit);
                    const float tx = leftX + static_cast<float>(step) * (tickW + tickGap);
                    draw->AddRectFilled(ImVec2(tx, tickTop), ImVec2(tx + tickW, tickTop + tickH), fill, S(1.5f));
                }
                leftX += ticksW + partGap;
            }
            PutText(strong, smallSize, ImVec2(leftX, centerY - smallSize * 0.5f), cautColor, cautPct.c_str());
            leftX += pctW;
            leftEnd = leftX + S(10.0f);
        }

        float rightLimit = maximum.x - S(12.0f);
        if (hasId) {
            const Audience::Private player(draw);
            Text idNumber;
            if (history) {
                std::snprintf(idNumber.value, sizeof(idNumber.value), "%s", history->matchId.c_str());
            } else {
                std::snprintf(idNumber.value, sizeof(idNumber.value), "%u", snapshot.matchId);
            }
            const bool copied = (ImGui::GetTime() - g_matchIdCopiedAt) < 1.25;
            Text label;
            if (copied) {
                std::snprintf(label.value, sizeof(label.value), "Copied %s", idNumber.c_str());
            } else {
                std::snprintf(label.value, sizeof(label.value), "Match ID: %s", idNumber.c_str());
            }
            const float iconSize = S(10.0f);
            const float iconGap = S(6.0f);
            const float textW = TextWidth(font, smallSize, label.c_str());
            const float areaW = iconSize + iconGap + textW + S(12.0f);
            const ImVec2 hitMin(maximum.x - areaW, origin.y);

            bool hovered = false;
            if (table.interactive) {
                ImGui::SetCursorScreenPos(hitMin);
                if (ImGui::InvisibleButton("##copyMatchIdBottom", ImVec2(areaW, height))) {
                    ImGui::SetClipboardText(idNumber.c_str());
                    g_matchIdCopiedAt = ImGui::GetTime();
                }
                hovered = ImGui::IsItemHovered();
                if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            } else if (table.editMode && table.editor) {
                ImGui::SetCursorScreenPos(hitMin);
                if (ImGui::InvisibleButton("##editFooterId", ImVec2(areaW, height)) && !anyDrag) {
                    table.editor->openFooterPopup = true;
                    table.editor->popupAnchor = ImVec2(hitMin.x, origin.y - S(4.0f));
                }
                hovered = !anyDrag && ImGui::IsItemHovered();
                if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            }

            const ImU32 color = copied ? table.palette.bestStat : (hovered ? table.palette.text : table.palette.textMuted);
            if (table.editMode) {
                const float pillH = std::min(height - S(6.0f), S(20.0f));
                const ImVec2 pillMin(hitMin.x, centerY - pillH * 0.5f);
                const ImVec2 pillMax(maximum.x - S(8.0f), centerY + pillH * 0.5f);
                draw->AddRectFilled(pillMin, pillMax, table.palette.slotFill, S(5.0f));
                draw->AddRect(pillMin, pillMax, table.palette.hairline, S(5.0f), 0, 1.0f);
            }
            const float drawLeft = maximum.x - S(12.0f) - textW - iconGap - iconSize;
            DrawCopyIcon(draw, ImVec2(drawLeft, centerY - iconSize * 0.5f), iconSize, color);
            PutText(font, smallSize, ImVec2(drawLeft + iconSize + iconGap, centerY - smallSize * 0.5f), color, label.c_str());
            rightLimit = hitMin.x - S(8.0f);
        } else if (table.editMode && table.editor) {
            const char* hint = "Match ID hidden";
            const float textW = TextWidth(font, smallSize, hint);
            const ImVec2 hitMin(maximum.x - textW - S(20.0f), origin.y);
            ImGui::SetCursorScreenPos(hitMin);
            if (ImGui::InvisibleButton("##editFooterHidden", ImVec2(textW + S(20.0f), height)) && !anyDrag) {
                table.editor->openFooterPopup = true;
                table.editor->popupAnchor = ImVec2(hitMin.x, origin.y - S(4.0f));
            }
            if (!anyDrag && ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            const float pillH = std::min(height - S(6.0f), S(20.0f));
            const ImVec2 pillMin(hitMin.x, centerY - pillH * 0.5f);
            const ImVec2 pillMax(maximum.x - S(8.0f), centerY + pillH * 0.5f);
            draw->AddRectFilled(pillMin, pillMax, table.palette.slotFill, S(5.0f));
            draw->AddRect(pillMin, pillMax, table.palette.hairline, S(5.0f), 0, 1.0f);
            PutText(font, smallSize, ImVec2(maximum.x - S(14.0f) - textW, centerY - smallSize * 0.5f), table.palette.textMuted, hint);
            rightLimit = hitMin.x - S(8.0f);
        }

        if (table.editMode && table.editor && HasHiddenStatColumn()) {
            const char* addText = "+ Add col";
            const float addW = TextWidth(strong, smallSize, addText) + S(16.0f);
            const float addH = std::min(height - S(6.0f), S(20.0f));
            const ImVec2 addMin(rightLimit - addW, centerY - addH * 0.5f);
            const ImVec2 addMax(rightLimit, centerY + addH * 0.5f);
            ImGui::SetCursorScreenPos(addMin);
            if (ImGui::InvisibleButton("##addHiddenCol", ImVec2(addW, addH)) && !anyDrag) {
                table.editor->openAddColPopup = true;
                table.editor->popupAnchor = ImVec2(addMin.x, origin.y - S(4.0f));
            }
            const bool addHovered = !anyDrag && ImGui::IsItemHovered();
            if (addHovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            draw->AddRectFilled(addMin, addMax, table.palette.slotFill, S(5.0f));
            draw->AddRect(addMin, addMax, table.palette.hairline, S(5.0f), 0, 1.0f);
            CenteredText(strong, smallSize, addMin.x, addW, centerY, table.palette.textMuted, addText);
            rightLimit = addMin.x - S(8.0f);
        }

        if (history) {
            DrawHistoryTag(*history, origin.x + width * 0.5f, leftEnd, rightLimit, centerY, height, table.palette);
        } else {
            DrawInlineTabSwitch(origin.x + width * 0.5f, leftEnd, rightLimit, origin.y, height, table.palette, (table.interactive || table.editMode) && !anyDrag, !anyDrag);
        }

        ImGui::SetCursorScreenPos(origin);
        ImGui::Dummy(ImVec2(width, height));
    }

    // What a history match is waiting on, in a team's empty rows: the message in
    // both teams, except that a failed read offers its retry in the lower one.
    void DrawHistoryTeamMessage(const ScoreboardLiveView::History& history, const bool upper, const float left, const float right, const float top, const float bottom, const ScoreboardTheme::ResolvedPalette& palette) {
        ImFont* font = ImGui::GetFont();
        ImFont* strong = OverlayMenuTheme::StrongFont();
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const float width = right - left;
        const float centerY = (top + bottom) * 0.5f;
        const float bodySize = S(kBodyFontSize - 1.0f);
        const float smallSize = S(kSmallFontSize);

        if (!upper && history.retry) {
            const char* retryLabel = "Try again";
            const float retryH = S(24.0f);
            const float retryW = TextWidth(strong, smallSize, retryLabel) + S(24.0f);
            const ImVec2 retryMin(left + (width - retryW) * 0.5f, centerY - retryH * 0.5f);
            ImGui::SetCursorScreenPos(retryMin);
            const bool pressed = ImGui::InvisibleButton("##historyRetry", ImVec2(retryW, retryH));
            const bool hovered = ImGui::IsItemHovered();
            if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            draw->AddRectFilled(retryMin, ImVec2(retryMin.x + retryW, retryMin.y + retryH), hovered ? palette.rowHoverBg : palette.slotFill, S(6.0f));
            draw->AddRect(retryMin, ImVec2(retryMin.x + retryW, retryMin.y + retryH), palette.hairline, S(6.0f), 0, 1.0f);
            CenteredText(strong, smallSize, retryMin.x, retryW, centerY, hovered ? palette.text : palette.textMuted, retryLabel);
            if (pressed) history.retry();
            return;
        }

        const bool hasDetail = upper && !history.detail.empty();
        const float spinnerRadius = S(6.0f);
        const float spinnerRoom = history.loading ? spinnerRadius * 2.0f + S(10.0f) : 0.0f;
        const float textW = TextWidth(strong, bodySize, history.message.c_str());
        const float lineLeft = left + (width - spinnerRoom - textW) * 0.5f;
        const float lineY = hasDetail ? centerY - (bodySize + S(5.0f) + smallSize) * 0.5f + bodySize * 0.5f : centerY;
        ImGui::PushClipRect(ImVec2(left + S(8.0f), top), ImVec2(right - S(8.0f), bottom), true);
        if (history.loading) DrawSpinner(draw, ImVec2(lineLeft + spinnerRadius, lineY), spinnerRadius, palette.textMuted);
        PutText(strong, bodySize, ImVec2(lineLeft + spinnerRoom, lineY - bodySize * 0.5f), palette.textMuted, history.message.c_str());
        if (hasDetail) CenteredText(font, smallSize, left, width, lineY + bodySize * 0.5f + S(5.0f) + smallSize * 0.5f, palette.textFaint, history.detail.c_str());
        ImGui::PopClipRect();
    }

    void ColumnShadeRow(const StatColumn id) {
        float& shade = ScoreboardProduct::state.columnShades[static_cast<int>(id)];
        float percent = shade * 100.0f;
        if (UiWidgets::SliderRow("inlineColumnShade", "Background brightness", &percent, -100.0f, 100.0f, "%+.0f%%", "Below 0 darkens this column's cells on every tab, above 0 lightens them.")) {
            shade = std::round(percent) / 100.0f;
        }
    }

    void RenderInlineEditorPopups(InlineEditorState& editor) {
        if (editor.openPlayerPopup) {
            ImGui::OpenPopup("##sbPlayerEditPopup");
            editor.openPlayerPopup = false;
        }
        if (editor.openColumnPopup) {
            ImGui::OpenPopup("##sbColumnPopup");
            editor.openColumnPopup = false;
        }
        if (editor.openTeamPopup) {
            ImGui::OpenPopup("##sbTeamEditPopup");
            editor.openTeamPopup = false;
        }
        if (editor.openAddColPopup) {
            ImGui::OpenPopup("##sbAddColPopup");
            editor.openAddColPopup = false;
        }
        if (editor.openFooterPopup) {
            ImGui::OpenPopup("##sbFooterPopup");
            editor.openFooterPopup = false;
        }

        ScoreboardProduct::State& state = ScoreboardProduct::state;
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        constexpr float kScreenPad = 14.0f;
        constexpr float kBottomClearance = 48.0f;
        const auto beginPopup = [&](const char* id, const float width) {
            const float workTop = viewport->WorkPos.y + kScreenPad;
            const float workBottom = viewport->WorkPos.y + viewport->WorkSize.y - kBottomClearance;
            const float workLeft = viewport->WorkPos.x + kScreenPad;
            const float workRight = viewport->WorkPos.x + viewport->WorkSize.x - kScreenPad;
            const float clampedX = std::clamp(editor.popupAnchor.x, workLeft, std::max(workLeft, workRight - width));
            const float anchorY = std::clamp(editor.popupAnchor.y, workTop, workBottom);
            const float spaceBelow = workBottom - anchorY;
            const float spaceAbove = anchorY - workTop;
            const bool openUpward = spaceBelow < 460.0f && spaceAbove > spaceBelow;
            const float maxH = std::max(180.0f, (openUpward ? spaceAbove : spaceBelow) - 8.0f);
            ImGui::SetNextWindowPos(ImVec2(clampedX, anchorY), ImGuiCond_Always, openUpward ? ImVec2(0.0f, 1.0f) : ImVec2(0.0f, 0.0f));
            ImGui::SetNextWindowSize(ImVec2(width, 0.0f));
            ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0.0f), ImVec2(width, maxH));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 10.0f));
            const bool open = ImGui::BeginPopup(id, ImGuiWindowFlags_NoScrollbar);
            ImGui::PopStyleVar();
            return open;
        };
        const auto endPopup = [] {
            UiWidgets::ScrollAffordance(0.0f, OverlayMenuTheme::Palette::Popup);
            ImGui::EndPopup();
        };

        if (beginPopup("##sbAddColPopup", 250.0f)) {
            UiWidgets::BeginSection(nullptr);
            ScoreboardProduct::StatColumnList& columns = ActiveTabColumns();
            for (StatColumnConfig& entry : columns) {
                if (entry.visible || !IsOptionalColumn(entry.id)) continue;
                Text addLabel;
                std::snprintf(addLabel.value, sizeof(addLabel.value), "+ %s", ColumnDisplayName(entry.id));
                if (UiWidgets::ActionRow(addLabel.c_str(), nullptr, UiWidgets::ButtonKind::Secondary)) {
                    entry.visible = true;
                }
            }
            if (UiWidgets::ActionRow("Reset column order", nullptr, UiWidgets::ButtonKind::Secondary)) {
                columns = ScoreboardProduct::DefaultTabColumns(ScoreboardLiveView::ActiveTab());
            }
            UiWidgets::EndSection();
            endPopup();
        }

        if (beginPopup("##sbPlayerEditPopup", 340.0f)) {
            UiWidgets::BeginSection(nullptr);
            UiWidgets::SwitchRow("Champion portraits", &state.showPortraits);
            UiWidgets::SwitchRow("Passive icon", &state.showPassiveIcon);
            UiWidgets::SwitchRow("Platform icon", &state.showPlatformIcon);
            UiWidgets::SwitchRow("Party tags and row tint", &state.showPartyBadges);
            UiWidgets::SwitchRow("Cheater badges", &state.showReportBadges);
            UiWidgets::SwitchRow("Elo under name", &state.showPlayerElo);
            UiWidgets::SwitchRow("Account level", &state.showLevel);
            UiWidgets::SwitchRow("Career win rate", &state.showWinRate);
            UiWidgets::SwitchRow("Career KDA", &state.showCareerKda);
            static constexpr const char* kMuteLabels[] = {"Hover", "Always", "Hidden"};
            int muteIdx = std::clamp(static_cast<int>(state.muteVisibility), 0, ScoreboardProduct::MuteVisibilityCount - 1);
            if (UiWidgets::SegmentedRow("inlineMuteVis", "Mute buttons", kMuteLabels, ScoreboardProduct::MuteVisibilityCount, &muteIdx)) {
                state.muteVisibility = static_cast<MuteVisibility>(muteIdx);
            }
            static constexpr const char* kSortLabels[] = {"None", "KDA", "Cred", "Dmg", "Elo"};
            int sortIdx = std::clamp(static_cast<int>(state.sortMode), 0, ScoreboardProduct::SortModeCount - 1);
            if (UiWidgets::SegmentedRow("inlineSortMode", "Sort by", kSortLabels, ScoreboardProduct::SortModeCount, &sortIdx)) {
                state.sortMode = static_cast<SortMode>(sortIdx);
            }
            ColumnShadeRow(StatColumn::Player);
            UiWidgets::EndSection();
            endPopup();
        }

        if (beginPopup("##sbColumnPopup", 340.0f)) {
            UiWidgets::BeginSection(ColumnDisplayName(editor.popupColumn));
            ColumnShadeRow(editor.popupColumn);
            UiWidgets::EndSection();
            endPopup();
        }

        if (beginPopup("##sbTeamEditPopup", 340.0f)) {
            UiWidgets::BeginSection(nullptr);
            static constexpr const char* kTeamLabels[] = {"Side rail", "Banner", "Hidden"};
            int teamIdx = std::clamp(static_cast<int>(state.teamStyle), 0, ScoreboardProduct::TeamStyleCount - 1);
            if (UiWidgets::SegmentedRow("inlineTeamStyle", "Team labels", kTeamLabels, ScoreboardProduct::TeamStyleCount, &teamIdx)) {
                state.teamStyle = static_cast<TeamStyle>(teamIdx);
            }
            UiWidgets::SwitchRow("Average Elo in rails", &state.showTeamAvgElo);
            UiWidgets::SwitchRow("Team totals", &state.showTeamTotals);
            UiWidgets::SliderRow("inlineTeamTint", "Team tint", &state.teamTint, 0.0f, 1.0f, UiWidgets::PercentText);
            if (UiWidgets::ColorRow("inlineAllyColor", "Allies color", state.colors.allyColor, false)) {
                state.themePreset = ScoreboardProduct::ThemePreset::Custom;
            }
            if (UiWidgets::ColorRow("inlineEnemyColor", "Enemies color", state.colors.enemyColor, false)) {
                state.themePreset = ScoreboardProduct::ThemePreset::Custom;
            }
            if (UiWidgets::ColorRow("inlineLocalColor", "Local highlight", state.colors.localColor, false)) {
                state.themePreset = ScoreboardProduct::ThemePreset::Custom;
            }
            UiWidgets::EndSection();
            endPopup();
        }

        if (beginPopup("##sbFooterPopup", 320.0f)) {
            UiWidgets::BeginSection(nullptr);
            UiWidgets::SwitchRow("Cauterize scale in footer", &state.showCauterize, "Shows the 0%–90% anti-healing scale in the bottom left of the footer.");
            UiWidgets::SwitchRow("Match ID in footer", &state.showMatchId);
            UiWidgets::EndSection();
            endPopup();
        }
    }

    void DrawFloatingDraggedColumn(const InlineEditorState& editor, const ImVec2& cardMin, const ImVec2& cardMax, const float rounding, const TeamView& allies, const TeamView& enemies, const TableContext& table) {
        if (editor.draggingStat < 0 || editor.dragWidth <= 1.0f) return;

        const ScoreboardProduct::State& state = ScoreboardProduct::state;
        const char* header = ColumnDisplayName(static_cast<StatColumn>(editor.draggingStat));
        const float x = editor.dragCurrentX;
        const float w = editor.dragWidth;
        const float padX = S(2.0f);
        const float rowHeight = S(RowBaseHeight());
        const float midHeight = S(kMiddleHeaderHeight);
        const ImVec2 popMin(x - padX, cardMin.y);
        const ImVec2 popMax(x + w + padX, cardMax.y);

        ImDrawList* draw = ImGui::GetWindowDrawList();
        const float shadowW = S(6.0f);
        draw->AddRectFilledMultiColor(ImVec2(popMin.x - shadowW, popMin.y), ImVec2(popMin.x, popMax.y), IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 75), IM_COL32(0, 0, 0, 75), IM_COL32(0, 0, 0, 0));
        draw->AddRectFilledMultiColor(ImVec2(popMax.x, popMin.y), ImVec2(popMax.x + shadowW, popMax.y), IM_COL32(0, 0, 0, 75), IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 75));

        draw->PushClipRect(popMin, popMax, true);
        draw->AddRectFilled(popMin, popMax, table.palette.panelBg);

        if (state.teamStyle == TeamStyle::Banner) {
            const float bannerH = S(kTeamBannerHeight);
            if (editor.allyBannerTop >= 0.0f) {
                const float y0 = editor.allyBannerTop;
                draw->AddRectFilled(ImVec2(popMin.x, y0), ImVec2(popMax.x, y0 + bannerH), WithAlpha(allies.accent, 28u));
                draw->AddLine(ImVec2(popMin.x, y0 + bannerH), ImVec2(popMax.x, y0 + bannerH), table.palette.hairline, 1.0f);
            }
            if (editor.enemyBannerTop >= 0.0f) {
                const float y0 = editor.enemyBannerTop;
                draw->AddRectFilled(ImVec2(popMin.x, y0), ImVec2(popMax.x, y0 + bannerH), WithAlpha(enemies.accent, 28u));
                draw->AddLine(ImVec2(popMin.x, y0 + bannerH), ImVec2(popMax.x, y0 + bannerH), table.palette.hairline, 1.0f);
            }
        }

        const auto drawRows = [&](const TeamView& team, const std::vector<float>& rowTops, const float totalsTop, const bool upper) {
            const std::size_t count = std::min(team.players.size(), rowTops.size());
            for (std::size_t i = 0; i < count; ++i) {
                const float top = rowTops[i];
                const bool drawHairline = i > 0 || (upper && state.teamStyle == TeamStyle::Banner);
                DrawRowBackground(*team.players[i], static_cast<int>(i), team.accent, ImVec2(popMin.x, top), ImVec2(popMax.x, top + rowHeight), RowLook{}, table.palette, drawHairline, 0.0f, ImDrawFlags_RoundCornersNone);
                DrawColumnShade(editor.draggingKind, ImVec2(popMin.x, top), ImVec2(popMax.x, top + rowHeight), 0.0f, ImDrawFlags_RoundCornersNone);
                if (editor.draggingKind == DisplayColumnKind::Player) {
                    DrawPlayerIdentityCell(*team.players[i], static_cast<int>(i), x, w, top, table, RowLook{}, false);
                } else {
                    DrawSingleCell(*team.players[i], editor.draggingKind, x, w, top + rowHeight * 0.5f, table);
                }
            }
            if (state.showTeamTotals && totalsTop >= 0.0f) {
                const float totalsHeight = S(kTeamTotalsRowHeight);
                DrawTeamTotalsBackground(team.accent, ImVec2(popMin.x, totalsTop), ImVec2(popMax.x, totalsTop + totalsHeight), TotalsAbove(upper), table.palette, false);
                DrawColumnShade(editor.draggingKind, ImVec2(popMin.x, totalsTop), ImVec2(popMax.x, totalsTop + totalsHeight), 0.0f, ImDrawFlags_RoundCornersNone);
                DrawTeamTotalsCell(ComputeTeamTotals(team, table), editor.draggingKind, x, w, totalsTop + totalsHeight * 0.5f, table);
            }
        };
        drawRows(allies, editor.allyRowTops, editor.allyTotalsTop, true);
        drawRows(enemies, editor.enemyRowTops, editor.enemyTotalsTop, false);

        if (editor.middleHeaderY > 0.0f) {
            const ImVec2 hdrMin(popMin.x, editor.middleHeaderY);
            const ImVec2 hdrMax(popMax.x, editor.middleHeaderY + midHeight);
            draw->AddRectFilled(hdrMin, hdrMax, table.palette.dividerBg);
            draw->AddRectFilled(hdrMin, hdrMax, IM_COL32(255, 255, 255, 10));
            draw->AddLine(hdrMin, ImVec2(hdrMax.x, hdrMin.y), table.palette.hairline, 1.0f);
            draw->AddLine(ImVec2(hdrMin.x, hdrMax.y), hdrMax, table.palette.hairline, 1.0f);
            if (editor.draggingKind == DisplayColumnKind::Player) {
                PutText(OverlayMenuTheme::StrongFont(), S(kHeaderFontSize), ImVec2(x + S(4.0f), editor.middleHeaderY + midHeight * 0.5f - S(kHeaderFontSize) * 0.5f), table.palette.text, header);
            } else {
                CenteredText(ImGui::GetFont(), S(kHeaderFontSize), x, w, editor.middleHeaderY + midHeight * 0.5f, table.palette.text, header);
            }
        }

        if (editor.bottomBarTop >= 0.0f) {
            draw->AddRectFilled(ImVec2(popMin.x, editor.bottomBarTop), ImVec2(popMax.x, cardMax.y), table.palette.dividerBg);
            draw->AddLine(ImVec2(popMin.x, editor.bottomBarTop), ImVec2(popMax.x, editor.bottomBarTop), table.palette.hairline, 1.0f);
        }

        draw->AddRectFilled(popMin, popMax, IM_COL32(255, 255, 255, 6));
        draw->PopClipRect();
        (void)rounding;
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    }

    Scoreboard::Snapshot CreateMockSnapshot() {
        Scoreboard::Snapshot mock;
        mock.isInGame = true;
        mock.matchSeconds = 1032;
        mock.allyScore = 2;
        mock.enemyScore = 4;
        mock.cauterizePercent = 65;
        mock.modeName = "Siege";
        mock.matchId = 1283280448;

        auto makePlayer = [](const char* id, const char* name, const char* champ, bool ally, bool local, int party, int lvl, float elo, int k, int d, int a, int cred, int obj, int dmg, long long taken, int shld, int heal, long long selfHeal, int ping, int streak, int talent, Scoreboard::HitCounts hitCounts, std::array<Scoreboard::LoadoutSlot, 5> cards, std::array<Scoreboard::LoadoutSlot, 4> items) {
            Scoreboard::PlayerEntry p;
            p.playerId = id;
            p.name = name;
            p.champion = champ;
            p.isAlly = ally;
            p.isLocal = local;
            p.partyNumber = party;
            p.level = lvl;
            p.lobby.known = true;
            p.lobby.level = lvl;
            p.lobby.rating = elo;
            p.kills = k;
            p.deaths = d;
            p.assists = a;
            p.credits = cred;
            p.objectiveTime = obj;
            p.damageDealt = dmg;
            p.damageTaken = taken;
            p.shielding = shld;
            p.healingDone = heal;
            p.selfHealing = selfHeal;
            p.selfHealingObserved = selfHeal > 0;
            p.pingMs = ping;
            p.killStreak = streak;
            p.talentId = talent;
            p.hitCounts = hitCounts;
            p.cards = cards;
            p.items = items;
            return p;
        };

        mock.players.push_back(makePlayer("101", "Player 1", "Evie", true, true, 1, 412, 112.0f, 17, 10, 10, 4085, 40, 115658, 62400, 0, 0, 11200, 38, 6, 16371, {102, 49, 0}, {{{11416, 5}, {11886, 4}, {12220, 3}, {14770, 2}, {12852, 1}}}, {{{11723, 3}, {11826, 2}, {11683, 1}, {0, 0}}}));
        mock.players.push_back(makePlayer("102", "Player 3", "Ash", true, false, 1, 287, 95.0f, 11, 12, 10, 4115, 193, 69559, 128400, 63072, 0, 0, 44, 0, 18388, {222, 135, 0}, {{{18336, 5}, {18340, 4}, {18345, 3}, {18350, 2}, {18380, 1}}}, {{{11683, 3}, {11646, 2}, {0, 0}, {0, 0}}}));
        mock.players.push_back(makePlayer("103", "Player 4", "Ying", true, false, 0, 194, 78.0f, 3, 13, 25, 3827, 94, 52340, 49100, 0, 77215, 14800, 52, 0, 16367, {619, 180, 0}, {{{13385, 5}, {13387, 4}, {13388, 3}, {13392, 2}, {15069, 1}}}, {{{11723, 3}, {11646, 2}, {11826, 1}, {0, 0}}}));
        mock.players.push_back(makePlayer("104", "Player 2", "Drogoz", true, false, 0, 320, 101.0f, 9, 13, 11, 3570, 21, 76222, 58200, 0, 0, 0, 68, 0, 16364, {154, 52, 0}, {{{14065, 5}, {14079, 4}, {14090, 3}, {14096, 2}, {14100, 1}}}, {{{11723, 2}, {11826, 2}, {0, 0}, {0, 0}}}));
        mock.players.push_back(makePlayer("105", "Player 5", "Pip", true, false, 0, 158, 72.0f, 4, 10, 13, 3009, 20, 65365, 44900, 0, 34120, 9600, 81, 0, 16376, {171, 84, 0}, {{{11302, 5}, {12008, 3}, {12653, 3}, {13377, 2}, {14630, 2}}}, {{{11723, 2}, {11683, 1}, {0, 0}, {0, 0}}}));

        mock.players.push_back(makePlayer("201", "Player 7", "Fernando", false, false, 2, 504, 108.0f, 11, 8, 19, 5115, 53, 81873, 152300, 189504, 0, 8400, 41, 0, 16380, {976, 634, 0}, {{{11317, 5}, {11593, 4}, {11630, 4}, {12526, 1}, {12809, 1}}}, {{{11723, 3}, {11683, 3}, {11646, 2}, {11826, 1}}}));
        mock.players.push_back(makePlayer("202", "Player 8", "Grover", false, false, 0, 389, 99.0f, 6, 4, 32, 4823, 163, 38491, 46800, 0, 174312, 22400, 35, 5, 16389, {239, 67, 0}, {{{11561, 5}, {12282, 4}, {12334, 3}, {12954, 2}, {14193, 1}}}, {{{11723, 3}, {11646, 2}, {11826, 2}, {0, 0}}}));
        mock.players.push_back(makePlayer("203", "Player 6", "Androxus", false, false, 2, 621, 118.0f, 20, 9, 13, 4149, 53, 82002, 61000, 0, 0, 0, 49, 7, 16368, {217, 106, 8}, {{{11928, 5}, {13290, 4}, {13293, 3}, {13316, 2}, {0, 0}}}, {{{11826, 3}, {11683, 2}, {11723, 1}, {0, 0}}}));
        mock.players.push_back(makePlayer("204", "Player 9", "Skye", false, false, 0, 275, 86.0f, 16, 16, 15, 3720, 48, 78898, 54200, 0, 0, 0, 74, 0, 16374, {360, 144, 13}, {{{11422, 5}, {11978, 4}, {12693, 3}, {13148, 2}, {13236, 1}}}, {{{11723, 2}, {11826, 2}, {11683, 1}, {0, 0}}}));
        mock.players.push_back(makePlayer("205", "Player 10", "Cassie", false, false, 0, 210, 81.0f, 11, 7, 24, 3809, 63, 62977, 48900, 0, 0, 0, 126, 0, 16382, {175, 63, 0}, {{{11335, 5}, {12213, 4}, {12342, 3}, {12517, 2}, {12716, 1}}}, {{{11826, 2}, {11683, 2}, {0, 0}, {0, 0}}}));

        return mock;
    }

    InlineEditorState g_editor;
} // namespace

namespace ScoreboardLiveView {
    int ActiveTab() {
        const int count = static_cast<int>(ScoreboardProduct::state.tabs.size());
        const int index = g_activeTab.load(std::memory_order_relaxed) % count;
        return index < 0 ? index + count : index;
    }

    void SetActiveTab(const int index) {
        g_activeTab.store(index, std::memory_order_release);
    }

    // Only bumps the counter, which ActiveTab wraps, so it never reads the tab
    // list.
    void NextTab() {
        g_activeTab.fetch_add(1, std::memory_order_acq_rel);
    }

    const Scoreboard::Snapshot& MockSnapshot() {
        static const Scoreboard::Snapshot mock = CreateMockSnapshot();
        return mock;
    }

    Fit FitToDisplay(const ImVec2& display, const Scoreboard::Snapshot& snapshot) {
        const ScoreboardProduct::State& state = ScoreboardProduct::state;
        const std::vector<Scoreboard::PlayerEntry> practice = PracticeRoster(snapshot);
        const int rows = static_cast<int>(ShownPlayers(snapshot, practice).size());
        const float naturalW = NaturalWidth();
        const float availableW = std::max(1.0f, display.x - kSideMargin * 2.0f);

        float scale = 1.0f;
        if (state.scaleMode == ScaleMode::Custom) {
            scale = std::clamp(state.customScale, ScoreboardProduct::MinimumScale, ScoreboardProduct::MaximumScale);
            scale = std::min(scale, availableW / naturalW);
        } else {
            const float margin = std::max(kMinimumMargin, std::round(display.y * kMarginShare));
            const float heightScale = (display.y - margin * 2.0f) / NaturalHeightFor(std::max(kMinimumRows, rows), snapshot);
            scale = std::clamp(std::min(heightScale, availableW / naturalW), ScoreboardProduct::MinimumScale, ScoreboardProduct::MaximumScale);
        }
        return {scale, std::min(naturalW * scale, availableW)};
    }

    Fit FitToWidth(const float maxWidth, const float maxScale) {
        const float naturalW = NaturalWidth();
        const float clampedWidth = std::max(280.0f, maxWidth);
        const float scale = std::clamp(clampedWidth / naturalW, 0.35f, maxScale);
        return {scale, std::min(naturalW * scale, clampedWidth)};
    }

    bool IsDraggingColumn() {
        return g_editor.draggingStat >= 0;
    }

    void Draw(const Scoreboard::Snapshot& snapshot, const Selection& selection, const float width, const float scale, const bool allowProfileClick, const bool editMode, const History* history) {
        g_scale = scale;
        if (editMode) {
            g_editor.allyRowTops.clear();
            g_editor.enemyRowTops.clear();
            g_editor.allyBannerTop = -1.0f;
            g_editor.enemyBannerTop = -1.0f;
            g_editor.allyTotalsTop = -1.0f;
            g_editor.enemyTotalsTop = -1.0f;
            g_editor.bottomBarTop = -1.0f;
            const float decay = OverlayMenuTheme::ReduceMotion() ? 0.0f : std::exp(-ImGui::GetIO().DeltaTime * 20.0f);
            const auto settle = [decay](const std::span<float> offsets) {
                for (float& offset : offsets) {
                    offset *= decay;
                    if (std::abs(offset) < 0.4f) offset = 0.0f;
                }
            };
            settle(g_editor.slideOffsets);
            settle(g_editor.totalsSlide);
            settle(g_editor.rowsSlide);
        }
        const ScoreboardProduct::State& state = ScoreboardProduct::state;
        const ScoreboardTheme::ResolvedPalette palette = ScoreboardTheme::ResolvePalette(state);
        // A past match's players are not the lobby's; the lobby's profiles say
        // nothing about them.
        const std::shared_ptr<const PlayerProfileClient::RosterSnapshot> roster = history ? nullptr : PlayerProfileClient::GetRosterSnapshot();
        const std::vector<Scoreboard::PlayerEntry> practice = PracticeRoster(snapshot);
        const std::span<const Scoreboard::PlayerEntry> players = ShownPlayers(snapshot, practice);
        const bool isMock = &snapshot == &MockSnapshot();

        TeamView allies{"ALLIES", "##allyTable", palette.ally, {}};
        TeamView enemies{"ENEMIES", "##enemyTable", palette.enemy, {}};
        for (const Scoreboard::PlayerEntry& player : players) {
            TeamView& team = player.isAlly ? allies : enemies;
            team.players.push_back(&player);
            if (player.lobby.HasRating()) {
                team.ratingSum += player.lobby.rating;
                ++team.rated;
            }
        }
        SortPlayers(allies.players, state.sortMode);
        SortPlayers(enemies.players, state.sortMode);
        while (allies.players.size() < kTeamSize)
            allies.players.push_back(&kBlankAlly);
        while (enemies.players.size() < kTeamSize)
            enemies.players.push_back(&kBlankEnemy);
        if (history) {
            if (history->resultKnown) {
                allies.label = history->won ? "WON" : "LOST";
                enemies.label = history->won ? "LOST" : "WON";
            }
            allies.score = snapshot.allyScore;
            enemies.score = snapshot.enemyScore;
        }

        // A history draws the first tab.
        const int tab = history ? 0 : ActiveTab();
        std::vector<DisplayColumn> activeColumns = ShownColumns(state.tabs[tab].columns);
        // Columns a history does not keep; the rest fill the card, so it keeps its
        // width.
        if (history) {
            std::erase_if(activeColumns, [](const DisplayColumn& column) {
                return column.kind == DisplayColumnKind::Talent || column.kind == DisplayColumnKind::Elo || column.kind == DisplayColumnKind::Rank || column.kind == DisplayColumnKind::Credits || column.kind == DisplayColumnKind::Objective || column.kind == DisplayColumnKind::Ping || column.kind == DisplayColumnKind::HitRate || column.kind == DisplayColumnKind::HeadshotRate || IsSlotColumn(column.kind);
            });
        }
        FitColumns(activeColumns, width / scale, !history);
        const bool hasPing = std::any_of(activeColumns.begin(), activeColumns.end(), [](const DisplayColumn& column) { return column.kind == DisplayColumnKind::Ping; });
        const DisplayColumnKind muteColumn = hasPing ? DisplayColumnKind::Ping : activeColumns.back().kind;
        const TableContext table{activeColumns, BestOf(players), selection.playerId, roster.get(), isMock, palette, allowProfileClick && !editMode, editMode, editMode ? &g_editor : nullptr, history, muteColumn};

        ImGui::PushFont(nullptr, S(kBodyFontSize));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(S(kCellPaddingX), 0.0f));
        ImGui::PushStyleColor(ImGuiCol_Header, IM_COL32(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, IM_COL32(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_HeaderActive, IM_COL32(0, 0, 0, 0));

        const ImVec2 cardMin = ImGui::GetCursorScreenPos();
        const float rounding = S(state.cornerRounding);
        ImDrawList* draw = ImGui::GetWindowDrawList();

        const int teamCount = (!allies.players.empty() ? 1 : 0) + (!enemies.players.empty() ? 1 : 0);
        float cardHeight = RowBaseHeight() * static_cast<float>(allies.players.size() + enemies.players.size()) + kMiddleHeaderHeight + kBottomBarHeight;
        if (state.teamStyle == TeamStyle::Banner) cardHeight += kTeamBannerHeight * static_cast<float>(teamCount);
        if (state.showTeamTotals) cardHeight += kTeamTotalsRowHeight * static_cast<float>(teamCount);
        const ImVec2 cardMax(cardMin.x + width, cardMin.y + S(cardHeight));
        draw->AddRectFilled(cardMin, cardMax, palette.panelBg, rounding);

        // Each team's rows, below its banner and right of its rail, for a history's
        // message.
        const float bannerHeight = state.teamStyle == TeamStyle::Banner ? S(kTeamBannerHeight) : 0.0f;
        const float rowsLeft = cardMin.x + (state.teamStyle == TeamStyle::SideRail ? S(kTeamRailWidth) : 0.0f);
        float allyTop = 0.0f;
        float allyBottom = 0.0f;
        float enemyTop = 0.0f;
        float enemyBottom = 0.0f;
        if (!allies.players.empty()) {
            allyTop = ImGui::GetCursorScreenPos().y + bannerHeight;
            DrawTeam(allies, true, true, false, rounding, width, table);
            allyBottom = ImGui::GetCursorScreenPos().y;
        }
        DrawMiddleHeaderBar(width, rounding, allies.players.empty(), table, roster.get());
        if (!enemies.players.empty()) {
            enemyTop = ImGui::GetCursorScreenPos().y + bannerHeight;
            DrawTeam(enemies, false, false, false, rounding, width, table);
            enemyBottom = ImGui::GetCursorScreenPos().y;
        }
        DrawBottomBar(width, rounding, snapshot, table);
        if (history && history->placeholder) {
            DrawHistoryTeamMessage(*history, true, rowsLeft, cardMin.x + width, allyTop, allyBottom, palette);
            DrawHistoryTeamMessage(*history, false, rowsLeft, cardMin.x + width, enemyTop, enemyBottom, palette);
        }

        draw->AddRect(cardMin, cardMax, palette.border, rounding, 0, 1.0f);

        if (editMode && g_editor.draggingStat >= 0) {
            DrawFloatingDraggedColumn(g_editor, cardMin, cardMax, rounding, allies, enemies, table);
        }

        ImGui::PopStyleColor(3);
        ImGui::PopStyleVar(2);
        ImGui::PopFont();
    }

    void DrawEditorPopups() {
        RenderInlineEditorPopups(g_editor);
    }
} // namespace ScoreboardLiveView
