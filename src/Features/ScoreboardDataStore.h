#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "src/Game/LobbyUpdates.h"

namespace PlayerProfileClient {
    struct MarkDetails;
}

namespace Scoreboard {
    inline constexpr int CardSlotCount = 5;
    inline constexpr int ItemSlotCount = 4;

    // A loadout card or shop item; level 0 means the game did not report one.
    struct LoadoutSlot {
        int deviceId = 0;
        int level = 0;
    };

    // With the primary fire, a volley of pellets once. Counted only while a column shows it.
    struct HitCounts {
        int shots = 0;
        int hits = 0;
        int headshots = 0;
    };

    struct PlayerEntry {
        std::string playerId;
        std::string name;
        // The level the game reports, or 0.
        int level = 0;
        LobbyUpdates::Member lobby;
        // 1 and up for players who queued together, 0 when solo or unknown.
        int partyNumber = 0;
        std::string champion;
        // Draft only: the champion is chosen but not locked in yet.
        bool championPending = false;
        // Draft only: an enemy's champion that the game itself doesn't show yet. The viewers of a stream don't see it.
        bool championUnrevealed = false;
        int kills = 0;
        int deaths = 0;
        int assists = 0;
        int damageDealt = 0;
        long long damageTaken = 0;
        int healingDone = 0;
        long long selfHealing = 0;
        bool selfHealingObserved = false;
        int shielding = 0;
        int objectiveTime = 0;
        HitCounts hitCounts;
        int credits = 0;
        int pingMs = 0;
        int killStreak = 0;
        bool isAlly = false;
        bool isLocal = false;
        bool isBot = false;
        bool isDead = false;
        // Public draft hides non-cheater enemies behind a redacted row.
        bool redacted = false;
        // A Tempest Stats match line the game hid; without a name nobody has named it yet.
        bool privateProfile = false;
        // A past match's player's flags from their Tempest Stats profile; live rows read the roster's profiles,
        // and the site's cheater list for knownCheater.
        bool knownCheater = false;
        bool knownShared = false;
        int knownQueuedWithCheaters = 0;
        std::shared_ptr<const PlayerProfileClient::MarkDetails> knownMarks;
        bool canMuteChat = false;
        bool canMuteVoice = false;
        bool chatMuted = false;
        bool voiceMuted = false;
        std::uint64_t muteSession = 0;
        std::array<LoadoutSlot, CardSlotCount> cards{};
        std::array<LoadoutSlot, ItemSlotCount> items{};
        int talentId = 0;
        int passiveId = 0;
    };

    struct Snapshot {
        bool isInGame = false;
        bool isInDraft = false;
        int matchSeconds = 0;
        int allyScore = -1;
        int enemyScore = -1;
        // Current anti-healing percentage (0..100), or -1 when unavailable.
        int cauterizePercent = -1;
        std::string modeName;
        // The match's public id, as match histories show it; 0 when unknown.
        std::uint32_t matchId = 0;
        std::vector<PlayerEntry> players;
    };

    class DataStore {
    public:
        static DataStore& Get();
        void UpdateFromGameThread(Snapshot snapshot);
        std::shared_ptr<const Snapshot> GetSnapshot() const;

    private:
        std::atomic<std::shared_ptr<const Snapshot>> current_{std::make_shared<const Snapshot>()};
    };
} // namespace Scoreboard
