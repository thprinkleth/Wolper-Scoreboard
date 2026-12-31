#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Scoreboard::CombatStats {
    // The replicated damage-taken score is rounded damage / (deaths + 1).
    // Reconstruct each snapshot independently: replication can arrive out of order.
    constexpr long long EstimateDamageTaken(int perLife, int deaths) {
        return static_cast<long long>((std::max)(0, perLife)) * (static_cast<long long>((std::max)(0, deaths)) + 1);
    }

    // Events of a flash queue by their sequence number, none when last is before first.
    struct EventRange {
        long long first = 0;
        long long last = -1;
    };

    // A game-thread cursor over one player's replicated 32-entry flash queue.
    // A respawn baselines the new pawn's retained history.
    class EventCursor {
    public:
        // The events that came since the last call.
        EventRange Advance(int pawnObjectIndex, int pawnId, int latest, int firstValid) {
            if (latest < 0 || pawnId <= 0 || pawnId >= 16777216) {
                Forget();
                return {};
            }
            if (!initialized_ || pawnObjectIndex != pawnObjectIndex_ || pawnId != pawnId_ || latest < last_) {
                initialized_ = true;
                pawnObjectIndex_ = pawnObjectIndex;
                pawnId_ = pawnId;
                last_ = latest;
                return {};
            }

            const long long first = (std::max)({static_cast<long long>(last_) + 1, static_cast<long long>(latest) - 31, static_cast<long long>(firstValid), 0LL});
            last_ = latest;
            return {first, latest};
        }

        void Forget() {
            initialized_ = false;
        }
        bool IsObserving() const {
            return initialized_;
        }

    private:
        bool initialized_ = false;
        int pawnObjectIndex_ = -1;
        int pawnId_ = 0;
        int last_ = -1;
    };

    struct HealEvent {
        std::uint32_t packed = 0;
        float healthChange = 0.0f;
        float healerPawnId = -1.0f;
    };

    class SelfHealing {
    public:
        void Add(const HealEvent& event, int pawnId) {
            if (((event.packed >> 16) & 0xffu) != 0x35u || event.healerPawnId != static_cast<float>(pawnId)) return;
            if (!std::isfinite(event.healthChange) || event.healthChange <= 0.0f || event.healthChange > 10000000.0f) return;
            // Preserve fractional ticks; bound the total well below int64 limits.
            total_ = (std::min)(total_ + event.healthChange, 1000000000000.0);
        }

        long long Total() const {
            return static_cast<long long>(total_);
        }

    private:
        double total_ = 0.0;
    };
} // namespace Scoreboard::CombatStats
