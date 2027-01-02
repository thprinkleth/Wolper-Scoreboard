#include "DraftRoster.h"

#include <algorithm>
#include <cstdint>
#include <cwchar>
#include <optional>
#include <string>
#include <unordered_set>
#include <utility>

#include "src/Features/DraftLobby.h"
#include "src/Features/DraftPicks.h"
#include "src/Features/PlayerProfileClient.h"
#include "src/Features/ScoreboardFormat.h"
#include "src/Features/ScoreboardMute.h"
#include "src/Game/GameContext.h"
#include "src/Game/LobbyUpdates.h"
#include "src/Game/MatchMessages.h"

namespace {
    struct Roster {
        bool known = false;
        int matchId = 0;
        std::unordered_set<std::string> playerIds;
    };

    Roster g_roster;
    // The game keeps an ended lobby's members until the next lobby update
    // replaces them, which can come after the next queue pop. The game's own
    // match id can already be the new match's by then; the last lobby update's
    // is not.
    int g_endedMatchId = 0;
    std::uint64_t g_endedLobbyId = 0;

    // Adds the lobby's members and returns its match id, or 0 without a lobby.
    int CollectMembers(Scoreboard::Snapshot& snapshot) {
        auto* hud = GameContext::LocalController ? static_cast<ATgClientHUD*>(GameContext::LocalController->myHUD) : nullptr;
        if (!hud || !hud->IsA(ATgLobbyHUD::StaticClass()) || !hud->m_pMovie || !hud->m_pMovie->m_UIDataManager || !hud->m_pMovie->m_UIDataManager->m_Match) {
            return 0;
        }

        const UUIDataManager* data = hud->m_pMovie->m_UIDataManager;
        UUIData_Match* match = data->m_Match;
        const std::uint64_t lobbyId = LobbyUpdates::LobbyId();
        if (lobbyId != 0 && lobbyId == g_endedLobbyId) return 0;
        if (match->dwMatchId.A != 0 && match->dwMatchId.A == g_endedMatchId) return 0;
        snapshot.players.reserve(match->MatchMembers.Num());
        std::unordered_set<int> seenPlayerIds;
        std::unordered_set<int> seenBotIds;
        for (int index = 0; index < match->MatchMembers.Num(); ++index) {
            if (!match->MatchMembers.IsValidIndex(index)) continue;
            UUIData_MatchMember* member = match->MatchMembers[index];
            if (!member) continue;
            const int playerId = member->m_dwPlayerId.A;
            const int botId = member->m_dwBotId.A;
            const bool isBot = playerId <= 0;
            if (isBot ? botId == 0 || !seenBotIds.insert(botId).second : !seenPlayerIds.insert(playerId).second) continue;

            UUIDataPlayer* playerData = member->pPlayerData;
            const wchar_t* memberName = member->m_sName.IsValid() ? member->m_sName.c_str() : nullptr;
            const wchar_t* resolvedName = playerData && playerData->m_sName.IsValid() ? playerData->m_sName.c_str() : memberName;

            Scoreboard::PlayerEntry entry;
            if (!isBot) {
                const std::optional<LobbyUpdates::Member> lobby = LobbyUpdates::Details(playerId);
                // The game's members can still be the ended lobby's for a
                // moment after the new lobby update.
                if (!lobby && lobbyId != 0) continue;
                entry.playerId = std::to_string(playerId);
                entry.lobby = lobby.value_or(LobbyUpdates::Member{});
                entry.level = entry.lobby.level;
            }
            entry.name = ScoreboardFormat::Utf8(resolvedName, "Unknown");
            entry.isLocal = playerData && playerData->bIsSelf;
            const std::optional<bool> lobbyAlly = MatchMessages::IsAlly(member);
            const bool namedLikeAlly = playerData && playerData->m_sName.IsValid() && memberName && std::wcscmp(playerData->m_sName.c_str(), memberName) == 0;
            entry.isAlly = entry.isLocal || lobbyAlly.value_or(namedLikeAlly);
            entry.isBot = isBot;
            if (!isBot && resolvedName) ScoreboardMute::UpdatePlayer(entry, SDK::FString(resolvedName), playerId);
            entry.champion = DraftPicks::Champion(data, member, entry.isLocal || lobbyAlly.value_or(false));
            entry.championPending = !entry.champion.empty() && !DraftLobby::IsLockedIn(member).value_or(true);
            entry.championUnrevealed = !entry.isAlly && !(member->m_pSelectedChamp && member->m_pSelectedChamp->m_pChampion);
            snapshot.players.push_back(std::move(entry));
        }
        return match->dwMatchId.A;
    }

    // A new lobby or a member who left drops the prefetch roster and the
    // selected profile, so nothing stale carries over.
    void SynchronizePrefetch(const Scoreboard::Snapshot& snapshot, int matchId) {
        if (snapshot.players.empty()) return;

        std::unordered_set<std::string> currentPlayerIds;
        currentPlayerIds.reserve(snapshot.players.size());
        for (const Scoreboard::PlayerEntry& player : snapshot.players) {
            if (!player.playerId.empty()) currentPlayerIds.insert(player.playerId);
        }
        if (currentPlayerIds.empty()) return;

        const bool matchChanged = g_roster.known && matchId != g_roster.matchId;
        const bool playerLeft = std::any_of(g_roster.playerIds.begin(), g_roster.playerIds.end(), [&currentPlayerIds](const std::string& playerId) { return !currentPlayerIds.contains(playerId); });
        if (matchChanged || playerLeft) {
            PlayerProfileClient::ClearSelection();
            PlayerProfileClient::ResetPrefetchRoster();
        }
        g_roster = {true, matchId, std::move(currentPlayerIds)};
    }
} // namespace

namespace DraftRoster {
    void EnsureInstalled() {
        DraftPicks::EnsureInstalled();
    }

    void Collect(Scoreboard::Snapshot& snapshot) {
        const int matchId = CollectMembers(snapshot);
        SynchronizePrefetch(snapshot, matchId);
    }

    void Reset() {
        g_roster = {};
    }

    void EndMatch() {
        if (g_roster.known && g_roster.matchId != 0) g_endedMatchId = g_roster.matchId;
        if (const std::uint64_t lobbyId = LobbyUpdates::LobbyId()) g_endedLobbyId = lobbyId;
    }
} // namespace DraftRoster
