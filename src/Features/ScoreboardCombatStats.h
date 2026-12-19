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

    struct HealEvent {
        std::uint32_t packed = 0;
        float healthChange = 0.0f;
        float healerPawnId = -1.0f;
    };

    // A game-thread cursor over one player's replicated 32-entry flash queue.
    // Respawns preserve the total but baseline the new pawn's retained history.
    class SelfHealing {
    public:
        template<class ReadEvent>
        void Observe(int pawnObjectIndex, int pawnId, int latest, int firstValid, ReadEvent&& read) {
            if (latest < 0 || pawnId <= 0 || pawnId >= 16777216) {
                ForgetQueue();
                return;
            }
            if (!initialized_ || pawnObjectIndex != pawnObjectIndex_ || pawnId != pawnId_ || latest < last_) {
                initialized_ = true;
                pawnObjectIndex_ = pawnObjectIndex;
                pawnId_ = pawnId;
                last_ = latest;
                return;
            }

            const long long begin = (std::max)({static_cast<long long>(last_) + 1, static_cast<long long>(latest) - 31, static_cast<long long>(firstValid), 0LL});
            for (long long index = begin; index <= latest; ++index) {
                const HealEvent event = read(static_cast<unsigned>(index) % 32);
                if (((event.packed >> 16) & 0xffu) != 0x35u || event.healerPawnId != static_cast<float>(pawnId)) continue;
                if (!std::isfinite(event.healthChange) || event.healthChange <= 0.0f || event.healthChange > 10000000.0f) continue;
                // Preserve fractional ticks; bound the total well below int64 limits.
                total_ = (std::min)(total_ + event.healthChange, 1000000000000.0);
            }
            last_ = latest;
        }

        void ForgetQueue() {
            initialized_ = false;
        }
        bool IsObserved() const {
            return initialized_;
        }
        long long Total() const {
            return static_cast<long long>(total_);
        }

    private:
        bool initialized_ = false;
        int pawnObjectIndex_ = -1;
        int pawnId_ = 0;
        int last_ = -1;
        double total_ = 0.0;
    };
} // namespace Scoreboard::CombatStats
