#include "PlayerProfileClient.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "TempestStatsApi.h"

namespace {
    using Clock = std::chrono::steady_clock;
    using PlayerProfileClient::FetchState;
    using PlayerProfileClient::Match;
    using PlayerProfileClient::MatchDetail;
    using PlayerProfileClient::MatchDetailState;
    using PlayerProfileClient::ProfileSummary;
    using PlayerProfileClient::RosterSnapshot;
    using PlayerProfileClient::Snapshot;
    using TempestStats::LobbyPlayer;

    // Outlasts a draft and match, so the roster reset at match end reads nobody again.
    constexpr auto kPlayerMaxAge = std::chrono::minutes(30);
    constexpr auto kFailedPlayerMaxAge = std::chrono::minutes(5);
    // Opening a player shows the cached read and reads them again once it is older than the site keeps its own.
    constexpr auto kOpenedPlayerMaxAge = std::chrono::minutes(3);
    constexpr size_t kFullLobby = 10;
    // The local player can be listed seconds before the rest, and a read for them alone would keep
    // the others waiting for the site's next one. So players of a lobby that is not full, and private
    // players asked for again only so the site sees them in it, join the next read and go without it
    // after this long.
    constexpr auto kPatientWait = std::chrono::seconds(10);
    // A little past the site's window, so a read never arrives early and is refused.
    constexpr auto kLobbyInterval = TempestStats::kLobbyInterval + std::chrono::seconds(2);
    constexpr size_t kPlayerCacheLimit = 64;
    constexpr size_t kMatchDetailCacheLimit = 128;

    bool ApplyMatchScore(Match& match, const MatchDetail& detail) {
        if (match.id != detail.id || !detail.hasScore || (detail.winningTaskForce != 1 && detail.winningTaskForce != 2)) {
            return false;
        }
        const int winnerScore = detail.winningTaskForce == 1 ? detail.team1Score : detail.team2Score;
        const int loserScore = detail.winningTaskForce == 1 ? detail.team2Score : detail.team1Score;
        match.hasScore = true;
        match.score = match.won ? winnerScore : loserScore;
        match.opponentScore = match.won ? loserScore : winnerScore;
        return true;
    }

    bool ContainsMatch(const Snapshot& snapshot, const std::string& matchId) {
        return std::any_of(snapshot.matches.begin(), snapshot.matches.end(), [&matchId](const Match& match) { return match.id == matchId; });
    }

    template<typename Value>
    class BoundedCache {
    public:
        explicit BoundedCache(const size_t limit) : limit_(limit) {}

        [[nodiscard]] const Value* Find(const std::string& key) const {
            const auto found = values_.find(key);
            return found == values_.end() ? nullptr : &found->second;
        }

        [[nodiscard]] std::unordered_map<std::string, Value>& Values() {
            return values_;
        }

        void Store(const std::string& key, Value value) {
            if (!values_.contains(key)) order_.push_back(key);
            values_.insert_or_assign(key, std::move(value));
            while (values_.size() > limit_ && !order_.empty()) {
                values_.erase(order_.front());
                order_.pop_front();
            }
        }

    private:
        size_t limit_ = 0;
        std::unordered_map<std::string, Value> values_;
        std::deque<std::string> order_;
    };

    struct CachedPlayer {
        LobbyPlayer read;
        Clock::time_point readAt;

        [[nodiscard]] bool IsFresh(const Clock::time_point now, const Clock::duration maxAge = kPlayerMaxAge) const {
            return now - readAt < (read.hasProfile ? maxAge : std::min<Clock::duration>(maxAge, kFailedPlayerMaxAge));
        }
    };

    class Client {
    public:
        Client() : players_(kPlayerCacheLimit), matchDetails_(kMatchDetailCacheLimit) {
            selection_.store(std::make_shared<const Snapshot>(), std::memory_order_release);
            rosterSnapshot_.store(std::make_shared<const RosterSnapshot>(), std::memory_order_release);
        }

        ~Client() {
            {
                std::scoped_lock lock(mutex_);
                stopping_ = true;
            }
            lobbyWake_.notify_all();
            matchWake_.notify_all();
            if (lobbyWorker_.joinable()) lobbyWorker_.join();
            if (matchWorker_.joinable()) matchWorker_.join();
        }

        Client(const Client&) = delete;
        Client& operator=(const Client&) = delete;

        void UpdateRoster(const std::vector<std::string>& playerIds, const bool draft) {
            {
                std::scoped_lock lock(mutex_);
                if (stopping_) return;

                const Clock::time_point now = Clock::now();
                bool rosterChanged = false;
                for (const std::string& playerId : playerIds) {
                    if (!TempestStats::IsNumericIdentifier(playerId)) continue;
                    const bool joined = roster_.insert(playerId).second;
                    rosterChanged = joined || rosterChanged;
                    const CachedPlayer* cached = players_.Find(playerId);
                    if (cached && cached->IsFresh(now)) {
                        // Tempest Stats names a private player's seat in a match only after a lobby read
                        // names them for that match, so a new draft asks for them again; the roster
                        // refilled after a match ends is no new lobby.
                        if (draft && joined && cached->read.profile.privateProfile) QueuePatientLocked(playerId, now);
                    } else if (playerIds.size() < kFullLobby) {
                        QueuePatientLocked(playerId, now);
                    } else {
                        QueueLocked(playerId, false);
                    }
                }
                if (rosterChanged) PublishRosterSnapshotLocked();
            }
            lobbyWake_.notify_all();
        }

        void ResetRoster() {
            std::scoped_lock lock(mutex_);
            roster_.clear();
            const std::shared_ptr<const Snapshot> current = Selection();
            std::erase_if(wanted_, [&current](const std::string& playerId) { return !current || playerId != current->playerId; });
            std::erase_if(patient_, [this](const std::string& playerId) { return !IsWantedLocked(playerId); });
            PublishRosterSnapshotLocked();
        }

        void RefreshCheaters() {
            {
                std::scoped_lock lock(mutex_);
                if (stopping_) return;
                cheatersWanted_ = true;
                EnsureWorkersLocked();
            }
            matchWake_.notify_all();
        }

        bool IsListedCheater(const std::string& playerId) const {
            std::scoped_lock lock(mutex_);
            return cheaters_.contains(playerId);
        }

        std::shared_ptr<const RosterSnapshot> RosterView() const {
            return rosterSnapshot_.load(std::memory_order_acquire);
        }

        std::shared_ptr<const Snapshot> Selection() const {
            return selection_.load(std::memory_order_acquire);
        }

        void Select(std::string playerId, std::string playerName, bool retry) {
            {
                std::scoped_lock lock(mutex_);
                const std::shared_ptr<const Snapshot> current = Selection();
                if (!retry && current && current->playerId == playerId && current->state != FetchState::Failed) {
                    return;
                }

                BeginSelectionLocked();
                auto next = std::make_shared<Snapshot>();
                next->playerId = playerId;
                next->playerName = std::move(playerName);
                if (!TempestStats::IsNumericIdentifier(playerId)) {
                    next->state = FetchState::Failed;
                    next->error = "The game did not provide a valid player ID.";
                } else {
                    const CachedPlayer* cached = players_.Find(playerId);
                    if (cached) ApplyPlayerLocked(*next, cached->read);
                    if (retry || !cached || !cached->IsFresh(Clock::now(), kOpenedPlayerMaxAge)) {
                        QueueLocked(playerId, true);
                        if (next->hasProfile) {
                            next->updating = true;
                        } else {
                            next->state = FetchState::LoadingProfile;
                            next->error.clear();
                        }
                    }
                }
                selection_.store(std::move(next), std::memory_order_release);
            }
            lobbyWake_.notify_all();
        }

        void ClearSelection() {
            std::scoped_lock lock(mutex_);
            BeginSelectionLocked();
            selection_.store(std::make_shared<const Snapshot>(), std::memory_order_release);
        }

        void Retry() {
            const std::shared_ptr<const Snapshot> snapshot = Selection();
            if (!snapshot || snapshot->playerId.empty()) return;
            Select(snapshot->playerId, snapshot->playerName, true);
        }

        int SecondsUntilNextRead() const {
            std::scoped_lock lock(mutex_);
            if (wanted_.empty()) return 0;
            const auto wait = NextReadAtLocked() - Clock::now();
            return static_cast<int>(std::max<std::int64_t>(0, std::chrono::ceil<std::chrono::seconds>(wait).count()));
        }

        void SelectMatch(std::string matchId, bool retry) {
            if (!TempestStats::IsNumericIdentifier(matchId)) return;
            {
                std::scoped_lock lock(mutex_);
                const std::shared_ptr<const Snapshot> current = Selection();
                if (!current || current->state != FetchState::Ready || !current->hasProfile || !ContainsMatch(*current, matchId)) {
                    return;
                }
                if (!retry && current->selectedMatchId == matchId && current->matchDetailState != MatchDetailState::Failed) {
                    return;
                }

                ++matchGeneration_;
                const MatchDetail* cached = retry ? nullptr : matchDetails_.Find(matchId);
                pendingMatch_.reset();
                if (!cached) {
                    pendingMatch_ = matchId;
                    EnsureWorkersLocked();
                }
                ReviseSelectionLocked(*current, [&](Snapshot& next) {
                    next.selectedMatchId = matchId;
                    next.matchDetail = cached ? *cached : MatchDetail{};
                    next.matchDetailError.clear();
                    next.matchDetailState = cached ? MatchDetailState::Ready : MatchDetailState::Loading;
                    if (cached) MarkCheatersLocked(next.matchDetail);
                });
                if (cached) QueueMatchPlayersLocked(*cached);
            }
            matchWake_.notify_all();
        }

        void ClearMatchSelection() {
            std::scoped_lock lock(mutex_);
            const std::shared_ptr<const Snapshot> current = Selection();
            if (!current || current->selectedMatchId.empty()) return;

            ++matchGeneration_;
            pendingMatch_.reset();
            ReviseSelectionLocked(*current, [](Snapshot& next) {
                next.selectedMatchId.clear();
                next.matchDetailState = MatchDetailState::Idle;
                next.matchDetail = {};
                next.matchDetailError.clear();
            });
        }

    private:
        void EnsureWorkersLocked() {
            if (workersStarted_) return;
            workersStarted_ = true;
            lobbyWorker_ = std::thread([this] { RunLobbyReads(); });
            matchWorker_ = std::thread([this] { RunMatchReads(); });
        }

        bool IsWantedLocked(const std::string& playerId) const {
            return std::find(wanted_.begin(), wanted_.end(), playerId) != wanted_.end();
        }

        // A click goes to the front of the next read; roster players join its end.
        bool QueueLocked(const std::string& playerId, bool first) {
            EnsureWorkersLocked();
            if (inFlight_.contains(playerId)) return false;
            patient_.erase(playerId);
            const auto queued = std::find(wanted_.begin(), wanted_.end(), playerId);
            if (!first) {
                if (queued != wanted_.end()) return false;
                wanted_.push_back(playerId);
                return true;
            }
            if (queued != wanted_.end()) wanted_.erase(queued);
            wanted_.push_front(playerId);
            return true;
        }

        void QueuePatientLocked(const std::string& playerId, const Clock::time_point now) {
            if (IsWantedLocked(playerId) || !QueueLocked(playerId, false)) return;
            if (patient_.empty()) patientDueAt_ = now + kPatientWait;
            patient_.insert(playerId);
        }

        Clock::time_point NextReadAtLocked() const {
            return patient_.size() == wanted_.size() ? std::max(nextReadAt_, patientDueAt_) : nextReadAt_;
        }

        // Match data names no cheaters, so the open match's players are flagged from their
        // own cached profiles; those not read lately join the next lobby read.
        bool MarkCheatersLocked(MatchDetail& detail) {
            bool changed = false;
            for (PlayerProfileClient::MatchPlayer& player : detail.players) {
                const CachedPlayer* cached = players_.Find(player.id);
                const PlayerProfileClient::Profile* profile = cached && cached->read.hasProfile ? &cached->read.profile : nullptr;
                const bool cheater = profile && profile->cheater;
                const bool shared = profile && profile->shared;
                const int queuedWithCheaters = profile ? profile->queuedWithCheaters : 0;
                std::shared_ptr<const PlayerProfileClient::MarkDetails> marks = profile ? profile->marks : nullptr;
                changed = changed || cheater != player.cheater || shared != player.shared || queuedWithCheaters != player.queuedWithCheaters || marks != player.marks;
                player.cheater = cheater;
                player.shared = shared;
                player.queuedWithCheaters = queuedWithCheaters;
                player.marks = std::move(marks);
            }
            return changed;
        }

        void QueueMatchPlayersLocked(const MatchDetail& detail) {
            const Clock::time_point now = Clock::now();
            for (const PlayerProfileClient::MatchPlayer& player : detail.players) {
                if (!TempestStats::IsNumericIdentifier(player.id)) continue;
                const CachedPlayer* cached = players_.Find(player.id);
                if (!cached || !cached->IsFresh(now)) QueueLocked(player.id, false);
            }
            lobbyWake_.notify_all();
        }

        void RefreshOpenMatchCheatersLocked() {
            const std::shared_ptr<const Snapshot> current = Selection();
            if (!current || current->matchDetailState != MatchDetailState::Ready) return;
            MatchDetail detail = current->matchDetail;
            if (!MarkCheatersLocked(detail)) return;
            ReviseSelectionLocked(*current, [&detail](Snapshot& next) { next.matchDetail = std::move(detail); });
        }

        void BeginSelectionLocked() {
            ++matchGeneration_;
            pendingMatch_.reset();
        }

        template<typename Revise>
        void ReviseSelectionLocked(const Snapshot& current, Revise&& revise) {
            auto next = std::make_shared<Snapshot>(current);
            revise(*next);
            selection_.store(std::move(next), std::memory_order_release);
        }

        void PublishRosterSnapshotLocked() {
            auto view = std::make_shared<RosterSnapshot>();
            view->prefetch.total = static_cast<int>(roster_.size());
            for (const std::string& playerId : roster_) {
                const CachedPlayer* cached = players_.Find(playerId);
                if (!cached) continue;
                ++view->prefetch.profilesCached;
                if (!cached->read.hasProfile) continue;
                const PlayerProfileClient::Profile& value = cached->read.profile;
                view->profiles.emplace(playerId, ProfileSummary{value.level, value.wins, value.losses, value.kills, value.deaths, value.assists, value.rankTier, value.platform, value.cheater, value.privateProfile, value.shared, value.queuedWithCheaters, value.marks});
            }
            rosterSnapshot_.store(std::move(view), std::memory_order_release);
        }

        void ApplyCachedScoresLocked(std::vector<Match>& matches) const {
            for (Match& match : matches) {
                if (const MatchDetail* detail = matchDetails_.Find(match.id)) ApplyMatchScore(match, *detail);
            }
        }

        void ApplyPlayerLocked(Snapshot& next, const LobbyPlayer& read) const {
            next.error.clear();
            if (!read.hasProfile) {
                next.hasProfile = false;
                next.state = FetchState::Failed;
                next.error = read.error;
                return;
            }
            next.hasProfile = true;
            next.profile = read.profile;
            if (!read.hasMatches) {
                next.state = FetchState::Failed;
                next.error = "Tempest Stats could not read this player's match history.";
                next.matches.clear();
                return;
            }
            next.state = FetchState::Ready;
            next.matches = read.matches;
            ApplyCachedScoresLocked(next.matches);
        }

        void FinishLobbyReadLocked(const std::vector<std::string>& batch, const std::string& error, bool refused) {
            const std::shared_ptr<const Snapshot> current = Selection();
            if (!current || std::find(batch.begin(), batch.end(), current->playerId) == batch.end()) return;

            const CachedPlayer* cached = players_.Find(current->playerId);
            ReviseSelectionLocked(*current, [&](Snapshot& next) {
                // A refusal is queued again for when the site allows it, so it is still loading.
                if (refused) {
                    next.updating = next.hasProfile;
                    if (!next.hasProfile) {
                        next.state = FetchState::LoadingProfile;
                        next.error.clear();
                    }
                    return;
                }
                next.updating = false;
                if (error.empty() && cached) {
                    next.updateError.clear();
                    ApplyPlayerLocked(next, cached->read);
                } else if (next.hasProfile) {
                    next.updateError = error;
                } else {
                    next.state = FetchState::Failed;
                    next.error = error;
                }
            });
        }

        void RunLobbyReads() {
            for (;;) {
                std::vector<std::string> batch;
                {
                    std::unique_lock lock(mutex_);
                    for (;;) {
                        if (stopping_) return;
                        if (wanted_.empty()) {
                            lobbyWake_.wait(lock);
                            continue;
                        }
                        const Clock::time_point due = NextReadAtLocked();
                        if (Clock::now() >= due) break;
                        lobbyWake_.wait_until(lock, due);
                    }
                    const size_t count = std::min(wanted_.size(), TempestStats::kLobbyPlayerLimit);
                    batch.assign(wanted_.begin(), wanted_.begin() + static_cast<std::ptrdiff_t>(count));
                    wanted_.erase(wanted_.begin(), wanted_.begin() + static_cast<std::ptrdiff_t>(count));
                    inFlight_.insert(batch.begin(), batch.end());
                    for (const std::string& playerId : batch) {
                        patient_.erase(playerId);
                    }
                    nextReadAt_ = Clock::now() + kLobbyInterval;
                }

                TempestStats::Result<std::vector<LobbyPlayer>> result = TempestStats::FetchLobby(batch);

                std::scoped_lock lock(mutex_);
                for (const std::string& playerId : batch) {
                    inFlight_.erase(playerId);
                }
                const Clock::time_point now = Clock::now();
                if (result.retryAfter.count() > 0) nextReadAt_ = now + result.retryAfter + std::chrono::seconds(1);
                if (result.ok) {
                    std::unordered_set<std::string> answered;
                    for (LobbyPlayer& player : result.value) {
                        // A copy: moving the player into the cache entry empties its id.
                        const std::string playerId = player.id;
                        answered.insert(playerId);
                        players_.Store(playerId, CachedPlayer{std::move(player), now});
                    }
                    for (const std::string& playerId : batch) {
                        if (answered.contains(playerId)) continue;
                        players_.Store(playerId, CachedPlayer{LobbyPlayer{playerId, false, {}, false, {}, "Tempest Stats has no profile for this player."}, now});
                    }
                } else {
                    // Asked again with the next read, ahead of anyone queued since.
                    const std::shared_ptr<const Snapshot> current = Selection();
                    for (auto playerId = batch.rbegin(); playerId != batch.rend(); ++playerId) {
                        if (roster_.contains(*playerId) || (current && current->playerId == *playerId)) QueueLocked(*playerId, true);
                    }
                }
                PublishRosterSnapshotLocked();
                FinishLobbyReadLocked(batch, result.ok ? std::string{} : result.error, !result.ok && result.retryAfter.count() > 0);
                RefreshOpenMatchCheatersLocked();
            }
        }

        // Reads the cheater list too: neither counts towards the site's lobby reads.
        void RunMatchReads() {
            for (;;) {
                std::string matchId;
                std::uint64_t generation = 0;
                {
                    std::unique_lock lock(mutex_);
                    matchWake_.wait(lock, [this] { return stopping_ || pendingMatch_.has_value() || cheatersWanted_; });
                    if (stopping_) return;
                    if (!pendingMatch_) {
                        cheatersWanted_ = false;
                        lock.unlock();
                        TempestStats::Result<std::unordered_set<std::string>> cheaters = TempestStats::FetchCheaters();
                        lock.lock();
                        if (cheaters.ok) cheaters_ = std::move(cheaters.value);
                        continue;
                    }
                    matchId = std::move(*pendingMatch_);
                    pendingMatch_.reset();
                    generation = matchGeneration_;
                }

                TempestStats::Result<MatchDetail> result = TempestStats::FetchMatchDetail(matchId);

                std::scoped_lock lock(mutex_);
                if (result.ok) {
                    matchDetails_.Store(matchId, result.value);
                    for (auto& [playerId, player] : players_.Values()) {
                        for (Match& match : player.read.matches) {
                            ApplyMatchScore(match, result.value);
                        }
                    }
                }

                const std::shared_ptr<const Snapshot> current = Selection();
                if (!current) continue;
                const bool isOpenMatch = generation == matchGeneration_ && current->selectedMatchId == matchId;
                auto next = std::make_shared<Snapshot>(*current);
                bool scoreChanged = false;
                if (result.ok) {
                    for (Match& match : next->matches) {
                        scoreChanged = ApplyMatchScore(match, result.value) || scoreChanged;
                    }
                }
                if (isOpenMatch) {
                    if (result.ok) {
                        next->matchDetailState = MatchDetailState::Ready;
                        next->matchDetail = std::move(result.value);
                        next->matchDetailError.clear();
                        MarkCheatersLocked(next->matchDetail);
                        QueueMatchPlayersLocked(next->matchDetail);
                    } else {
                        next->matchDetailState = MatchDetailState::Failed;
                        next->matchDetailError = std::move(result.error);
                    }
                } else if (!scoreChanged) {
                    continue;
                }
                selection_.store(std::move(next), std::memory_order_release);
            }
        }

        mutable std::mutex mutex_;
        std::condition_variable lobbyWake_;
        std::condition_variable matchWake_;
        std::thread lobbyWorker_;
        std::thread matchWorker_;
        bool workersStarted_ = false;
        bool stopping_ = false;

        BoundedCache<CachedPlayer> players_;
        BoundedCache<MatchDetail> matchDetails_;
        std::unordered_set<std::string> roster_;
        // Players waiting for the next lobby read, in the order they go out.
        std::deque<std::string> wanted_;
        // The queued players a read is not started for yet (kPatientWait).
        std::unordered_set<std::string> patient_;
        Clock::time_point patientDueAt_;
        std::unordered_set<std::string> inFlight_;
        Clock::time_point nextReadAt_;
        std::optional<std::string> pendingMatch_;
        std::uint64_t matchGeneration_ = 0;
        bool cheatersWanted_ = false;
        std::unordered_set<std::string> cheaters_;

        std::atomic<std::shared_ptr<const Snapshot>> selection_;
        std::atomic<std::shared_ptr<const RosterSnapshot>> rosterSnapshot_;
    };

    Client& Instance() {
        static Client instance;
        return instance;
    }
} // namespace

namespace PlayerProfileClient {
    void UpdatePrefetchRoster(const std::vector<std::string>& playerIds, const bool draft) {
        Instance().UpdateRoster(playerIds, draft);
    }

    void ResetPrefetchRoster() {
        Instance().ResetRoster();
    }

    std::shared_ptr<const RosterSnapshot> GetRosterSnapshot() {
        return Instance().RosterView();
    }

    void RefreshCheaters() {
        Instance().RefreshCheaters();
    }

    bool IsListedCheater(const std::string& playerId) {
        return Instance().IsListedCheater(playerId);
    }

    void Select(std::string playerId, std::string playerName) {
        Instance().Select(std::move(playerId), std::move(playerName), false);
    }

    void ClearSelection() {
        Instance().ClearSelection();
    }

    void Retry() {
        Instance().Retry();
    }

    int SecondsUntilNextRead() {
        return Instance().SecondsUntilNextRead();
    }

    void SelectMatch(std::string matchId) {
        Instance().SelectMatch(std::move(matchId), false);
    }

    void ClearMatchSelection() {
        Instance().ClearMatchSelection();
    }

    void RetryMatch() {
        const std::shared_ptr<const Snapshot> snapshot = Instance().Selection();
        if (!snapshot || snapshot->selectedMatchId.empty()) return;
        Instance().SelectMatch(snapshot->selectedMatchId, true);
    }

    std::shared_ptr<const Snapshot> GetSnapshot() {
        return Instance().Selection();
    }
} // namespace PlayerProfileClient
