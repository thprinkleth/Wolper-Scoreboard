#include "ScoreboardLegacyProfileView.h"

#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "ext/imgui/imgui.h"
#include "src/Features/ScoreboardDataStore.h"
#include "src/Features/ScoreboardFormat.h"
#include "src/Features/ScoreboardLegacyWidgets.h"
#include "src/Features/ScoreboardTheme.h"
#include "src/Features/ScoreboardWidgets.h"
#include "src/Overlay/Audience.h"
#include "src/Overlay/OverlayMenuTheme.h"
#include "src/Overlay/UiColor.h"
#include "src/Overlay/UiWidgets.h"
#include "src/State/StreamerMode.h"

namespace {
    using namespace ScoreboardLegacyWidgets;
    using PlayerProfileClient::FetchState;
    using PlayerProfileClient::Match;
    using PlayerProfileClient::MatchDetail;
    using PlayerProfileClient::MatchDetailState;
    using PlayerProfileClient::MatchPlayer;
    using PlayerProfileClient::Profile;
    using PlayerProfileClient::Snapshot;
    using ScoreboardFormat::Text;
    using ScoreboardWidgets::ChampionPortrait;
    using ScoreboardWidgets::CopyOnClick;
    using UiColor::WithAlpha;

    constexpr float kHistoryPortraitSize = 24.0f;
    constexpr float kHistoryVerticalPad = 3.5f;
    constexpr float kHistoryRowHeight = kHistoryPortraitSize + kHistoryVerticalPad * 2.0f;
    // An empty table row is never lower than its padding.
    constexpr float kHistoryRowSpacing = kHistoryVerticalPad * 2.0f;
    constexpr float kHistoryRowPitch = kHistoryRowHeight + kHistoryRowSpacing;

    void DrawError(const char* headline, const std::string& detail, const char* retryLabel, void (*retry)()) {
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(ScoreboardTheme::Loss), "%s", headline);
        ImGui::TextWrapped("%s", detail.c_str());
        if (UiWidgets::Button(retryLabel)) retry();
    }

    void WrappedNote(const char* text) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("%s", text);
        ImGui::PopTextWrapPos();
    }

    void SectionLabel(const char* title) {
        ImGui::Dummy(ImVec2(0.0f, 7.0f));
        ImGui::TextColored(ScoreboardTheme::MutedText, "%s", title);
        ImGui::Dummy(ImVec2(0.0f, 2.0f));
    }

    void WinRateMetric(const char* label, const int wins, const int losses) {
        Text value;
        std::snprintf(value.value, sizeof(value.value), "%s / %s  (%s)", ScoreboardFormat::Thousands(wins).c_str(), ScoreboardFormat::Thousands(losses).c_str(), ScoreboardFormat::WinRate(wins, losses).c_str());
        MetricBubble(label, value.c_str(), ScoreboardTheme::WinRate(wins, losses));
    }

    void KdaMetric(const Profile& profile) {
        Text value;
        std::snprintf(value.value, sizeof(value.value), "%s / %s / %s (%.2f)", ScoreboardFormat::Thousands(profile.kills).c_str(), ScoreboardFormat::Thousands(profile.deaths).c_str(), ScoreboardFormat::Thousands(profile.assists).c_str(), ScoreboardFormat::KdaRatio(profile.kills, profile.deaths, profile.assists));
        MetricBubble("KDA", value.c_str(), ScoreboardTheme::Neutral);
    }

    const char* OrDash(const std::string& value) {
        return value.empty() ? "--" : value.c_str();
    }

    void DrawProfileFacts(const Profile& profile) {
        constexpr float gap = 8.0f;
        const float bubbleWidth = std::max(1.0f, (ImGui::GetContentRegionAvail().x - gap) * 0.5f);
        Text hours;
        std::snprintf(hours.value, sizeof(hours.value), "%d h", profile.hoursPlayed);

        // Half a narrow panel is too small for the longest label, so there each fact takes a whole row,
        // set closer so that all of them still fit the panel's height.
        constexpr const char* hoursLabel = "HOURS PLAYED";
        const bool narrow = ImGui::CalcTextSize(hoursLabel).x + 21.0f > bubbleWidth;
        if (narrow) {
            ImGui::PushStyleVarY(ImGuiStyleVar_ItemSpacing, 5.0f);
            MetricBubble("REGION", OrDash(profile.region), ScoreboardTheme::Region);
            MetricBubble("PLATFORM", OrDash(profile.platform), ScoreboardTheme::Platform);
            MetricBubble("CREATED", OrDash(profile.createdDate), ScoreboardTheme::Neutral);
            MetricBubble(hoursLabel, hours.c_str(), ScoreboardTheme::Neutral);
        } else {
            Bubble("REGION", OrDash(profile.region), bubbleWidth, ScoreboardTheme::Region);
            ImGui::SameLine(0.0f, gap);
            Bubble("PLATFORM", OrDash(profile.platform), bubbleWidth, ScoreboardTheme::Platform);
            Bubble("CREATED", OrDash(profile.createdDate), bubbleWidth, ScoreboardTheme::Neutral);
            ImGui::SameLine(0.0f, gap);
            Bubble(hoursLabel, hours.c_str(), bubbleWidth, ScoreboardTheme::Neutral);
        }

        SectionLabel("OVERALL");
        WinRateMetric("WIN RATE", profile.wins, profile.losses);
        if (profile.kills >= 0 && profile.deaths >= 0 && profile.assists >= 0) KdaMetric(profile);

        SectionLabel("RANKED");
        const ScoreboardTheme::Rank rank = ScoreboardTheme::RankFor(profile.rankTier);
        const std::string rankLabel = rank.name + " (" + std::to_string(std::max(0, profile.rankPoints)) + " TP)";
        MetricBubble("RANK", rankLabel.c_str(), rank.color);
        if (profile.hasRankRecord) WinRateMetric("WIN RATE", profile.rankWins, profile.rankLosses);
        if (narrow) ImGui::PopStyleVar();
    }

    // Where the level badge leaves room for the name and the id.
    struct BadgeLayout {
        float nameClipMaxX = 0.0f;
        float idClipMaxX = 0.0f;
    };

    // The live scoreboard's entry for the player, kept alive with its snapshot.
    struct LivePlayer {
        std::shared_ptr<const Scoreboard::Snapshot> snapshot;
        const Scoreboard::PlayerEntry* player = nullptr;
    };

    LivePlayer FindLivePlayer(const std::string& playerId) {
        LivePlayer live{Scoreboard::DataStore::Get().GetSnapshot()};
        if (playerId.empty()) return live;
        for (const Scoreboard::PlayerEntry& player : live.snapshot->players) {
            if (player.playerId == playerId) live.player = &player;
        }
        return live;
    }

    // Beside the name, or below the id when the name already fills the header.
    BadgeLayout DrawLevelBadge(const int levelValue, const ImVec2& minimum, const ImVec2& maximum, const ImVec2& namePosition, const float nameWidth, const float buttonsLeftX, const float defaultNameClipMaxX, const float defaultIdClipMaxX) {
        BadgeLayout layout{defaultNameClipMaxX, defaultIdClipMaxX};
        if (levelValue <= 0) return layout;

        Text level;
        std::snprintf(level.value, sizeof(level.value), "LVL %d", levelValue);
        const ImVec2 textSize = ImGui::CalcTextSize(level.c_str());
        constexpr float badgeHeight = 21.0f;
        const float badgeWidth = textSize.x + 14.0f;
        const float maximumInlineX = buttonsLeftX - badgeWidth - 8.0f;
        const bool fitsBesideName = maximumInlineX >= namePosition.x + 48.0f;
        const float badgeX = fitsBesideName ? std::min(namePosition.x + nameWidth + 9.0f, maximumInlineX) : maximum.x - badgeWidth - 10.0f;
        const float badgeY = fitsBesideName ? minimum.y + 11.0f : minimum.y + 40.0f;

        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImVec2 badgeMin(badgeX, badgeY);
        const ImVec2 badgeMax(badgeMin.x + badgeWidth, badgeMin.y + badgeHeight);
        draw->AddRectFilled(badgeMin, badgeMax, WithAlpha(ScoreboardTheme::Ally, 34), 10.5f);
        draw->AddRect(badgeMin, badgeMax, WithAlpha(ScoreboardTheme::Ally, 100), 10.5f);
        draw->AddText(ImVec2(badgeMin.x + 7.0f, badgeMin.y + (badgeHeight - textSize.y) * 0.5f), ScoreboardTheme::Region, level.c_str());

        (fitsBesideName ? layout.nameClipMaxX : layout.idClipMaxX) = badgeX - 7.0f;
        return layout;
    }

    void DrawBackButton(const ImVec2& position, const float width, const float height) {
        ImGui::SetCursorScreenPos(position);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.12f, 0.14f, 0.18f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.18f, 0.22f, 0.29f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.22f, 0.28f, 0.37f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8.0f);
        if (UiWidgets::Button("BACK##playerProfile", ImVec2(width, height))) PlayerProfileClient::ClearSelection();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(3);
    }

    void DrawIdentityHeader(const Snapshot& snapshot) {
        const std::string& name = snapshot.hasProfile ? snapshot.profile.name : snapshot.playerName;
        const std::string& playerId = snapshot.hasProfile ? snapshot.profile.id : snapshot.playerId;
        const StreamerMode::Names names = name.empty() ? StreamerMode::Names{"PLAYER PROFILE", "PLAYER PROFILE"} : StreamerMode::NamesOf(name);

        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImVec2 minimum = ImGui::GetCursorScreenPos();
        const float width = ImGui::GetContentRegionAvail().x;
        constexpr float height = 92.0f;
        constexpr float padding = 12.0f;
        const ImVec2 maximum(minimum.x + width, minimum.y + height);
        draw->AddRectFilled(minimum, maximum, IM_COL32(255, 255, 255, 10), 10.0f);
        draw->AddRect(minimum, maximum, ScoreboardTheme::BubbleBorder, 10.0f, 0, 1.0f);

        constexpr float backWidth = 58.0f;
        constexpr float buttonHeight = 26.0f;
        const ImVec2 backPosition(maximum.x - backWidth - 10.0f, minimum.y + 9.0f);

        ImFont* font = ImGui::GetFont();
        constexpr float nameFontSize = 20.0f;
        const ImVec2 namePosition(minimum.x + padding, minimum.y + 8.0f);
        const float nameWidth = Audience::NameWidth(names, [&](const char* text) { return font->CalcTextSizeA(nameFontSize, FLT_MAX, 0.0f, text).x; });
        // The game caps other players' level at 999 while the profile can know more.
        const LivePlayer live = FindLivePlayer(playerId);
        const int level = std::max(snapshot.hasProfile ? snapshot.profile.level : 0, live.player ? live.player->level : 0);
        const BadgeLayout badge = DrawLevelBadge(level, minimum, maximum, namePosition, nameWidth, backPosition.x, backPosition.x - 8.0f, maximum.x - padding);

        const ImVec4 nameClip(namePosition.x, namePosition.y, badge.nameClipMaxX, namePosition.y + nameFontSize + 2.0f);
        Audience::DrawName(draw, names, [&](const char* text) { draw->AddText(font, nameFontSize, namePosition, ImGui::GetColorU32(ScoreboardTheme::TitleText), text, nullptr, 0.0f, &nameClip); });

        const std::string noId = "ID --";
        const std::string wholeId = playerId.empty() ? noId : "ID " + playerId;
        const StreamerMode::Names ids{StreamerMode::HidesFromPlayer() ? noId : wholeId, StreamerMode::Enabled() ? noId : wholeId};
        const ImVec4 idClip(minimum.x + padding, minimum.y + 41.0f, badge.idClipMaxX, minimum.y + 59.0f);
        const ImVec2 idPosition(minimum.x + padding, minimum.y + 43.0f);
        Audience::DrawName(draw, ids, [&](const char* text) { draw->AddText(font, ImGui::GetFontSize(), idPosition, ScoreboardTheme::Muted(), text, nullptr, 0.0f, &idClip); });

        const float idWidth = font->CalcTextSizeA(ImGui::GetFontSize(), FLT_MAX, 0.0f, ids.player.c_str()).x;
        CopyOnClick("##copyName", namePosition, ImVec2(std::min(namePosition.x + nameWidth, nameClip.z), nameClip.w), namePosition.y + nameFontSize, ImGui::GetColorU32(ScoreboardTheme::TitleText), name);
        CopyOnClick("##copyId", idPosition, ImVec2(std::min(idPosition.x + idWidth, idClip.z), idClip.w), idPosition.y + ImGui::GetFontSize(), ScoreboardTheme::Muted(), playerId);

        // The draft lobby's matchmaking rating sits in the bottom-right corner.
        float updatedClipMaxX = maximum.x - padding;
        if (live.player && live.player->lobby.HasRating()) {
            Text rating;
            std::snprintf(rating.value, sizeof(rating.value), "RATING %.1f \xC2\xB1 %.1f", live.player->lobby.rating, live.player->lobby.ratingVariance);
            const float ratingWidth = font->CalcTextSizeA(ImGui::GetFontSize(), FLT_MAX, 0.0f, rating.c_str()).x;
            const ImVec2 ratingPosition(maximum.x - padding - ratingWidth, minimum.y + 64.0f);
            draw->AddText(font, ImGui::GetFontSize(), ratingPosition, ScoreboardTheme::Damage, rating.c_str());
            updatedClipMaxX = ratingPosition.x - 10.0f;
        }
        std::string updated = "Updating...";
        if (!snapshot.updating) {
            updated = "Last updated: " + (snapshot.hasProfile && !snapshot.profile.lastUpdated.empty() ? ScoreboardFormat::RelativeTime(snapshot.profile.lastUpdated) : "--");
            if (!snapshot.updateError.empty()) updated += " (update failed)";
        }
        const ImVec4 updatedClip(minimum.x + padding, minimum.y + 61.0f, updatedClipMaxX, maximum.y - 6.0f);
        draw->AddText(font, ImGui::GetFontSize(), ImVec2(minimum.x + padding, minimum.y + 64.0f), ScoreboardTheme::Muted(), updated.c_str(), nullptr, 0.0f, &updatedClip);
        if (!snapshot.updateError.empty() && ImGui::IsMouseHoveringRect(ImVec2(updatedClip.x, updatedClip.y), ImVec2(updatedClip.z, updatedClip.w))) {
            UiWidgets::Tooltip(snapshot.updateError.c_str());
        }

        DrawBackButton(backPosition, backWidth, buttonHeight);
        ImGui::SetCursorScreenPos(minimum);
        ImGui::Dummy(ImVec2(width, height));
    }

    bool DrawHistoryRow(const Match& match, const bool selected, const int rowIndex) {
        ImGui::TableNextRow(ImGuiTableRowFlags_None, kHistoryRowHeight);
        const ImU32 accent = match.won ? ScoreboardTheme::Win : ScoreboardTheme::Loss;
        ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, WithAlpha(accent, 20));

        ImGui::TableNextColumn();
        const ImVec2 rowStart = ImGui::GetCursorScreenPos();
        ImGui::PushID(rowIndex);
        const bool clicked = ImGui::Selectable("##matchDetail", selected, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap, ImVec2(0.0f, kHistoryPortraitSize));
        const bool hovered = ImGui::IsItemHovered();
        ImGui::PopID();
        if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

        ChampionPortrait(match.champion, rowStart, kHistoryPortraitSize, WithAlpha(accent, 140));

        Text score;
        if (match.hasScore) {
            std::snprintf(score.value, sizeof(score.value), "%d-%d", match.score, match.opponentScore);
        } else {
            std::snprintf(score.value, sizeof(score.value), "...");
        }
        NumberCell(accent, score.c_str(), kHistoryPortraitSize);
        KdaCell(match.kills, match.deaths, match.assists, kHistoryPortraitSize);
        NumberCell(ScoreboardTheme::Damage, ScoreboardFormat::Compact(match.damage).c_str(), kHistoryPortraitSize);
        NumberCell(ScoreboardTheme::Neutral, ScoreboardFormat::Duration(match.durationSeconds).c_str(), kHistoryPortraitSize);
        if (hovered) {
            // With the columns a narrow panel has no room for.
            std::string details = match.date;
            const auto addHidden = [&details](const int column, const char* label, const char* value) {
                if (ImGui::TableGetColumnFlags(column) & ImGuiTableColumnFlags_IsEnabled) return;
                if (!details.empty()) details += '\n';
                details += std::string(label) + ' ' + value;
            };
            Text kda;
            std::snprintf(kda.value, sizeof(kda.value), "%d / %d / %d", match.kills, match.deaths, match.assists);
            addHidden(2, "K/D/A", kda.c_str());
            addHidden(3, "Damage", ScoreboardFormat::Compact(match.damage).c_str());
            addHidden(4, "Time", ScoreboardFormat::Duration(match.durationSeconds).c_str());
            UiWidgets::Tooltip(details.c_str());
        }

        ImGui::TableNextRow(ImGuiTableRowFlags_None, kHistoryRowSpacing);
        return clicked;
    }

    void DrawHistoryHeading(const Snapshot& snapshot) {
        ImGui::TextColored(ScoreboardTheme::TitleText, "RECENT MATCHES");
        const auto besideIfItFits = [](const ImVec4& color, const char* text) {
            ImGui::SameLine();
            if (ImGui::CalcTextSize(text).x > ImGui::GetContentRegionAvail().x) ImGui::NewLine();
            ImGui::TextColored(color, "%s", text);
        };
        if (snapshot.state == FetchState::LoadingProfile) {
            besideIfItFits(ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled), "Loading matches...");
        } else if (snapshot.state == FetchState::Ready && !snapshot.matches.empty()) {
            const int wins = static_cast<int>(std::count_if(snapshot.matches.begin(), snapshot.matches.end(), [](const Match& match) { return match.won; }));
            const int losses = static_cast<int>(snapshot.matches.size()) - wins;
            Text record;
            std::snprintf(record.value, sizeof(record.value), "%d W / %d L  (%s)", wins, losses, ScoreboardFormat::WinRate(wins, losses).c_str());
            besideIfItFits(ImGui::ColorConvertU32ToFloat4(ScoreboardTheme::WinRate(wins, losses)), record.c_str());
        }
        Attribution();
        ImGui::Spacing();
    }

    // An account shared with a cheater, and how often the player queued with one, as text-sized marks on the line.
    void DrawCheaterContactMarks(const MatchPlayer& player) {
        const float size = ImGui::GetTextLineHeight() - 2.0f;
        const auto nextMark = [size] {
            ImGui::SameLine(0.0f, 7.0f);
            const ImVec2 position = ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2(size, size + 2.0f));
            return ImVec2(position.x, position.y + 1.0f);
        };
        if (player.shared) {
            const ImVec2 minimum = nextMark();
            ScoreboardWidgets::SharedAccountIcon(minimum, size, ScoreboardTheme::SharedAccount);
            ScoreboardWidgets::SharedAccountTooltip(minimum, ImVec2(minimum.x + size, minimum.y + size));
        }
        if (player.queuedWithCheaters > 0) {
            const ImVec2 minimum = nextMark();
            ScoreboardWidgets::QueuedWithCheatersIcon(minimum, size, ScoreboardTheme::QueuedWithCheaters);
            ScoreboardWidgets::QueuedWithCheatersTooltip(minimum, ImVec2(minimum.x + size, minimum.y + size), player.queuedWithCheaters, player.marks.get());
        }
    }

    void DrawMatchPlayerRow(const MatchPlayer& player, const std::string& trackedPlayerId, const int rowIndex) {
        ImGui::TableNextRow(ImGuiTableRowFlags_None, kHistoryRowHeight);
        const bool isTracked = !trackedPlayerId.empty() && player.id == trackedPlayerId;
        if (player.party > 0) {
            ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, WithAlpha(ScoreboardTheme::Party(player.party), 40));
        } else if (rowIndex & 1) {
            ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, ScoreboardTheme::StripeFill);
        }
        if (isTracked) ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, WithAlpha(ScoreboardTheme::Ally, 54));

        ImGui::TableNextColumn();
        const ImVec2 rowStart = ImGui::GetCursorScreenPos();
        ChampionPortrait(player.champion, rowStart, kHistoryPortraitSize, WithAlpha(player.won ? ScoreboardTheme::Win : ScoreboardTheme::Loss, 110));

        // The game hides private profiles from its matches until their own history names them.
        const bool unnamed = player.name.empty();
        ImGui::SetCursorScreenPos(ImVec2(rowStart.x + kHistoryPortraitSize + 8.0f, rowStart.y + (kHistoryPortraitSize - ImGui::GetTextLineHeight()) * 0.5f));
        ImGui::PushStyleColor(ImGuiCol_Text, isTracked ? ScoreboardTheme::LocalNameText : (unnamed ? ScoreboardTheme::MutedText : ScoreboardTheme::NameText));
        Audience::NameText(unnamed ? StreamerMode::Names{"Private profile", "Private profile"} : StreamerMode::NamesOf(player.name));
        ImGui::PopStyleColor();
        if (player.party > 0) {
            ImGui::SameLine(0.0f, 7.0f);
            ImGui::PushStyleColor(ImGuiCol_Text, ScoreboardTheme::Party(player.party));
            ImGui::Text("[P%d]", player.party);
            ImGui::PopStyleColor();
        }
        if (player.cheater) {
            ImGui::SameLine(0.0f, 7.0f);
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(ScoreboardTheme::Loss), "[CHEATER]");
            ScoreboardWidgets::CheaterTooltip(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), player.marks.get());
        } else {
            DrawCheaterContactMarks(player);
        }
        if (isTracked) {
            ImGui::SameLine(0.0f, 7.0f);
            ImGui::TextColored(ScoreboardTheme::LocalNameText, "[VIEWED PLAYER]");
        }

        KdaCell(player.kills, player.deaths, player.assists, kHistoryPortraitSize);
        NumberCell(ScoreboardTheme::Damage, ScoreboardFormat::Compact(player.damage).c_str(), kHistoryPortraitSize);
        NumberCell(ScoreboardTheme::Healing, ScoreboardFormat::Compact(player.healing).c_str(), kHistoryPortraitSize);
        NumberCell(ScoreboardTheme::Shielding, ScoreboardFormat::Compact(player.shielding).c_str(), kHistoryPortraitSize);
    }

    struct MatchTotals {
        int kills = 0;
        int deaths = 0;
        int assists = 0;
        long long damage = 0;
        long long healing = 0;
        long long shielding = 0;
    };

    MatchTotals TeamTotalsOf(const MatchDetail& detail, const int taskForce) {
        MatchTotals totals;
        for (const MatchPlayer& player : detail.players) {
            if (player.taskForce != taskForce) continue;
            totals.kills += player.kills;
            totals.deaths += player.deaths;
            totals.assists += player.assists;
            totals.damage += player.damage;
            totals.healing += player.healing;
            totals.shielding += player.shielding;
        }
        return totals;
    }

    void DrawMatchTeam(const MatchDetail& detail, const int taskForce, const bool winners, const std::string& trackedPlayerId, const float width) {
        const ImU32 accent = winners ? ScoreboardTheme::Win : ScoreboardTheme::Loss;
        const MatchTotals totals = TeamTotalsOf(detail, taskForce);
        Text label;
        Text summary;
        const char* side = winners ? "WINNERS" : "LOSERS";
        if (detail.hasScore) {
            std::snprintf(label.value, sizeof(label.value), "%s  %d", side, taskForce == 1 ? detail.team1Score : detail.team2Score);
        } else {
            std::snprintf(label.value, sizeof(label.value), "%s", side);
        }
        std::snprintf(summary.value, sizeof(summary.value), "K/D/A %d/%d/%d   DMG %s   HEAL %s   SHLD %s", totals.kills, totals.deaths, totals.assists, ScoreboardFormat::Compact(totals.damage).c_str(), ScoreboardFormat::Compact(totals.healing).c_str(), ScoreboardFormat::Compact(totals.shielding).c_str());
        TeamBanner(label.c_str(), summary.c_str(), accent, ImGui::ColorConvertU32ToFloat4(accent), width, 32.0f);

        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(10.0f, kHistoryVerticalPad));
        constexpr ImGuiTableFlags flags = ImGuiTableFlags_NoBordersInBody | ImGuiTableFlags_PadOuterX;
        if (ImGui::BeginTable(taskForce == 1 ? "##matchTeam1" : "##matchTeam2", 5, flags, ImVec2(width, 0.0f))) {
            ImGui::TableSetupColumn("PLAYER", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn("KDA", ImGuiTableColumnFlags_WidthFixed, 76.0f);
            ImGui::TableSetupColumn("DAMAGE", ImGuiTableColumnFlags_WidthFixed, 70.0f);
            ImGui::TableSetupColumn("HEALING", ImGuiTableColumnFlags_WidthFixed, 70.0f);
            ImGui::TableSetupColumn("SHIELD", ImGuiTableColumnFlags_WidthFixed, 70.0f);
            ImGui::TableNextRow();
            HeaderCell("PLAYER / PARTY", false);
            HeaderCell("K / D / A", true);
            HeaderCell("DAMAGE", true);
            HeaderCell("HEALING", true);
            HeaderCell("SHIELD", true);

            std::vector<const MatchPlayer*> members;
            for (const MatchPlayer& player : detail.players) {
                if (player.taskForce == taskForce) members.push_back(&player);
            }
            // Parties first, in tag order, so grouped players read together.
            std::stable_sort(members.begin(), members.end(), [](const MatchPlayer* left, const MatchPlayer* right) {
                if (left->party == right->party) return false;
                if (left->party == 0) return false;
                if (right->party == 0) return true;
                return left->party < right->party;
            });

            int rowIndex = 0;
            for (const MatchPlayer* player : members) {
                DrawMatchPlayerRow(*player, trackedPlayerId, rowIndex++);
            }
            ImGui::EndTable();
        }
        ImGui::PopStyleVar();
    }

    // The data sometimes omits the winner, so fall back to the players and
    // finally to the scoreline.
    int ResolveWinningTaskForce(const MatchDetail& detail) {
        if (detail.winningTaskForce == 1 || detail.winningTaskForce == 2) return detail.winningTaskForce;
        for (const MatchPlayer& player : detail.players) {
            if (player.won && (player.taskForce == 1 || player.taskForce == 2)) return player.taskForce;
        }
        return detail.team1Score >= detail.team2Score ? 1 : 2;
    }

    void DrawMatchDetailHeading(const Snapshot& snapshot) {
        ImGui::PushFont(nullptr, 27.0f);
        ImGui::TextColored(ScoreboardTheme::TitleText, "MATCH STATS");
        ImGui::PopFont();

        constexpr float backWidth = 108.0f;
        ImGui::SameLine();
        ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - backWidth);
        if (UiWidgets::Button("BACK TO LIVE##matchDetailBack", ImVec2(backWidth, 0.0f))) PlayerProfileClient::ClearMatchSelection();

        const auto summary = std::find_if(snapshot.matches.begin(), snapshot.matches.end(), [&snapshot](const Match& match) { return match.id == snapshot.selectedMatchId; });
        if (summary != snapshot.matches.end()) {
            namespace Palette = OverlayMenuTheme::Palette;
            // The match's id stands at the right end, under the way back.
            const std::vector<UiWidgets::Fact> id{{StreamerMode::HidesFromPlayer() ? std::string() : "MATCH " + summary->id, Palette::TextFaint}};
            const float idWidth = UiWidgets::FactLineWidth(id);
            const float width = ImGui::GetContentRegionAvail().x;
            const ImVec2 at = ImGui::GetCursorScreenPos();
            UiWidgets::FactLine(at, width - idWidth, {{OrDash(summary->map), Palette::Text}, {OrDash(summary->date), Palette::TextMuted}, {ScoreboardFormat::Duration(summary->durationSeconds).c_str(), Palette::TextFaint}});
            {
                const Audience::Private player(ImGui::GetWindowDrawList());
                UiWidgets::FactLine(ImVec2(at.x + width - idWidth, at.y), idWidth, id);
            }
            ImGui::Dummy(ImVec2(width, ImGui::GetTextLineHeight()));
        }
        Attribution();
        ImGui::Separator();
    }
} // namespace

namespace ScoreboardLegacyProfileView {
    void DrawStats(const Snapshot& snapshot) {
        DrawIdentityHeader(snapshot);
        Attribution();
        ImGui::Spacing();

        if (snapshot.hasProfile) {
            if (snapshot.profile.privateProfile) WrappedNote("This profile is private.");
            DrawProfileFacts(snapshot.profile);
            return;
        }
        ImGui::TextColored(ScoreboardTheme::TitleText, "PLAYER STATS");
        ImGui::Spacing();
        if (snapshot.state == FetchState::Failed) {
            DrawError("Could not load this profile.", snapshot.error, "Retry profile##stats", PlayerProfileClient::Retry);
        } else {
            WrappedNote("Fetching profile information...");
        }
    }

    void DrawHistory(const Snapshot& snapshot) {
        DrawHistoryHeading(snapshot);

        if (snapshot.state == FetchState::Failed) {
            DrawError("Could not load match history.", snapshot.error, "Retry history##history", PlayerProfileClient::Retry);
            return;
        }
        if (!snapshot.hasProfile || snapshot.state == FetchState::LoadingProfile) {
            WrappedNote("Fetching match history...");
            return;
        }
        if (snapshot.matches.empty()) {
            WrappedNote("No match history is available for this player.");
            return;
        }

        // Without room for all columns the time goes first, then the damage, then the K/D/A. The limits
        // hold every header and a K/D/A of two-digit numbers.
        const float width = ImGui::GetContentRegionAvail().x;
        const bool narrow = width < 225.0f;
        const auto shownFrom = [width](const float minimum) { return width < minimum ? ImGuiTableColumnFlags_Disabled : ImGuiTableColumnFlags_None; };
        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(narrow ? 3.0f : 10.0f, kHistoryVerticalPad));
        ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 0.0f);
        constexpr ImGuiTableFlags flags = ImGuiTableFlags_NoBordersInBody | ImGuiTableFlags_ScrollY | ImGuiTableFlags_PadOuterX;
        const float height = std::max(120.0f, ImGui::GetContentRegionAvail().y);
        UiWidgets::PrepareSmoothScroll("##playerHistory", kHistoryRowPitch);
        if (ImGui::BeginTable("##playerHistory", 5, flags, ImVec2(0.0f, height))) {
            UiWidgets::FinishSmoothScroll();
            ImGui::TableSetupColumn("CHAMP", ImGuiTableColumnFlags_WidthFixed, narrow ? kHistoryPortraitSize : 52.0f);
            ImGui::TableSetupColumn("SCORE", ImGuiTableColumnFlags_WidthStretch, 0.80f);
            ImGui::TableSetupColumn("K/D/A", ImGuiTableColumnFlags_WidthStretch | shownFrom(155.0f), 1.15f);
            ImGui::TableSetupColumn("DMG", ImGuiTableColumnFlags_WidthStretch | shownFrom(300.0f), 1.0f);
            ImGui::TableSetupColumn("TIME", ImGuiTableColumnFlags_WidthStretch | shownFrom(367.0f), 0.85f);
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableNextRow();
            HeaderCell(narrow ? "" : "CHAMP", false);
            HeaderCell("SCORE", true);
            HeaderCell("K / D / A", true);
            HeaderCell("DAMAGE", true);
            HeaderCell("TIME", true);
            const int firstRowVertex = ImGui::GetWindowDrawList()->VtxBuffer.Size;

            ImGuiListClipper clipper;
            clipper.Begin(static_cast<int>(snapshot.matches.size()), kHistoryRowPitch);
            while (clipper.Step()) {
                for (int index = clipper.DisplayStart; index < clipper.DisplayEnd; ++index) {
                    const Match& match = snapshot.matches[static_cast<size_t>(index)];
                    const bool selected = match.id == snapshot.selectedMatchId;
                    if (!DrawHistoryRow(match, selected, index)) continue;
                    if (selected) {
                        PlayerProfileClient::ClearMatchSelection();
                    } else {
                        PlayerProfileClient::SelectMatch(match.id);
                    }
                }
            }
            UiWidgets::RowScrollAffordance(ImGui::GetTextLineHeight() + kHistoryVerticalPad * 2.0f, firstRowVertex);
            ImGui::EndTable();
        }
        ImGui::PopStyleVar(2);
    }

    void DrawMatchDetail(const Snapshot& snapshot, const float width) {
        DrawMatchDetailHeading(snapshot);

        if (snapshot.matchDetailState == MatchDetailState::Loading) {
            ImGui::TextDisabled("Fetching match stats...");
            // Holds the auto-resizing window steady while the request runs.
            ImGui::Dummy(ImVec2(0.0f, 360.0f));
            return;
        }
        if (snapshot.matchDetailState == MatchDetailState::Failed) {
            DrawError("Could not load match stats.", snapshot.matchDetailError, "Retry match##matchDetail", PlayerProfileClient::RetryMatch);
            return;
        }
        if (snapshot.matchDetailState != MatchDetailState::Ready) return;

        const MatchDetail& detail = snapshot.matchDetail;
        if (detail.players.empty()) {
            ImGui::TextDisabled("No match stats are available.");
            return;
        }

        const int winners = ResolveWinningTaskForce(detail);
        DrawMatchTeam(detail, winners, true, snapshot.playerId, width);
        ImGui::Dummy(ImVec2(0.0f, 8.0f));
        DrawMatchTeam(detail, winners == 1 ? 2 : 1, false, snapshot.playerId, width);
    }
} // namespace ScoreboardLegacyProfileView
