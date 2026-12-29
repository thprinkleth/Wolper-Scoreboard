#include "ScoreboardProfileView.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <memory>
#include <string>
#include <vector>

#include "ext/imgui/imgui.h"
#include "src/Features/ScoreboardDataStore.h"
#include "src/Features/ScoreboardFormat.h"
#include "src/Features/ScoreboardLiveView.h"
#include "src/Features/ScoreboardTheme.h"
#include "src/Features/ScoreboardWidgets.h"
#include "src/Overlay/OverlayMenuTheme.h"
#include "src/Overlay/PlayerAvatars.h"
#include "src/Overlay/UiColor.h"
#include "src/Overlay/UiWidgets.h"
#include "src/ScoreboardState.h"
#include "src/State/StreamerMode.h"

namespace {
    using PlayerProfileClient::FetchState;
    using PlayerProfileClient::Match;
    using PlayerProfileClient::MatchDetail;
    using PlayerProfileClient::MatchDetailState;
    using PlayerProfileClient::MatchPlayer;
    using PlayerProfileClient::Profile;
    using PlayerProfileClient::Snapshot;
    using ScoreboardFormat::Text;
    using ScoreboardProduct::NumberStyle;
    using ScoreboardTheme::ResolvedPalette;
    using ScoreboardWidgets::CenteredText;
    using ScoreboardWidgets::PutText;
    using ScoreboardWidgets::TextWidth;
    using UiColor::WithAlpha;

    constexpr float kBodyFontSize = 15.0f;
    constexpr float kSmallFontSize = 12.0f;
    constexpr float kLabelFontSize = 11.0f;
    constexpr float kNameFontSize = 16.0f;
    constexpr float kLabelTracking = 0.14f;
    constexpr float kStripHeight = 30.0f;
    constexpr float kIdentityHeight = 62.0f;
    constexpr float kCloseButtonSize = 20.0f;
    constexpr float kInset = 14.0f;
    constexpr const char* kSeparator = " \xC2\xB7 ";
    constexpr const char* kSource = "Tempest Stats";

    float g_scale = 1.0f;

    float S(const float value) {
        return value * g_scale;
    }

    ImFont* Regular() {
        return ImGui::GetFont();
    }

    ImFont* Strong() {
        return OverlayMenuTheme::StrongFont();
    }

    struct Card {
        ImVec2 min;
        ImVec2 max;
        ResolvedPalette palette;
        float rounding = 0.0f;

        [[nodiscard]] float Width() const {
            return max.x - min.x;
        }
    };

    Card MakeCard(const ImVec2& minimum, const ImVec2& maximum) {
        const ScoreboardProduct::State& state = ScoreboardProduct::state;
        return {minimum, maximum, ScoreboardTheme::ResolvePalette(state), S(state.cornerRounding)};
    }

    void FillCard(const Card& card) {
        ImGui::GetWindowDrawList()->AddRectFilled(card.min, card.max, card.palette.panelBg, card.rounding);
    }

    void OutlineCard(const Card& card) {
        ImGui::GetWindowDrawList()->AddRect(card.min, card.max, card.palette.border, card.rounding, 0, 1.0f);
    }

    Text Number(const long long value) {
        return ScoreboardProduct::state.numberStyle == NumberStyle::Compact ? ScoreboardFormat::Compact(value) : ScoreboardFormat::Thousands(value);
    }

    // "2026-11-05" as "Nov 5".
    Text ShortDate(const std::string& date) {
        Text text;
        int year = 0;
        int month = 0;
        int day = 0;
        constexpr const char* months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
        if (std::sscanf(date.c_str(), "%d-%d-%d", &year, &month, &day) == 3 && month >= 1 && month <= 12) {
            std::snprintf(text.value, sizeof(text.value), "%s %d", months[month - 1], day);
        } else {
            std::snprintf(text.value, sizeof(text.value), "%s", date.c_str());
        }
        return text;
    }

    void Upper(Text& text) {
        for (char* character = text.value; *character; ++character) {
            if (*character >= 'a' && *character <= 'z') *character = static_cast<char>(*character - 'a' + 'A');
        }
    }

    struct Run {
        std::string text;
        ImU32 color = 0;
        bool strong = false;
    };

    float RunsWidth(const std::vector<Run>& runs, const float size) {
        float width = 0.0f;
        for (const Run& run : runs) {
            width += TextWidth(run.strong ? Strong() : Regular(), size, run.text.c_str());
        }
        return width;
    }

    void DrawRuns(float x, const float centerY, const std::vector<Run>& runs, const float size) {
        for (const Run& run : runs) {
            ImFont* font = run.strong ? Strong() : Regular();
            PutText(font, size, ImVec2(x, centerY - size * 0.5f), run.color, run.text.c_str());
            x += TextWidth(font, size, run.text.c_str());
        }
    }

    void DrawRunsRight(const float right, const float centerY, const std::vector<Run>& runs, const float size) {
        DrawRuns(right - RunsWidth(runs, size), centerY, runs, size);
    }

    void TrackedLabel(const float x, const float centerY, const char* label, const ImU32 color) {
        const float size = S(kLabelFontSize);
        ScoreboardWidgets::TrackedText(ImGui::GetWindowDrawList(), Strong(), size, kLabelTracking, ImVec2(x, centerY - size * 0.5f), color, label);
    }

    // A flat bar like the scoreboard's middle header and bottom bar.
    void Strip(const Card& card, const float top, const float height, const ImDrawFlags corners, const bool hairlineTop, const bool hairlineBottom) {
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(ImVec2(card.min.x, top), ImVec2(card.max.x, top + height), card.palette.dividerBg, corners ? card.rounding : 0.0f, corners);
        if (hairlineTop) draw->AddLine(ImVec2(card.min.x, top), ImVec2(card.max.x, top), card.palette.hairline, 1.0f);
        if (hairlineBottom) draw->AddLine(ImVec2(card.min.x, top + height), ImVec2(card.max.x, top + height), card.palette.hairline, 1.0f);
    }

    ImU32 RowFill(const Card& card, const int index) {
        return (index & 1) ? card.palette.rowOddBg : card.palette.rowEvenBg;
    }

    bool PillButton(const char* id, const char* label, const ImVec2& minimum, const Card& card, const bool strong = false) {
        const float size = S(kSmallFontSize);
        ImFont* font = strong ? Strong() : Regular();
        const ImVec2 maximum(minimum.x + TextWidth(font, size, label) + S(20.0f), minimum.y + S(22.0f));
        ImGui::SetCursorScreenPos(minimum);
        const bool clicked = ImGui::InvisibleButton(id, ImVec2(maximum.x - minimum.x, maximum.y - minimum.y));
        const bool hovered = ImGui::IsItemHovered();
        if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(minimum, maximum, hovered ? card.palette.rowHoverBg : card.palette.slotFill, S(6.0f));
        draw->AddRect(minimum, maximum, card.palette.hairline, S(6.0f), 0, 1.0f);
        CenteredText(font, size, minimum.x, maximum.x - minimum.x, (minimum.y + maximum.y) * 0.5f, hovered ? card.palette.text : card.palette.textMuted, label);
        return clicked;
    }

    float PillWidth(const char* label, const bool strong = false) {
        return TextWidth(strong ? Strong() : Regular(), S(kSmallFontSize), label) + S(20.0f);
    }

    bool CloseButton(const char* id, const ImVec2& minimum, const Card& card) {
        const float size = S(kCloseButtonSize);
        ImGui::SetCursorScreenPos(minimum);
        const bool clicked = ImGui::InvisibleButton(id, ImVec2(size, size));
        const bool hovered = ImGui::IsItemHovered();
        if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImVec2 maximum(minimum.x + size, minimum.y + size);
        draw->AddRectFilled(minimum, maximum, hovered ? card.palette.rowHoverBg : card.palette.slotFill, S(6.0f));
        draw->AddRect(minimum, maximum, card.palette.hairline, S(6.0f), 0, 1.0f);
        const ImVec2 center((minimum.x + maximum.x) * 0.5f, (minimum.y + maximum.y) * 0.5f);
        const float arm = S(4.5f);
        const ImU32 color = hovered ? card.palette.text : card.palette.textMuted;
        draw->AddLine(ImVec2(center.x - arm, center.y - arm), ImVec2(center.x + arm, center.y + arm), color, S(1.6f));
        draw->AddLine(ImVec2(center.x - arm, center.y + arm), ImVec2(center.x + arm, center.y - arm), color, S(1.6f));
        return clicked;
    }

    // Centered lines in an empty area: what is loading, failed, or missing.
    void Message(const Card& card, const float top, const float bottom, const char* headline, const std::string& detail, const char* retryId = nullptr, void (*retry)() = nullptr) {
        const float centerY = (top + bottom) * 0.5f;
        const float bodySize = S(kBodyFontSize - 1.0f);
        const float smallSize = S(kSmallFontSize);
        const bool hasRetry = retry != nullptr;
        float y = centerY - (bodySize + (detail.empty() ? 0.0f : smallSize + S(6.0f)) + (hasRetry ? S(32.0f) : 0.0f)) * 0.5f;
        CenteredText(Strong(), bodySize, card.min.x, card.Width(), y + bodySize * 0.5f, card.palette.text, headline);
        y += bodySize + S(6.0f);
        if (!detail.empty()) {
            ImGui::PushClipRect(ImVec2(card.min.x + S(kInset), top), ImVec2(card.max.x - S(kInset), bottom), true);
            CenteredText(Regular(), smallSize, card.min.x, card.Width(), y + smallSize * 0.5f, card.palette.textMuted, detail.c_str());
            ImGui::PopClipRect();
            y += smallSize + S(10.0f);
        }
        if (hasRetry) {
            const float width = PillWidth("Try again", true);
            if (PillButton(retryId, "Try again", ImVec2(card.min.x + (card.Width() - width) * 0.5f, y), card, true)) retry();
        }
    }

    // The live scoreboard's entry for the player, kept alive with its snapshot.
    struct LivePlayer {
        std::shared_ptr<const Scoreboard::Snapshot> snapshot;
        const Scoreboard::PlayerEntry* player = nullptr;
    };

    LivePlayer FindLivePlayer(const std::string& playerId) {
        LivePlayer live{Scoreboard::DataStore::Get().GetSnapshot()};
        if (playerId.empty() || !live.snapshot) return live;
        for (const Scoreboard::PlayerEntry& player : live.snapshot->players) {
            if (player.playerId == playerId) live.player = &player;
        }
        return live;
    }

    void DrawFooter(const Card& card, const std::vector<Run>& left, void (*action)() = nullptr, const char* actionId = nullptr) {
        const float height = S(kStripHeight) * 0.93f;
        const float top = card.max.y - height;
        Strip(card, top, height, ImDrawFlags_RoundCornersBottom, true, false);
        const float centerY = top + height * 0.5f;
        const float size = S(kSmallFontSize - 0.5f);
        DrawRuns(card.min.x + S(kInset), centerY, left, size);
        if (action) {
            ImGui::SetCursorScreenPos(ImVec2(card.min.x, top));
            if (ImGui::InvisibleButton(actionId, ImVec2(card.Width() * 0.6f, height))) action();
            if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
        PutText(Regular(), size, ImVec2(card.max.x - S(kInset) - TextWidth(Regular(), size, kSource), centerY - size * 0.5f), card.palette.textFaint, kSource);
    }

    std::vector<Run> KdaRuns(const int kills, const int deaths, const int assists, const ResolvedPalette& palette) {
        const bool tint = palette.colorizeStats;
        return {
            {Number(kills).c_str(), tint ? ScoreboardTheme::Kills : palette.text, true}, {" / ", palette.textFaint, false}, {Number(deaths).c_str(), tint ? ScoreboardTheme::Deaths : palette.text, true}, {" / ", palette.textFaint, false}, {Number(assists).c_str(), tint ? ScoreboardTheme::Assists : palette.text, true},
        };
    }

    // Name, platform, level and Elo, with the close button on the right.
    float DrawIdentity(const Card& card, const Snapshot& snapshot) {
        const ScoreboardProduct::State& state = ScoreboardProduct::state;
        const float height = S(kIdentityHeight);
        const float top = card.min.y;
        const float bottom = top + height;
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(card.min, ImVec2(card.max.x, bottom), card.palette.headerBg, card.rounding, ImDrawFlags_RoundCornersTop);
        draw->AddLine(ImVec2(card.min.x, bottom), ImVec2(card.max.x, bottom), card.palette.hairline, 1.0f);

        const LivePlayer live = FindLivePlayer(snapshot.playerId);
        const Profile* profile = snapshot.hasProfile ? &snapshot.profile : nullptr;
        const std::string& name = profile && !profile->name.empty() ? profile->name : snapshot.playerName;
        const std::string shownName = StreamerMode::PlayerName(name);
        const bool cheater = profile && profile->cheater;
        const float closeSize = S(kCloseButtonSize);
        const ImVec2 closePosition(card.max.x - S(10.0f) - closeSize, top + S(10.0f));

        // The avatar's square is drawn from the start, so the name does not move when it arrives.
        const float avatarSize = height - S(24.0f);
        const ImVec2 avatarMin(card.min.x + S(kInset), top + (height - avatarSize) * 0.5f);
        const ImVec2 avatarMax(avatarMin.x + avatarSize, avatarMin.y + avatarSize);
        const float avatarRounding = S(6.0f);
        const PlayerAvatars::Avatar avatar = profile ? PlayerAvatars::Get(profile->avatarItemId) : PlayerAvatars::Avatar{};
        if (avatar.texture != ImTextureID_Invalid) {
            draw->AddImageRounded(avatar.texture, avatarMin, avatarMax, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), IM_COL32_WHITE, avatarRounding);
        } else {
            draw->AddRectFilled(avatarMin, avatarMax, card.palette.slotFill, avatarRounding);
            if (avatar.unavailable) {
                const float noteSize = S(9.0f);
                const char* lines[] = {"Icon", "not avail."};
                const float lineHeight = noteSize + S(1.0f);
                float y = (avatarMin.y + avatarMax.y) * 0.5f - lineHeight;
                ImGui::PushClipRect(avatarMin, avatarMax, true);
                for (const char* line : lines) {
                    const float width = TextWidth(Regular(), noteSize, line);
                    PutText(Regular(), noteSize, ImVec2((avatarMin.x + avatarMax.x - width) * 0.5f, y), card.palette.textFaint, line);
                    y += lineHeight;
                }
                ImGui::PopClipRect();
            }
        }
        draw->AddRect(avatarMin, avatarMax, cheater ? OverlayMenuTheme::Palette::Danger : card.palette.hairline, avatarRounding, 0, cheater ? S(1.5f) : 1.0f);
        const float left = avatarMax.x + S(12.0f);

        // The name gets the whole row up to the close button; the platform rides on the line below.
        const float nameSize = S(kNameFontSize);
        const float nameY = top + S(12.0f);
        const float nameRoom = std::max(S(40.0f), closePosition.x - S(6.0f) - left);
        const float nameWidth = std::min(nameRoom, TextWidth(Strong(), nameSize, shownName.c_str()));
        ImGui::PushClipRect(ImVec2(left, nameY - S(2.0f)), ImVec2(left + nameWidth, nameY + nameSize + S(2.0f)), true);
        PutText(Strong(), nameSize, ImVec2(left, nameY), cheater ? OverlayMenuTheme::Palette::Danger : card.palette.text, shownName.c_str());
        ImGui::PopClipRect();
        ScoreboardWidgets::CopyOnClick("##copyName", ImVec2(left, nameY), ImVec2(left + nameWidth, nameY + nameSize), nameY + nameSize + S(1.0f), card.palette.textMuted, name);

        const float smallSize = S(kSmallFontSize);
        const float lineY = top + S(41.0f);
        float x = left;
        const int level = std::max(profile ? profile->level : 0, live.player ? live.player->level : 0);
        const auto separator = [&] {
            PutText(Regular(), smallSize, ImVec2(x, lineY - smallSize * 0.5f), card.palette.textFaint, kSeparator);
            x += TextWidth(Regular(), smallSize, kSeparator);
        };
        if (level > 0) {
            Text text;
            std::snprintf(text.value, sizeof(text.value), "Lvl %d", level);
            PutText(Regular(), smallSize, ImVec2(x, lineY - smallSize * 0.5f), card.palette.text, text.c_str());
            x += TextWidth(Regular(), smallSize, text.c_str());
        }
        if (live.player && live.player->lobby.HasRating()) {
            if (level > 0) separator();
            Text text;
            std::snprintf(text.value, sizeof(text.value), "%.0f Elo", live.player->lobby.rating);
            PutText(Regular(), smallSize, ImVec2(x, lineY - smallSize * 0.5f), card.palette.text, text.c_str());
            x += TextWidth(Regular(), smallSize, text.c_str());
        }
        if (state.showPlatformIcon && profile && !profile->platform.empty()) {
            const float icon = S(12.0f);
            x += S(7.0f);
            ScoreboardWidgets::PlatformIcon(profile->platform, ImVec2(x, lineY - icon * 0.5f), icon, card.palette.textMuted);
            x += icon;
        }
        x += S(8.0f);

        if (state.showReportBadges && profile && cheater) {
            const float right = ScoreboardWidgets::CheaterChip(x, lineY, card.palette.panelBg, g_scale);
            ScoreboardWidgets::CheaterTooltip(ImVec2(x, lineY - S(8.5f)), ImVec2(right, lineY + S(8.5f)), profile->marks.get());
        } else if (state.showReportBadges && profile) {
            if (profile->shared) {
                const float right = ScoreboardWidgets::SharedAccountChip(x, lineY, g_scale);
                ScoreboardWidgets::SharedAccountTooltip(ImVec2(x, lineY - S(8.5f)), ImVec2(right, lineY + S(8.5f)));
                x = right + S(6.0f);
            }
            if (profile->queuedWithCheaters > 0) {
                const float icon = S(13.0f);
                const ImVec2 minimum(x, lineY - icon * 0.5f);
                ScoreboardWidgets::QueuedWithCheatersIcon(minimum, icon, ScoreboardTheme::QueuedWithCheaters);
                ScoreboardWidgets::QueuedWithCheatersTooltip(minimum, ImVec2(minimum.x + icon, minimum.y + icon), profile->queuedWithCheaters, profile->marks.get());
            }
        }

        if (CloseButton("##closeProfile", closePosition, card)) PlayerProfileClient::ClearSelection();
        return bottom;
    }

    constexpr float kTileValueSize = 16.0f;
    constexpr float kTileGap = 10.0f;
    constexpr int kTileCount = 6;
    constexpr int kRecentFormMatches = 10;

    // A record as "63–41", wins first.
    std::string Record(const int wins, const int losses) {
        return std::string(Number(wins).c_str()) + "\xE2\x80\x93" + Number(losses).c_str();
    }

    struct Tile {
        const char* label;
        Run value;
        std::vector<Run> detail;
    };

    std::vector<Run> MutedDetail(std::string text, const ResolvedPalette& palette) {
        if (text.empty()) return {};
        return {{std::move(text), palette.textMuted, false}};
    }

    float TileHeight() {
        return S(8.0f) + S(kLabelFontSize) + S(3.0f) + S(kTileValueSize) + S(2.0f) + S(kSmallFontSize - 0.5f) + S(8.0f);
    }

    float TilesHeight() {
        return TileHeight() * static_cast<float>((kTileCount + 1) / 2);
    }

    // Long text, such as "Grandmaster" or the K / D / A totals, shrinks to fit a narrow tile.
    float FittedSize(const float size, const float width, const float room) {
        return width > room ? std::max(size * 0.75f, size * room / width) : size;
    }

    // A small label over a big value, with a detail line under it.
    void DrawTile(const Card& card, const ImVec2& minimum, const ImVec2& maximum, const Tile& tile) {
        ImGui::PushClipRect(minimum, maximum, true);
        const float x = minimum.x;
        const float room = maximum.x - x;
        float y = minimum.y + S(8.0f);
        PutText(Regular(), S(kLabelFontSize), ImVec2(x, y), card.palette.textMuted, tile.label);
        y += S(kLabelFontSize) + S(3.0f);
        const float valueSize = S(kTileValueSize);
        const float fittedValue = FittedSize(valueSize, TextWidth(Strong(), valueSize, tile.value.text.c_str()), room);
        PutText(Strong(), fittedValue, ImVec2(x, y + (valueSize - fittedValue) * 0.5f), tile.value.color, tile.value.text.c_str());
        y += valueSize + S(2.0f);
        if (!tile.detail.empty()) {
            const float size = S(kSmallFontSize - 0.5f);
            DrawRuns(x, y + size * 0.5f, tile.detail, FittedSize(size, RunsWidth(tile.detail, size), room));
        }
        ImGui::PopClipRect();
    }

    std::array<Tile, kTileCount> ProfileTiles(const Profile& profile, const ResolvedPalette& palette) {
        const ScoreboardTheme::Rank rank = ScoreboardTheme::RankFor(profile.rankTier);
        const std::string points = profile.rankTier > 0 ? std::to_string(std::max(0, profile.rankPoints)) + " TP" : std::string();
        const Run noValue{"--", palette.textFaint, true};
        const bool hasKda = profile.kills >= 0 && profile.deaths >= 0 && profile.assists >= 0;
        Text kda;
        std::snprintf(kda.value, sizeof(kda.value), "%.2f", hasKda ? ScoreboardFormat::KdaRatio(profile.kills, profile.deaths, profile.assists) : 0.0);
        Text hours;
        std::snprintf(hours.value, sizeof(hours.value), "%s h", Number(profile.hoursPlayed).c_str());
        return {{
            {"Rank", {rank.name, rank.color, true}, MutedDetail(points, palette)},
            {"Season", profile.hasRankRecord ? Run{ScoreboardFormat::WinRate(profile.rankWins, profile.rankLosses).c_str(), ScoreboardTheme::WinRate(profile.rankWins, profile.rankLosses), true} : noValue, MutedDetail(profile.hasRankRecord ? Record(profile.rankWins, profile.rankLosses) : std::string(), palette)},
            {"Win rate", {ScoreboardFormat::WinRate(profile.wins, profile.losses).c_str(), ScoreboardTheme::WinRate(profile.wins, profile.losses), true}, MutedDetail(Record(profile.wins, profile.losses), palette)},
            {"KDA", hasKda ? Run{kda.c_str(), palette.text, true} : noValue, hasKda ? KdaRuns(profile.kills, profile.deaths, profile.assists, palette) : std::vector<Run>{}},
            {"Played", {hours.c_str(), palette.text, true}, {}},
            {"Region", profile.region.empty() ? noValue : Run{profile.region, palette.text, true}, {}},
        }};
    }

    struct ChampionRecord {
        std::string champion;
        int games = 0;
        int wins = 0;
        int kills = 0;
        int deaths = 0;
        int assists = 0;
    };

    std::vector<ChampionRecord> MostPlayed(const std::vector<Match>& matches) {
        std::vector<ChampionRecord> records;
        for (const Match& match : matches) {
            auto record = std::find_if(records.begin(), records.end(), [&match](const ChampionRecord& entry) { return entry.champion == match.champion; });
            if (record == records.end()) record = records.insert(records.end(), ChampionRecord{match.champion});
            ++record->games;
            record->wins += match.won ? 1 : 0;
            record->kills += match.kills;
            record->deaths += match.deaths;
            record->assists += match.assists;
        }
        std::stable_sort(records.begin(), records.end(), [](const ChampionRecord& left, const ChampionRecord& right) { return left.games > right.games; });
        return records;
    }

    float SectionLabel(const Card& card, const float y, const char* label, const std::vector<Run>& right = {}) {
        const float centerY = y + S(kLabelFontSize) * 0.5f;
        TrackedLabel(card.min.x + S(kInset), centerY, label, card.palette.textMuted);
        if (!right.empty()) DrawRunsRight(card.max.x - S(kInset), centerY, right, S(kSmallFontSize - 0.5f));
        return y + S(kLabelFontSize) + S(8.0f);
    }

    // The newest results first, as squares.
    float DrawRecentForm(const Card& card, float y, const std::vector<Match>& matches) {
        const int count = std::min(kRecentFormMatches, static_cast<int>(matches.size()));
        const int wins = static_cast<int>(std::count_if(matches.begin(), matches.begin() + count, [](const Match& match) { return match.won; }));
        Text record;
        std::snprintf(record.value, sizeof(record.value), "%dW %dL", wins, count - wins);
        y = SectionLabel(card, y, "RECENT FORM", {{record.c_str(), card.palette.textMuted, false}});
        const float gap = S(4.0f);
        const float room = card.Width() - S(kInset) * 2.0f;
        const float size = std::min(S(16.0f), (room - gap * static_cast<float>(kRecentFormMatches - 1)) / static_cast<float>(kRecentFormMatches));
        for (int index = 0; index < count; ++index) {
            const ImVec2 minimum(card.min.x + S(kInset) + static_cast<float>(index) * (size + gap), y);
            ImGui::GetWindowDrawList()->AddRectFilled(minimum, ImVec2(minimum.x + size, minimum.y + size), matches[static_cast<std::size_t>(index)].won ? ScoreboardTheme::Win : ScoreboardTheme::Loss, S(3.0f));
        }
        return y + size;
    }

    // The champions of the recent matches, most played first, as many as fit above `bottom`.
    void DrawMostPlayed(const Card& card, float y, const float bottom, const std::vector<Match>& matches) {
        const float rowHeight = S(38.0f);
        if (y + S(kLabelFontSize) + S(8.0f) + rowHeight > bottom) return;
        y = SectionLabel(card, y, "MOST PLAYED");
        const ResolvedPalette& palette = card.palette;
        const float nameSize = S(kSmallFontSize + 1.5f);
        const float smallSize = S(kSmallFontSize - 0.5f);
        const float portrait = S(28.0f);
        for (const ChampionRecord& record : MostPlayed(matches)) {
            if (y + rowHeight > bottom) break;
            const float centerY = y + rowHeight * 0.5f;
            const float left = card.min.x + S(kInset);
            ScoreboardWidgets::ChampionPortrait(record.champion, ImVec2(left, centerY - portrait * 0.5f), portrait, IM_COL32(255, 255, 255, 24));

            Text kda;
            std::snprintf(kda.value, sizeof(kda.value), "%.2f", ScoreboardFormat::KdaRatio(record.kills, record.deaths, record.assists));
            const float right = card.max.x - S(kInset);
            const float kdaWidth = TextWidth(Strong(), nameSize, kda.c_str());
            PutText(Strong(), nameSize, ImVec2(right - kdaWidth, centerY - nameSize * 0.5f - S(6.0f)), palette.text, kda.c_str());
            CenteredText(Regular(), smallSize, right - kdaWidth, kdaWidth, centerY + S(7.0f), palette.textMuted, "KDA");

            const float textLeft = left + portrait + S(10.0f);
            const float textTop = centerY - (nameSize + S(2.0f) + smallSize) * 0.5f;
            Text games;
            std::snprintf(games.value, sizeof(games.value), "%d game%s%s", record.games, record.games == 1 ? "" : "s", kSeparator);
            ImGui::PushClipRect(ImVec2(textLeft, y), ImVec2(right - kdaWidth - S(8.0f), y + rowHeight), true);
            PutText(Regular(), nameSize, ImVec2(textLeft, textTop), palette.text, record.champion.c_str());
            DrawRuns(textLeft, textTop + nameSize + S(2.0f) + smallSize * 0.5f, {{games.c_str(), palette.textMuted, false}, {ScoreboardFormat::WinRate(record.wins, record.games - record.wins).c_str(), ScoreboardTheme::WinRate(record.wins, record.games - record.wins), true}}, smallSize);
            ImGui::PopClipRect();
            y += rowHeight;
        }
    }

    // Big figures first, then what the recent matches add, as far as the card reaches.
    void DrawProfileSections(const Card& card, float y, const float bottom, const Snapshot& snapshot) {
        // Two columns of figures with hairlines between their rows, no boxes.
        const float gap = S(kTileGap);
        const float left = card.min.x + S(kInset);
        const float right = card.max.x - S(kInset);
        const float tileWidth = std::floor((right - left - gap) * 0.5f);
        const float tileHeight = TileHeight();
        y += S(6.0f);
        const std::array<Tile, kTileCount> tiles = ProfileTiles(snapshot.profile, card.palette);
        for (int index = 0; index < kTileCount; ++index) {
            const ImVec2 minimum(left + static_cast<float>(index % 2) * (tileWidth + gap), y + static_cast<float>(index / 2) * tileHeight);
            if (index % 2 == 0 && index > 0) ImGui::GetWindowDrawList()->AddLine(ImVec2(left, minimum.y), ImVec2(right, minimum.y), card.palette.hairline, 1.0f);
            DrawTile(card, minimum, ImVec2(minimum.x + tileWidth, minimum.y + tileHeight), tiles[static_cast<std::size_t>(index)]);
        }
        y += TilesHeight() + S(14.0f);
        if (snapshot.matches.empty() || y + S(kLabelFontSize) + S(24.0f) > bottom) return;
        y = DrawRecentForm(card, y, snapshot.matches) + S(18.0f);
        DrawMostPlayed(card, y, bottom - S(6.0f), snapshot.matches);
    }

    std::vector<Run> UpdatedRuns(const Snapshot& snapshot, const ResolvedPalette& palette) {
        if (snapshot.updating) return {{"Updating\xE2\x80\xA6", palette.textMuted, false}};
        if (!snapshot.updateError.empty()) return {{"Update failed", OverlayMenuTheme::Palette::Danger, false}, {kSeparator, palette.textFaint, false}, {"Try again", palette.text, true}};
        if (!snapshot.hasProfile || snapshot.profile.lastUpdated.empty()) return {};
        return {{"Updated " + ScoreboardFormat::RelativeTime(snapshot.profile.lastUpdated), palette.textMuted, false}};
    }

    std::string WaitDetail() {
        const int wait = PlayerProfileClient::SecondsUntilNextRead();
        if (wait <= 3) return {};
        // The site allows one read of the lobby a minute.
        return "Next read in " + std::to_string(wait) + " s";
    }

    // Matches' result: the score when it is known, otherwise win or loss.
    Text ResultLabel(const bool won, const bool hasScore, const int score, const int opponentScore) {
        Text text;
        if (hasScore) {
            std::snprintf(text.value, sizeof(text.value), "%d\xE2\x80\x93%d", score, opponentScore);
        } else {
            std::snprintf(text.value, sizeof(text.value), "%s", won ? "WIN" : "LOSS");
        }
        return text;
    }

    ImU32 ResultColor(const bool won) {
        return won ? ScoreboardTheme::Win : ScoreboardTheme::Loss;
    }

    // One history row; returns whether it was clicked.
    bool DrawHistoryRow(const Card& card, const Match& match, const int index, const float top, const float width, const bool selected) {
        const ResolvedPalette& palette = card.palette;
        const float height = S(ScoreboardWidgets::RowBaseHeight());
        const ImVec2 minimum(card.min.x, top);
        const ImVec2 maximum(card.min.x + width, top + height);

        ImGui::SetCursorScreenPos(minimum);
        ImGui::PushID(index);
        const bool clicked = ImGui::InvisibleButton("##match", ImVec2(width, height));
        ImGui::PopID();
        const bool hovered = ImGui::IsItemHovered();
        if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

        const ImU32 accent = ResultColor(match.won);
        // The whole row carries the result.
        ImU32 fill = UiColor::Lerp(RowFill(card, index), accent, 0.15f);
        if (selected) {
            fill = UiColor::Lerp(fill, palette.bestStat, 0.18f);
        } else if (hovered) {
            fill = UiColor::Lerp(fill, palette.rowHoverBg, 0.45f);
        }
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(minimum, maximum, fill);
        if (index > 0) draw->AddLine(minimum, ImVec2(maximum.x, minimum.y), palette.hairline, 1.0f);

        const float centerY = top + height * 0.5f;
        float x = minimum.x + S(kInset);
        if (ScoreboardProduct::state.showPortraits) {
            const float portrait = S(ScoreboardWidgets::PortraitBaseSize());
            ScoreboardWidgets::ChampionPortrait(match.champion, ImVec2(x, centerY - portrait * 0.5f), portrait, IM_COL32(255, 255, 255, 24));
            x += portrait + S(10.0f);
        }

        // K / D / A over the result at the right, so a narrow panel keeps room for the champion.
        const float bodySize = S(kBodyFontSize - 1.0f);
        const float smallSize = S(kSmallFontSize - 0.5f);
        const float textTop = centerY - (bodySize + S(2.0f) + smallSize) * 0.5f;
        const float right = maximum.x - S(kInset);
        const std::vector<Run> kda = KdaRuns(match.kills, match.deaths, match.assists, palette);
        const float kdaSize = S(kSmallFontSize + 1.0f);
        const Text result = ResultLabel(match.won, match.hasScore, match.score, match.opponentScore);
        const float resultSize = S(kSmallFontSize);
        const float rightWidth = std::max(RunsWidth(kda, kdaSize), TextWidth(Strong(), resultSize, result.c_str()));
        const float rightTop = centerY - (kdaSize + S(2.0f) + resultSize) * 0.5f;
        DrawRunsRight(right, rightTop + kdaSize * 0.5f, kda, kdaSize);
        PutText(Strong(), resultSize, ImVec2(right - TextWidth(Strong(), resultSize, result.c_str()), rightTop + kdaSize + S(2.0f)), accent, result.c_str());

        std::string detail = match.queue.empty() ? match.map : match.queue;
        const auto add = [&detail](const char* part) {
            if (!detail.empty()) detail += kSeparator;
            detail += part;
        };
        if (!match.date.empty()) add(ShortDate(match.date).c_str());
        ImGui::PushClipRect(ImVec2(x, top), ImVec2(std::max(x, right - rightWidth - S(8.0f)), maximum.y), true);
        PutText(Regular(), bodySize, ImVec2(x, textTop), palette.text, match.champion.c_str());
        PutText(Regular(), smallSize, ImVec2(x, textTop + bodySize + S(2.0f)), palette.textMuted, detail.c_str());
        ImGui::PopClipRect();
        return clicked;
    }

    int ResolveWinningTaskForce(const MatchDetail& detail) {
        if (detail.winningTaskForce == 1 || detail.winningTaskForce == 2) return detail.winningTaskForce;
        for (const MatchPlayer& player : detail.players) {
            if (player.won && (player.taskForce == 1 || player.taskForce == 2)) return player.taskForce;
        }
        return 0;
    }

    // The site sends bare 32-bit ids; the game may hand out the full 64-bit ones.
    bool SameAccount(const std::string& left, const std::string& right) {
        if (left == right) return true;
        if (left.empty() || right.empty()) return false;
        char* leftEnd = nullptr;
        char* rightEnd = nullptr;
        const unsigned long long leftId = std::strtoull(left.c_str(), &leftEnd, 10);
        const unsigned long long rightId = std::strtoull(right.c_str(), &rightEnd, 10);
        return *leftEnd == '\0' && *rightEnd == '\0' && (leftId & 0xFFFFFFFFull) == (rightId & 0xFFFFFFFFull);
    }

    // The match as the live scoreboard sees one, with the viewed player's team as the allies.
    Scoreboard::Snapshot HistorySnapshot(const Snapshot& snapshot, const Match* summary, const bool ready, std::string& viewedRowId) {
        const MatchDetail& detail = snapshot.matchDetail;
        Scoreboard::Snapshot match;
        match.isInGame = true;
        match.modeName = !detail.queue.empty() ? detail.queue : (summary ? summary->queue : std::string());
        match.matchSeconds = detail.durationSeconds > 0 ? detail.durationSeconds : (summary ? summary->durationSeconds : 0);
        if (summary && summary->hasScore) {
            match.allyScore = summary->score;
            match.enemyScore = summary->opponentScore;
        }
        if (!ready) return match;

        int viewedTaskForce = 0;
        for (const MatchPlayer& player : detail.players) {
            if (SameAccount(player.id, snapshot.playerId) && (player.taskForce == 1 || player.taskForce == 2)) {
                viewedTaskForce = player.taskForce;
                viewedRowId = player.id;
            }
        }
        if (viewedTaskForce == 0) viewedTaskForce = 1;
        if (detail.hasScore) {
            match.allyScore = viewedTaskForce == 1 ? detail.team1Score : detail.team2Score;
            match.enemyScore = viewedTaskForce == 1 ? detail.team2Score : detail.team1Score;
        }

        match.players.reserve(detail.players.size());
        for (const MatchPlayer& player : detail.players) {
            Scoreboard::PlayerEntry& entry = match.players.emplace_back();
            entry.playerId = player.id;
            entry.name = player.name;
            entry.privateProfile = player.privateProfile;
            entry.knownCheater = player.cheater;
            entry.knownShared = player.shared;
            entry.knownQueuedWithCheaters = player.queuedWithCheaters;
            entry.knownMarks = player.marks;
            entry.champion = player.champion;
            entry.partyNumber = player.party;
            entry.isAlly = player.taskForce == viewedTaskForce;
            entry.kills = player.kills;
            entry.deaths = player.deaths;
            entry.assists = player.assists;
            entry.damageDealt = player.damage;
            entry.healingDone = player.healing;
            entry.shielding = player.shielding;
        }
        return match;
    }
} // namespace

namespace ScoreboardProfileView {
    void DrawStats(const Snapshot& snapshot, const float scale) {
        g_scale = scale;
        const Card card = MakeCard(ImGui::GetWindowPos(), ImVec2(ImGui::GetWindowPos().x + ImGui::GetWindowWidth(), ImGui::GetWindowPos().y + ImGui::GetWindowHeight()));
        ImGui::PushFont(nullptr, S(kBodyFontSize));
        FillCard(card);

        const float bodyTop = DrawIdentity(card, snapshot);
        const float footerTop = card.max.y - S(kStripHeight) * 0.93f;
        if (snapshot.hasProfile) {
            ImGui::PushClipRect(ImVec2(card.min.x, bodyTop), ImVec2(card.max.x, footerTop), true);
            DrawProfileSections(card, bodyTop, footerTop, snapshot);
            ImGui::PopClipRect();
        } else if (snapshot.state == FetchState::Failed) {
            Message(card, bodyTop, footerTop, "Couldn't load this profile", snapshot.error, "##retryProfile", PlayerProfileClient::Retry);
        } else {
            Message(card, bodyTop, footerTop, "Reading profile\xE2\x80\xA6", WaitDetail());
        }

        const bool canRetry = !snapshot.updateError.empty();
        DrawFooter(card, UpdatedRuns(snapshot, card.palette), canRetry ? PlayerProfileClient::Retry : nullptr, "##retryUpdate");
        OutlineCard(card);
        ImGui::PopFont();
        ImGui::SetCursorScreenPos(card.min);
        ImGui::Dummy(ImVec2(card.Width(), card.max.y - card.min.y));
    }

    void DrawHistory(const Snapshot& snapshot, const float scale) {
        g_scale = scale;
        const Card card = MakeCard(ImGui::GetWindowPos(), ImVec2(ImGui::GetWindowPos().x + ImGui::GetWindowWidth(), ImGui::GetWindowPos().y + ImGui::GetWindowHeight()));
        ImGui::PushFont(nullptr, S(kBodyFontSize));
        FillCard(card);

        const float headerHeight = S(kStripHeight) + S(6.0f);
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(card.min, ImVec2(card.max.x, card.min.y + headerHeight), card.palette.headerBg, card.rounding, ImDrawFlags_RoundCornersTop);
        draw->AddLine(ImVec2(card.min.x, card.min.y + headerHeight), ImVec2(card.max.x, card.min.y + headerHeight), card.palette.hairline, 1.0f);
        const float headerCenter = card.min.y + headerHeight * 0.5f;
        TrackedLabel(card.min.x + S(kInset), headerCenter, "MATCHES", card.palette.textMuted);

        const bool ready = snapshot.hasProfile && snapshot.state == FetchState::Ready;
        if (ready && !snapshot.matches.empty()) {
            const int wins = static_cast<int>(std::count_if(snapshot.matches.begin(), snapshot.matches.end(), [](const Match& match) { return match.won; }));
            const int losses = static_cast<int>(snapshot.matches.size()) - wins;
            Text record;
            std::snprintf(record.value, sizeof(record.value), "%dW %dL   ", wins, losses);
            DrawRunsRight(card.max.x - S(kInset), headerCenter, {{record.c_str(), card.palette.textMuted, false}, {ScoreboardFormat::WinRate(wins, losses).c_str(), ScoreboardTheme::WinRate(wins, losses), true}}, S(kSmallFontSize));
        }

        const float bodyTop = card.min.y + headerHeight;
        // Rows stop short of the card's rounded bottom corners.
        const float footerTop = card.max.y - card.rounding * 0.5f;
        if (snapshot.state == FetchState::Failed && snapshot.hasProfile) {
            Message(card, bodyTop, footerTop, "Couldn't load match history", snapshot.error, "##retryHistory", PlayerProfileClient::Retry);
        } else if (!ready) {
            Message(card, bodyTop, footerTop, snapshot.state == FetchState::Failed ? "No matches to show" : "Reading matches\xE2\x80\xA6", {});
        } else if (snapshot.matches.empty()) {
            Message(card, bodyTop, footerTop, "No recent matches", {});
        } else {
            const float rowHeight = S(ScoreboardWidgets::RowBaseHeight());
            ImGui::SetCursorScreenPos(ImVec2(card.min.x, bodyTop));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
            UiWidgets::PrepareSmoothScroll("##historyRows", rowHeight);
            const bool visible = ImGui::BeginChild("##historyRows", ImVec2(card.Width(), footerTop - bodyTop), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar);
            UiWidgets::FinishSmoothScroll();
            if (visible) {
                const float width = ImGui::GetContentRegionAvail().x;
                const float originY = ImGui::GetCursorScreenPos().y;
                ImGuiListClipper clipper;
                clipper.Begin(static_cast<int>(snapshot.matches.size()), rowHeight);
                while (clipper.Step()) {
                    for (int index = clipper.DisplayStart; index < clipper.DisplayEnd; ++index) {
                        const Match& match = snapshot.matches[static_cast<size_t>(index)];
                        const bool selected = match.id == snapshot.selectedMatchId;
                        if (!DrawHistoryRow(card, match, index, originY + rowHeight * static_cast<float>(index), width, selected)) continue;
                        if (selected) {
                            PlayerProfileClient::ClearMatchSelection();
                        } else {
                            PlayerProfileClient::SelectMatch(match.id);
                        }
                    }
                }
                ImGui::SetCursorScreenPos(ImVec2(card.min.x, originY + rowHeight * static_cast<float>(snapshot.matches.size())));
                ImGui::Dummy(ImVec2(width, 0.0f));
                UiWidgets::RowScrollAffordance();
            }
            ImGui::EndChild();
            ImGui::PopStyleVar(2);
        }

        OutlineCard(card);
        ImGui::PopFont();
    }

    void DrawMatchDetail(const Snapshot& snapshot, const float width, const float scale) {
        const MatchDetail& detail = snapshot.matchDetail;
        const auto summary = std::find_if(snapshot.matches.begin(), snapshot.matches.end(), [&snapshot](const Match& match) { return match.id == snapshot.selectedMatchId; });
        const Match* match = summary != snapshot.matches.end() ? &*summary : nullptr;
        const bool ready = snapshot.matchDetailState == MatchDetailState::Ready && !detail.players.empty();

        std::string viewedRowId;
        const Scoreboard::Snapshot shown = HistorySnapshot(snapshot, match, ready, viewedRowId);
        ScoreboardLiveView::History history;
        history.placeholder = !ready;
        if (snapshot.matchDetailState == MatchDetailState::Failed) {
            history.message = "Couldn't load this match";
            history.detail = snapshot.matchDetailError;
            history.retry = PlayerProfileClient::RetryMatch;
        } else if (snapshot.matchDetailState == MatchDetailState::Ready) {
            history.message = "No stats were kept for this match";
        } else {
            history.message = "Reading match\xE2\x80\xA6";
            history.loading = true;
        }
        history.back = PlayerProfileClient::ClearMatchSelection;
        history.matchId = snapshot.selectedMatchId;
        const std::string& date = !detail.date.empty() ? detail.date : (match ? match->date : detail.date);
        if (!date.empty()) history.date = ShortDate(date).c_str();
        if (match) {
            history.resultKnown = true;
            history.won = match->won;
        } else if (ready && !viewedRowId.empty()) {
            const int winner = ResolveWinningTaskForce(detail);
            const auto viewed = std::find_if(detail.players.begin(), detail.players.end(), [&viewedRowId](const MatchPlayer& player) { return player.id == viewedRowId; });
            history.resultKnown = winner != 0;
            history.won = winner != 0 && viewed->taskForce == winner;
        }
        ScoreboardLiveView::Draw(shown, {viewedRowId}, width, scale, true, false, &history);
    }

} // namespace ScoreboardProfileView
