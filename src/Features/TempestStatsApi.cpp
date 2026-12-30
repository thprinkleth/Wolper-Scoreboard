#include "TempestStatsApi.h"

#include <windows.h>

#include <algorithm>
#include <climits>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <winhttp.h>

#include "ext/json.hpp"

namespace {
    using json = nlohmann::json;
    using PlayerProfileClient::Match;
    using PlayerProfileClient::MatchDetail;
    using PlayerProfileClient::MatchPlayer;
    using PlayerProfileClient::Profile;

    constexpr wchar_t kHost[] = L"stats.lowrezstudio.com";
    constexpr wchar_t kApi[] = L"/wolper/api/v1";
    constexpr wchar_t kUserAgent[] = L"Wolper Scoreboard";
    constexpr size_t kMaxResponseBytes = 16 * 1024 * 1024;

    class InternetHandle {
    public:
        explicit InternetHandle(HINTERNET handle = nullptr) : handle_(handle) {}
        ~InternetHandle() {
            if (handle_) WinHttpCloseHandle(handle_);
        }

        InternetHandle(const InternetHandle&) = delete;
        InternetHandle& operator=(const InternetHandle&) = delete;

        explicit operator bool() const {
            return handle_ != nullptr;
        }

        [[nodiscard]] HINTERNET Get() const {
            return handle_;
        }

    private:
        HINTERNET handle_ = nullptr;
    };

    struct HttpResponse {
        bool ok = false;
        DWORD statusCode = 0;
        std::string body;
        std::string error;
        std::chrono::seconds retryAfter{0};
    };

    std::string Unreachable(DWORD error = GetLastError()) {
        return "Tempest Stats could not be reached (WinHTTP " + std::to_string(error) + ").";
    }

    std::chrono::seconds RetryAfter(HINTERNET request) {
        DWORD seconds = 0;
        DWORD size = sizeof(seconds);
        if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_RETRY_AFTER | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &seconds, &size, WINHTTP_NO_HEADER_INDEX)) return std::chrono::seconds{0};
        return std::chrono::seconds{seconds};
    }

    std::string ErrorMessage(const std::string& body) {
        const json root = json::parse(body, nullptr, false);
        if (!root.is_object()) return {};
        const auto error = root.find("error");
        return error != root.end() && error->is_string() ? error->get<std::string>() : std::string{};
    }

    HttpResponse Get(const std::wstring& path) {
        InternetHandle session(WinHttpOpen(kUserAgent, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
        if (!session) return {false, 0, {}, Unreachable()};
        // A lobby read is up to 12 players' reads on the site, so the answer may take a while.
        WinHttpSetTimeouts(session.Get(), 5000, 5000, 10000, 60000);
        // Proton 10's Wine rejects this option; without it no Accept-Encoding is sent, so responses arrive uncompressed.
        DWORD decompression = WINHTTP_DECOMPRESSION_FLAG_GZIP | WINHTTP_DECOMPRESSION_FLAG_DEFLATE;
        WinHttpSetOption(session.Get(), WINHTTP_OPTION_DECOMPRESSION, &decompression, sizeof(decompression));

        InternetHandle connection(WinHttpConnect(session.Get(), kHost, INTERNET_DEFAULT_HTTPS_PORT, 0));
        if (!connection) return {false, 0, {}, Unreachable()};
        InternetHandle request(WinHttpOpenRequest(connection.Get(), L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
        if (!request) return {false, 0, {}, Unreachable()};
        // Wine pools connections across sessions, and the request after a decompressed response on a reused one fails with 12152.
        DWORD disabledFeatures = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_KEEP_ALIVE;
        WinHttpSetOption(request.Get(), WINHTTP_OPTION_DISABLE_FEATURE, &disabledFeatures, sizeof(disabledFeatures));

        constexpr wchar_t headers[] = L"Accept: application/json\r\n";
        if (!WinHttpSendRequest(request.Get(), headers, static_cast<DWORD>(-1L), WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) return {false, 0, {}, Unreachable()};
        if (!WinHttpReceiveResponse(request.Get(), nullptr)) return {false, 0, {}, Unreachable()};

        HttpResponse response;
        DWORD statusSize = sizeof(response.statusCode);
        if (!WinHttpQueryHeaders(request.Get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &response.statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX)) return {false, 0, {}, Unreachable()};
        response.retryAfter = RetryAfter(request.Get());

        for (;;) {
            DWORD available = 0;
            if (!WinHttpQueryDataAvailable(request.Get(), &available)) return {false, response.statusCode, {}, Unreachable()};
            if (available == 0) break;
            if (response.body.size() + available > kMaxResponseBytes) return {false, response.statusCode, {}, "Tempest Stats sent more than 16 MiB."};
            const size_t offset = response.body.size();
            response.body.resize(offset + available);
            DWORD read = 0;
            if (!WinHttpReadData(request.Get(), response.body.data() + offset, available, &read) || read == 0) return {false, response.statusCode, {}, Unreachable()};
            response.body.resize(offset + read);
        }

        if (response.statusCode == 429) {
            response.error = "Tempest Stats limits how often stats are read; trying again in " + std::to_string(std::max<long long>(1, response.retryAfter.count())) + " s.";
        } else if (response.statusCode < 200 || response.statusCode >= 300) {
            const std::string message = ErrorMessage(response.body);
            response.error = message.empty() ? "Tempest Stats answered HTTP " + std::to_string(response.statusCode) + "." : message;
        } else {
            response.ok = true;
        }
        return response;
    }

    const json* Field(const json& object, const char* name) {
        if (!object.is_object()) return nullptr;
        const auto found = object.find(name);
        return found == object.end() || found->is_null() ? nullptr : &*found;
    }

    std::string StringValue(const json& object, const char* name) {
        const json* value = Field(object, name);
        return value && value->is_string() ? value->get_ref<const json::string_t&>() : "";
    }

    int IntegerValue(const json& object, const char* name, int fallback = 0) {
        const json* value = Field(object, name);
        if (!value) return fallback;
        if (value->is_number_unsigned()) return static_cast<int>(std::min<std::uint64_t>(value->get<std::uint64_t>(), INT_MAX));
        if (value->is_number_integer()) return static_cast<int>(std::clamp<std::int64_t>(value->get<std::int64_t>(), INT_MIN, INT_MAX));
        return fallback;
    }

    std::uint64_t IdentifierValue(const json& object, const char* name) {
        const json* value = Field(object, name);
        return value && value->is_number_unsigned() ? value->get<std::uint64_t>() : 0;
    }

    bool BooleanValue(const json& object, const char* name) {
        const json* value = Field(object, name);
        return value && value->is_boolean() && value->get<bool>();
    }

    std::string DateOnly(std::string value) {
        if (value.size() >= 10 && value[4] == '-' && value[7] == '-') value.resize(10);
        return value;
    }

    std::string Fallback(std::string value, const char* fallback) {
        return value.empty() ? fallback : std::move(value);
    }

    // The site sends bare 32-bit ids; the game may hand out the full 64-bit ones.
    std::uint64_t BareId(const std::string& identifier) {
        return std::stoull(identifier) & 0xFFFFFFFFull;
    }

    PlayerProfileClient::QueuedGroup ParseQueuedGroup(const json* value) {
        PlayerProfileClient::QueuedGroup group;
        if (!value) return group;
        group.matches = IntegerValue(*value, "matches");
        group.wins = IntegerValue(*value, "wins");
        if (const json* accounts = Field(*value, "accounts"); accounts && accounts->is_array()) {
            for (const json& account : *accounts) {
                if (!account.is_object()) continue;
                const std::uint64_t playerId = IdentifierValue(account, "playerId");
                std::string name = StringValue(account, "name");
                if (name.empty()) name = "Player " + std::to_string(playerId);
                group.accounts.push_back({std::move(name), IntegerValue(account, "matches"), StringValue(account, "kind")});
            }
        }
        return group;
    }

    std::shared_ptr<const PlayerProfileClient::MarkDetails> ParseMarks(const json& value) {
        const json* reason = Field(value, "cheaterReason");
        const json* queued = Field(value, "queuedWith");
        if (!reason && !queued) return nullptr;
        auto marks = std::make_shared<PlayerProfileClient::MarkDetails>();
        if (reason) {
            marks->reports = IntegerValue(*reason, "reports");
            marks->reporters = IntegerValue(*reason, "reporters");
            marks->reportedMatches = IntegerValue(*reason, "matches");
            marks->flagged = BooleanValue(*reason, "flagged");
            if (const json* findings = Field(*reason, "findings"); findings && findings->is_array()) {
                for (const json& finding : *findings) {
                    if (finding.is_object()) marks->findings.push_back({StringValue(finding, "kind"), StringValue(finding, "level"), IntegerValue(finding, "count")});
                }
            }
        }
        if (queued) {
            marks->queuedDays = IntegerValue(*queued, "days");
            marks->withCheaters = ParseQueuedGroup(Field(*queued, "cheaters"));
            marks->withPossible = ParseQueuedGroup(Field(*queued, "possible"));
        }
        return marks;
    }

    Profile ParseProfile(const std::string& id, const json& value) {
        Profile profile;
        profile.id = id;
        profile.name = Fallback(StringValue(value, "name"), "Unknown");
        profile.avatarItemId = static_cast<unsigned>(std::max(0, IntegerValue(value, "avatarItemId")));
        profile.level = IntegerValue(value, "level");
        if (const json* totals = Field(value, "totals")) {
            profile.wins = IntegerValue(*totals, "wins");
            profile.losses = IntegerValue(*totals, "losses");
            profile.kills = IntegerValue(*totals, "kills", -1);
            profile.deaths = IntegerValue(*totals, "deaths", -1);
            profile.assists = IntegerValue(*totals, "assists", -1);
        }
        profile.hoursPlayed = IntegerValue(value, "playedSeconds") / 3600;
        profile.region = StringValue(value, "region");
        profile.platform = StringValue(value, "platform");
        profile.createdDate = DateOnly(StringValue(value, "accountCreated"));
        profile.lastUpdated = StringValue(value, "readAt");
        if (const json* rank = Field(value, "rank")) {
            profile.rankLeague = StringValue(*rank, "league");
            profile.rankTier = IntegerValue(*rank, "tierNumber");
            profile.rankPoints = IntegerValue(*rank, "points");
            profile.hasRankRecord = Field(*rank, "wins") && Field(*rank, "losses");
            profile.rankWins = IntegerValue(*rank, "wins");
            profile.rankLosses = IntegerValue(*rank, "losses");
        }
        profile.cheater = BooleanValue(value, "cheater");
        profile.shared = !profile.cheater && BooleanValue(value, "shared");
        profile.queuedWithCheaters = std::max(0, IntegerValue(value, "queuedWithCheaters"));
        profile.marks = ParseMarks(value);
        profile.privateProfile = BooleanValue(value, "private");
        return profile;
    }

    Match ParseMatch(const json& value) {
        Match match;
        match.id = std::to_string(IdentifierValue(value, "matchId"));
        match.date = DateOnly(StringValue(value, "endedAt"));
        match.queue = StringValue(value, "queue");
        match.map = StringValue(value, "map");
        match.champion = Fallback(StringValue(value, "champion"), "Unknown");
        match.won = BooleanValue(value, "won");
        match.kills = IntegerValue(value, "kills");
        match.deaths = IntegerValue(value, "deaths");
        match.assists = IntegerValue(value, "assists");
        match.damage = IntegerValue(value, "damage");
        match.durationSeconds = IntegerValue(value, "durationSeconds");
        match.hasScore = Field(value, "score") && Field(value, "enemyScore");
        match.score = IntegerValue(value, "score");
        match.opponentScore = IntegerValue(value, "enemyScore");
        return match;
    }

    MatchPlayer ParseMatchPlayer(const json& value) {
        MatchPlayer player;
        const std::uint64_t playerId = IdentifierValue(value, "playerId");
        // The site sends id 0 for a private profile nobody has named yet.
        player.privateProfile = playerId == 0 || BooleanValue(value, "privateProfile");
        if (playerId != 0) {
            player.id = std::to_string(playerId);
            player.name = Fallback(StringValue(value, "name"), "Unknown");
        }
        player.champion = Fallback(StringValue(value, "champion"), "Unknown");
        player.taskForce = IntegerValue(value, "taskForce");
        player.party = IntegerValue(value, "party");
        player.won = BooleanValue(value, "won");
        player.kills = IntegerValue(value, "kills");
        player.deaths = IntegerValue(value, "deaths");
        player.assists = IntegerValue(value, "assists");
        player.damage = IntegerValue(value, "damage");
        player.healing = IntegerValue(value, "healing");
        player.shielding = IntegerValue(value, "shielding");
        return player;
    }

    template<typename Value>
    TempestStats::Result<Value> Failure(HttpResponse response) {
        TempestStats::Result<Value> result;
        result.error = std::move(response.error);
        result.retryAfter = response.retryAfter;
        return result;
    }

    template<typename Value>
    TempestStats::Result<Value> Invalid() {
        TempestStats::Result<Value> result;
        result.error = "Tempest Stats sent an answer Wolper could not read.";
        return result;
    }
} // namespace

namespace TempestStats {
    bool IsNumericIdentifier(const std::string& identifier) {
        return !identifier.empty() && identifier.size() <= 19 && std::all_of(identifier.begin(), identifier.end(), [](char character) { return character >= '0' && character <= '9'; });
    }

    Result<std::vector<LobbyPlayer>> FetchLobby(const std::vector<std::string>& playerIds) {
        using Players = std::vector<LobbyPlayer>;
        std::wstring ids;
        std::unordered_map<std::uint64_t, std::string> requested;
        for (const std::string& playerId : playerIds) {
            if (!IsNumericIdentifier(playerId) || requested.size() == kLobbyPlayerLimit) continue;
            requested.emplace(BareId(playerId), playerId);
            if (!ids.empty()) ids += L',';
            ids.append(playerId.begin(), playerId.end());
        }
        if (requested.empty()) return {true};

        HttpResponse response = Get(std::wstring(kApi) + L"/lobby?ids=" + ids);
        if (!response.ok) return Failure<Players>(std::move(response));
        const json root = json::parse(response.body, nullptr, false);
        const json* players = Field(root, "players");
        if (!players || !players->is_array()) return Invalid<Players>();

        Result<Players> result{true};
        for (const json& value : *players) {
            const auto found = requested.find(IdentifierValue(value, "playerId"));
            if (found == requested.end()) continue;
            LobbyPlayer player;
            player.id = found->second;
            if (const json* profile = Field(value, "profile"); profile && profile->is_object()) {
                player.hasProfile = true;
                player.profile = ParseProfile(player.id, *profile);
            }
            if (const json* matches = Field(value, "matches"); matches && matches->is_array()) {
                player.hasMatches = true;
                player.matches.reserve(matches->size());
                for (const json& match : *matches) {
                    if (!match.is_object()) continue;
                    Match parsed = ParseMatch(match);
                    // Matches against bots (Siege, Onslaught, Team Deathmatch Training) are no player's history.
                    if (parsed.queue.find("Training") != std::string::npos) continue;
                    player.matches.push_back(std::move(parsed));
                }
            }
            player.error = player.hasProfile ? std::string{} : Fallback(StringValue(value, "error"), "Tempest Stats has no profile for this player.");
            result.value.push_back(std::move(player));
        }
        return result;
    }

    Result<std::unordered_set<std::string>> FetchCheaters() {
        using Cheaters = std::unordered_set<std::string>;
        Result<Cheaters> result{true};
        for (int page = 1, pages = 1; page <= pages; ++page) {
            HttpResponse response = Get(L"/stats/api/v1/cheaters?pageSize=200&page=" + std::to_wstring(page));
            if (!response.ok) return Failure<Cheaters>(std::move(response));
            const json root = json::parse(response.body, nullptr, false);
            const json* cheaters = Field(root, "items");
            if (!cheaters || !cheaters->is_array()) return Invalid<Cheaters>();
            for (const json& cheater : *cheaters) {
                result.value.insert(std::to_string(IdentifierValue(cheater, "playerId")));
            }
            pages = IntegerValue(root, "pages");
        }
        return result;
    }

    Result<MatchDetail> FetchMatchDetail(const std::string& matchId) {
        if (!IsNumericIdentifier(matchId)) return {false, {}, "Invalid match identifier."};
        HttpResponse response = Get(std::wstring(kApi) + L"/matches/" + std::wstring(matchId.begin(), matchId.end()));
        if (!response.ok) return Failure<MatchDetail>(std::move(response));
        const json root = json::parse(response.body, nullptr, false);
        if (!root.is_object()) return Invalid<MatchDetail>();
        // Only the players whose own history stored it: kept nowhere, so Try again asks the site anew.
        if (BooleanValue(root, "partial")) return {false, {}, "This match could not be fetched."};

        Result<MatchDetail> result{true};
        MatchDetail& detail = result.value;
        detail.id = matchId;
        detail.date = DateOnly(StringValue(root, "endedAt"));
        detail.queue = StringValue(root, "queue");
        detail.map = StringValue(root, "map");
        detail.durationSeconds = IntegerValue(root, "durationSeconds");
        detail.winningTaskForce = IntegerValue(root, "winningTaskForce");
        detail.hasScore = Field(root, "team1Score") && Field(root, "team2Score");
        detail.team1Score = IntegerValue(root, "team1Score");
        detail.team2Score = IntegerValue(root, "team2Score");
        if (const json* players = Field(root, "players"); players && players->is_array()) {
            detail.players.reserve(players->size());
            for (const json& value : *players) {
                if (value.is_object()) detail.players.push_back(ParseMatchPlayer(value));
            }
        }
        return result;
    }
} // namespace TempestStats
