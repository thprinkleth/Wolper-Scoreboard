#pragma once

#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace PlayerProfileClient {
    enum class FetchState {
        Idle,
        LoadingProfile,
        Ready,
        Failed,
    };

    enum class MatchDetailState {
        Idle,
        Loading,
        Ready,
        Failed,
    };

    // What the stats site shows publicly about a player's mark.
    struct ReportFinding {
        // Match Ledger's finding kind ("aim", "cooldown", ...) and level ("cheater", "suspicious").
        std::string kind;
        std::string level;
        // Reports that named it.
        int count = 0;
    };

    struct QueuedMate {
        std::string name;
        int matches = 0;
        // "cheater", "shared" or "suspected".
        std::string kind;
    };

    struct QueuedGroup {
        int matches = 0;
        int wins = 0;
        // The accounts queued with most, most first; at most three.
        std::vector<QueuedMate> accounts;
    };

    struct MarkDetails {
        // Why a cheater is one: confirmed reports (0 for an account only the admins flagged).
        int reports = 0;
        int reporters = 0;
        int reportedMatches = 0;
        std::vector<ReportFinding> findings;
        bool flagged = false;
        // Whom a player queued with in the last queuedDays days.
        int queuedDays = 0;
        QueuedGroup withCheaters;
        QueuedGroup withPossible;
    };

    struct Profile {
        std::string id;
        std::string name;
        // 0 is the game's default avatar.
        unsigned avatarItemId = 0;
        int level = 0;
        int wins = 0;
        int losses = 0;
        int kills = -1;
        int deaths = -1;
        int assists = -1;
        int hoursPlayed = 0;
        std::string region;
        std::string platform;
        std::string createdDate;
        std::string lastUpdated;
        // The ranked league played last. Tiers count from Bronze V (1) to Grandmaster (27); 0 is unranked.
        std::string rankLeague;
        int rankTier = 0;
        int rankPoints = 0;
        bool hasRankRecord = false;
        int rankWins = 0;
        int rankLosses = 0;
        bool cheater = false;
        // An account a cheater plays on besides its owner; never set together with cheater.
        bool shared = false;
        // Stored matches in the last 90 days with a cheater in the player's party; the site sends 10 and up, else 0.
        int queuedWithCheaters = 0;
        // Null from a site that does not send them yet.
        std::shared_ptr<const MarkDetails> marks;
        bool privateProfile = false;
    };

    struct Match {
        std::string id;
        std::string date;
        std::string queue;
        std::string map;
        std::string champion;
        bool won = false;
        int kills = 0;
        int deaths = 0;
        int assists = 0;
        int damage = 0;
        int durationSeconds = 0;
        bool hasScore = false;
        int score = 0;
        int opponentScore = 0;
    };

    struct MatchPlayer {
        // Both empty for a private profile nobody has named yet.
        std::string id;
        std::string name;
        // The game hid this player from the match; the id and name, when set, come from their own match history.
        bool privateProfile = false;
        // From the player's own profile once a lobby read has fetched it; match data does not carry them.
        bool cheater = false;
        bool shared = false;
        int queuedWithCheaters = 0;
        std::shared_ptr<const MarkDetails> marks;
        std::string champion;
        int taskForce = 0;
        int party = 0;
        bool won = false;
        int kills = 0;
        int deaths = 0;
        int assists = 0;
        int damage = 0;
        int healing = 0;
        int shielding = 0;
    };

    struct MatchDetail {
        std::string id;
        std::string date;
        std::string queue;
        std::string map;
        int durationSeconds = 0;
        // Only Siege and Ranked matches stored with their result have one.
        bool hasScore = false;
        int team1Score = 0;
        int team2Score = 0;
        int winningTaskForce = 0;
        std::vector<MatchPlayer> players;
    };

    struct Snapshot {
        std::string playerId;
        std::string playerName;
        FetchState state = FetchState::Idle;
        bool hasProfile = false;
        Profile profile;
        std::vector<Match> matches;
        std::string error;
        bool updating = false;
        std::string updateError;
        std::string selectedMatchId;
        MatchDetailState matchDetailState = MatchDetailState::Idle;
        MatchDetail matchDetail;
        std::string matchDetailError;
    };

    struct PrefetchStats {
        int profilesCached = 0;
        int total = 0;
    };

    struct ProfileSummary {
        int level = 0;
        int wins = 0;
        int losses = 0;
        int kills = -1;
        int deaths = -1;
        int assists = -1;
        // As in Profile.
        int rankTier = 0;
        std::string platform;
        bool cheater = false;
        bool privateProfile = false;
        bool shared = false;
        int queuedWithCheaters = 0;
        std::shared_ptr<const MarkDetails> marks;
    };

    struct RosterSnapshot {
        PrefetchStats prefetch;
        std::unordered_map<std::string, ProfileSummary> profiles;
    };

    void UpdatePrefetchRoster(const std::vector<std::string>& playerIds, bool draft);
    void ResetPrefetchRoster();
    std::shared_ptr<const RosterSnapshot> GetRosterSnapshot();
    // Reads the site's cheater list again; the last one stays in use until then. It names a
    // cheater at once, where a player's own read takes seconds or waits for the site's next one.
    void RefreshCheaters();
    bool IsListedCheater(const std::string& playerId);
    void Select(std::string playerId, std::string playerName);
    void ClearSelection();
    void Retry();
    // Seconds until the site allows the next lobby read, while one is waiting for it; otherwise 0.
    int SecondsUntilNextRead();
    void SelectMatch(std::string matchId);
    void ClearMatchSelection();
    void RetryMatch();
    std::shared_ptr<const Snapshot> GetSnapshot();
} // namespace PlayerProfileClient
