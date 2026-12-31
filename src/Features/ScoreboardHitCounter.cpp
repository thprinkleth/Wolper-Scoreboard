#include "ScoreboardHitCounter.h"

#include <cstdint>
#include <utility>

#include "src/Game/GameContext.h"
#include "src/Game/LiveObjects.h"

namespace {
    constexpr int kWeaponSlot = 1;
    // FlashSuccessfulHit keeps FExtraDamageInfo's bits, bHeadShot the second.
    constexpr int kHeadshotFlag = 2;

    LiveObjects::ClassName g_pawnClass{"TgPawn_Character"};
    LiveObjects::ClassName g_playerClass{"TgRepInfo_Player"};

    // A hit names the pawn or the player it landed on, or a deployable or shield, which does not count.
    bool IsEnemy(AActor* target, const ATgRepInfo_Player* shooter) {
        AActor* info = target;
        if (LiveObjects::LiveAs(target, g_pawnClass)) {
            const auto* pawn = static_cast<const ATgPawn*>(target);
            if (pawn->r_CloneParentPRI) return false;
            info = pawn->PlayerReplicationInfo;
        }
        if (!LiveObjects::LiveAs(info, g_playerClass)) return false;
        const auto* player = static_cast<const ATgRepInfo_Player*>(info);
        return GameContext::TakesPart(*player) && player->r_TaskForce && player->r_TaskForce != shooter->r_TaskForce;
    }
} // namespace

namespace Scoreboard {
    void HitCounter::Observe(ReadableMemory::RegionCache& memory, ATgPawn* pawn, const ATgRepInfo_Player* player, const CombatStats::EventRange events, const double time) {
        using FlashEvents::EventCode;

        const double sinceLastRead = time - std::exchange(readAt_, time);
        const int weapon = pawn->r_EquipDeviceInfo[kWeaponSlot].nDeviceId;
        // Which weapon the events of a read that sees it change came from is unknown.
        const bool known = std::exchange(weapon_, weapon) == weapon && weapon > 0;

        for (long long sequence = events.first; sequence <= events.last; ++sequence) {
            const auto entry = static_cast<std::size_t>(sequence % FlashEvents::RingSize);
            const auto packed = static_cast<std::uint32_t>(pawn->r_nFlashEvent[entry]);
            if ((packed & 0xffu) != kWeaponSlot) continue;
            const bool repeated = repeats_.Take(memory, pawn, sequence, events.last, weapon, time, sinceLastRead);
            if (repeated || !known) continue;

            const auto code = static_cast<EventCode>((packed >> 16) & 0xffu);
            if (code == EventCode::Fire || code == EventCode::FireNoSim || code == EventCode::FireMulti) {
                const FireModes::Mode mode = FireModes::Read(memory, pawn, kWeaponSlot, weapon, static_cast<int>((packed >> 8) & 0xffu));
                volleys_.Shot(time, mode.Projectiles(packed, code == EventCode::FireMulti), mode.Instant());
                ++counts_.shots;
            } else if (code == EventCode::Hit && pawn->r_vFlashRefireTime[entry] > 0.0f && IsEnemy(pawn->r_pFlashTarget[entry], player)) {
                // A hit keeps its damage where a shot keeps its refire time.
                const auto counted = volleys_.Hit(time, (pawn->r_nFlashFireInfo[entry] & kHeadshotFlag) != 0);
                counts_.hits += counted.hit;
                counts_.headshots += counted.headshot;
            }
        }
    }
} // namespace Scoreboard
