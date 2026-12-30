#pragma once

#include <chrono>
#include <string>
#include <unordered_set>
#include <vector>

#include "PlayerProfileClient.h"

// stats.lowrezstudio.com's Wolper API: no sign-in, limited per address by the site.
namespace TempestStats {
    // The site answers one lobby read per address in this long, counted from the read.
    constexpr std::chrono::seconds kLobbyInterval{60};
    constexpr size_t kLobbyPlayerLimit = 12;

    template<typename Value>
    struct Result {
        bool ok = false;
        Value value{};
        std::string error;
        // Set when the site refused the read until then.
        std::chrono::seconds retryAfter{0};
    };

    struct LobbyPlayer {
        std::string id;
        bool hasProfile = false;
        PlayerProfileClient::Profile profile;
        bool hasMatches = false;
        std::vector<PlayerProfileClient::Match> matches;
        std::string error;
    };

    // Guards against injecting arbitrary text into a request path.
    bool IsNumericIdentifier(const std::string& identifier);

    // Up to kLobbyPlayerLimit players' profiles and match histories in one request.
    Result<std::vector<LobbyPlayer>> FetchLobby(const std::vector<std::string>& playerIds);
    // The ids of every cheater the site lists publicly.
    Result<std::unordered_set<std::string>> FetchCheaters();
    Result<PlayerProfileClient::MatchDetail> FetchMatchDetail(const std::string& matchId);
} // namespace TempestStats
