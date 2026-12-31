#include "ScoreboardDataCollector.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>

#include "src/Game/GameContext.h"
#include "src/Game/LoadoutCatalogue.h"
#include "src/Game/LobbyUpdates.h"
#include "src/Features/ScoreboardDataStore.h"
#include "src/Features/ScoreboardOverlay.h"
#include "src/Features/ScoreboardCombatStats.h"
#include "src/Features/ScoreboardFormat.h"
#include "src/Features/ScoreboardHitCounter.h"
#include "src/Features/ScoreboardMute.h"
#include "src/Overlay/ChampionPortraits.h"
#include "src/Features/PlayerProfileClient.h"
#include "src/Features/DraftRoster.h"
#include "src/Platform/ReadableMemory.h"
#include "src/ScoreboardState.h"

namespace {
    constexpr ULONGLONG kVisibleRefreshIntervalMs = 100;
    // While hidden, the snapshot only keeps the profile prefetch roster current.
    constexpr ULONGLONG kHiddenRefreshIntervalMs = 1000;
    // Each pawn replicates its last 32 hit and heal events, so a poll must come
    // before a fight adds more than that: 250 ms leaves room for 128 a second.
    constexpr ULONGLONG kEventPollIntervalMs = 250;
    // Telling whose shot a hit was takes their times closer together.
    constexpr ULONGLONG kHitPollIntervalMs = 50;
    constexpr ULONGLONG kCauterizeScanIntervalMs = 2000;
    constexpr unsigned long kFuncNative = 0x400;
    ULONGLONG g_lastScoreboardRefreshTick = 0;
    bool g_lastRefreshVisible = false;

    struct PlayerObservation {
        const ATgRepInfo_Player* identity = nullptr;
        Scoreboard::CombatStats::EventCursor cursor;
        Scoreboard::CombatStats::SelfHealing healing;
        Scoreboard::HitCounter hits;
    };
    std::unordered_map<int, PlayerObservation> g_observations;
    bool g_countHits = false;
    const AWorldInfo* g_observedWorld = nullptr;
    const AGameReplicationInfo* g_observedGame = nullptr;
    float g_observedGameTime = 0.0f;
    ULONGLONG g_lastEventPoll = 0;

    UTgEffect_TimeBasedScaling* g_cachedCautEffect = nullptr;
    int g_cachedCautEffectIndex = -1;
    const AWorldInfo* g_cautWorld = nullptr;
    const AGameReplicationInfo* g_cautGame = nullptr;
    ULONGLONG g_lastCautScanTick = 0;

    bool IsObjectAtIndex(const UObject* object, const int objectIndex) {
        if (!object || objectIndex < 0 || !UObject::GObjects) return false;
        auto& objects = UObject::GetGlobalObjects();
        const auto index = static_cast<size_t>(objectIndex);
        if (index >= objects.Num() || !objects.IsValidIndex(index)) return false;
        return objects.GetByIndex(index) == object;
    }

    UFunction* FindClassFunction(UObject* instance, const int32_t nameIndex) {
        if (!instance || !instance->Class || !FName::GNames) return nullptr;
        static const int32_t functionClassName = FName("Function").Index;
        for (auto* super = static_cast<UStruct*>(instance->Class); super; super = static_cast<UStruct*>(super->SuperField)) {
            for (UField* field = super->Children; field; field = field->Next) {
                if (field->Name.Index != nameIndex) continue;
                if (!field->Class || field->Class->Name.Index != functionClassName) continue;
                return static_cast<UFunction*>(field);
            }
        }
        return nullptr;
    }

    template<typename Params>
    bool DispatchNative(UObject* target, UFunction* function, Params& params) {
        if (!target || !function) return false;
        const unsigned long flags = function->FunctionFlags;
        function->FunctionFlags |= kFuncNative;
        target->ProcessEvent(function, &params);
        function->FunctionFlags = flags;
        return true;
    }

    UUIHudScoreboard* FindHudScoreboard(ReadableMemory::RegionCache& memory) {
        auto* hud = GameContext::LocalHud;
        if (!hud || !memory.IsReadable(hud, sizeof(ATgGameHUD)) || !hud->IsA(ATgGameHUD::StaticClass())) return nullptr;
        auto* movie = static_cast<ATgGameHUD*>(hud)->m_pMovie;
        if (!movie || !memory.IsReadable(movie, sizeof(UUIGameMoviePlayer))) return nullptr;
        static const FName hudScoreboardKey("UIHudScoreboard");
        UTgGfxScene* const* sceneValue = FindMapValueByName(movie->m_Scenes, hudScoreboardKey);
        UTgGfxScene* scene = sceneValue ? *sceneValue : nullptr;
        if (!scene || !memory.IsReadable(scene, sizeof(UUIHudScoreboard))) return nullptr;
        if (scene->m_bDead || scene->m_bHasBeenUninitialized || !scene->IsA(UUIHudScoreboard::StaticClass())) return nullptr;
        return static_cast<UUIHudScoreboard*>(scene);
    }

    bool IsScalingCautEffect(const UTgEffect_TimeBasedScaling* effect, const int groupId, ReadableMemory::RegionCache& memory) {
        if (!effect || !memory.IsReadable(effect, sizeof(UTgEffect_TimeBasedScaling))) return false;
        if (effect->m_nSiegeIntervalSeconds <= 0 && effect->m_fMaximum == 0.0f && effect->m_fBase == 0.0f) return false;
        if (effect->m_nPropertyId == CONST_GTP_AntiHealingScaling) return true;
        return effect->m_EffectGroup && memory.IsReadable(effect->m_EffectGroup, sizeof(UTgEffectGroup)) && effect->m_EffectGroup->m_nEffectGroupId == groupId;
    }

    UTgEffect_TimeBasedScaling* ResolveCautEffect(UUIHudScoreboard* hudScoreboard, const ULONGLONG now, ReadableMemory::RegionCache& memory) {
        auto* world = GameContext::WorldInfo;
        if (!world) return nullptr;
        if (world != g_cautWorld || world->GRI != g_cautGame) {
            g_cachedCautEffect = nullptr;
            g_cachedCautEffectIndex = -1;
            g_lastCautScanTick = 0;
            g_cautWorld = world;
            g_cautGame = world->GRI;
        }

        if (hudScoreboard) {
            if (!hudScoreboard->m_pCachedScalingCautEffect) {
                static const int32_t hasCautName = FName("HasCachedScalingCautEffect").Index;
                UFunction* hasCautFn = FindClassFunction(hudScoreboard, hasCautName);
                UUIHudScoreboard_HasCachedScalingCautEffect_Params params{};
                DispatchNative(hudScoreboard, hasCautFn, params);
            }
            auto* sceneEffect = hudScoreboard->m_pCachedScalingCautEffect;
            if (sceneEffect && memory.IsReadable(sceneEffect, sizeof(UTgEffect_TimeBasedScaling)) && sceneEffect->IsA(UTgEffect_TimeBasedScaling::StaticClass())) {
                g_cachedCautEffect = sceneEffect;
                g_cachedCautEffectIndex = sceneEffect->ObjectInternalInteger;
                return sceneEffect;
            }
        }

        if (g_cachedCautEffect && IsObjectAtIndex(g_cachedCautEffect, g_cachedCautEffectIndex) && memory.IsReadable(g_cachedCautEffect, sizeof(UTgEffect_TimeBasedScaling)) && g_cachedCautEffect->IsA(UTgEffect_TimeBasedScaling::StaticClass())) {
            return g_cachedCautEffect;
        }
        g_cachedCautEffect = nullptr;
        g_cachedCautEffectIndex = -1;

        if (!world->GRI || !world->GRI->IsA(ATgRepInfo_Game::StaticClass())) return nullptr;
        if (static_cast<const ATgRepInfo_Game*>(world->GRI)->r_GameType == ETG_GAME_TYPE::TGT_BATTLE_SHOOTINGRANGE) return nullptr;
        if (!UObject::GObjects || (g_lastCautScanTick && now - g_lastCautScanTick < kCauterizeScanIntervalMs)) return nullptr;
        g_lastCautScanTick = now;

        const int groupId = hudScoreboard && hudScoreboard->m_nScalingCautEffectGroupID > 0 ? hudScoreboard->m_nScalingCautEffectGroupID : CONST_GT_AntiHealingScaling;
        UClass* effectClass = UTgEffect_TimeBasedScaling::StaticClass();
        if (!effectClass) return nullptr;
        auto& objects = UObject::GetGlobalObjects();
        for (int i = static_cast<int>(objects.Num()) - 1; i >= 0; --i) {
            if (!objects.IsValidIndex(i)) continue;
            UObject* object = objects.GetByIndex(i);
            if (!object || !object->IsA(effectClass)) continue;
            auto* effect = static_cast<UTgEffect_TimeBasedScaling*>(object);
            if (!IsScalingCautEffect(effect, groupId, memory)) continue;
            g_cachedCautEffect = effect;
            g_cachedCautEffectIndex = i;
            return effect;
        }
        return nullptr;
    }

    int ReadCauterizePercent(const ULONGLONG now) {
        ReadableMemory::RegionCache memory;
        UUIHudScoreboard* hudScoreboard = FindHudScoreboard(memory);
        UTgEffect_TimeBasedScaling* effect = ResolveCautEffect(hudScoreboard, now, memory);
        if (!effect) return -1;

        static const int32_t getScaledName = FName("GetScaledBaseValue").Index;
        UFunction* getScaledFn = FindClassFunction(effect, getScaledName);
        UTgEffect_TimeBasedScaling_Base_GetScaledBaseValue_Params params{};
        if (!DispatchNative(effect, getScaledFn, params) || !std::isfinite(params.ReturnValue)) return -1;

        const float absVal = std::abs(params.ReturnValue);
        const float absMax = std::abs(effect->m_fMaximum);
        const float absMin = std::abs(effect->m_fMinimum);
        const bool isFraction = (absMax > 0.0f || absMin > 0.0f) ? (absMax <= 2.0f && absMin <= 2.0f) : (absVal <= 1.5f);
        const int percent = static_cast<int>(std::lround(isFraction ? absVal * 100.0f : absVal));
        return std::clamp(percent, 0, 100);
    }

    void ObserveEvents(ULONGLONG now) {
        if (g_lastEventPoll && now - g_lastEventPoll < (g_countHits ? kHitPollIntervalMs : kEventPollIntervalMs)) return;
        auto* world = GameContext::WorldInfo;
        if (!GameContext::isInGame.load(std::memory_order_acquire) || !world) return;

        const float gameTime = world->TimeSeconds;
        if (!std::isfinite(gameTime)) return;
        const float elapsed = g_lastEventPoll ? static_cast<float>(now - g_lastEventPoll) / 1000.0f : 0.0f;
        if (world != g_observedWorld || world->GRI != g_observedGame || gameTime < g_observedGameTime || gameTime - g_observedGameTime > elapsed + 2.0f) {
            g_observations.clear();
        } else if (elapsed > 2.0f) {
            // Loading/enabling after a gap must not count retained events twice.
            for (auto& [index, observation] : g_observations)
                observation.cursor.Forget();
        }
        g_observedWorld = world;
        g_observedGame = world->GRI;
        g_observedGameTime = gameTime;
        g_lastEventPoll = now;

        ReadableMemory::RegionCache memory;
        int visited = 0;
        for (auto* base = world->PawnList; base && visited++ < 512;) {
            if (!memory.IsReadable(base, sizeof(APawn))) break;
            auto* next = base->NextPawn;
            if (memory.IsReadable(base, sizeof(ATgPawn)) && base->IsA(ATgPawn::StaticClass())) {
                auto* pawn = static_cast<ATgPawn*>(base);
                auto* repInfo = static_cast<ATgRepInfo_Player*>(pawn->PlayerReplicationInfo);
                if (!pawn->r_CloneParentPRI && memory.IsReadable(repInfo, sizeof(ATgRepInfo_Player)) && repInfo->IsA(ATgRepInfo_Player::StaticClass()) && repInfo->r_TaskForce) {
                    const int index = repInfo->ObjectInternalInteger;
                    if (index >= 0 && (g_observations.contains(index) || g_observations.size() < 64)) {
                        auto& observation = g_observations[index];
                        if (observation.identity != repInfo) observation = {.identity = repInfo};
                        const auto events = observation.cursor.Advance(pawn->ObjectInternalInteger, pawn->r_nPawnId, pawn->r_nFlashQueIndex, pawn->r_nFirstValidFlashEventIdx);
                        for (long long sequence = events.first; sequence <= events.last; ++sequence) {
                            const auto slot = static_cast<size_t>(sequence % 32);
                            const FVector& payload = pawn->r_vFlashLocation[slot];
                            observation.healing.Add({static_cast<std::uint32_t>(pawn->r_nFlashEvent[slot]), payload.X, payload.Z}, pawn->r_nPawnId);
                        }
                        if (g_countHits) observation.hits.Observe(memory, pawn, repInfo, events, gameTime);
                    }
                }
            }
            base = next;
        }
    }

    int ScoreValue(ATgRepInfo_Player* repInfo, ESCORE_TYPE type) {
        return std::max(0, repInfo->r_Scores[static_cast<size_t>(type)]);
    }

    constexpr std::array<ETG_EQUIP_POINT, Scoreboard::CardSlotCount> kCardEquipPoints = {ETG_EQUIP_POINT::EQP_CARD, ETG_EQUIP_POINT::EQP_CARD01, ETG_EQUIP_POINT::EQP_CARD02, ETG_EQUIP_POINT::EQP_CARD03, ETG_EQUIP_POINT::EQP_CARD04};

    static_assert(std::extent_v<decltype(ATgRepInfo_Player::r_TempItems)> == Scoreboard::ItemSlotCount);

    // Read the same fields as the game's own scoreboard: card levels come from
    // the device's Level, and shop items with their ranks come from r_TempItems.
    void ReadLoadout(const ATgRepInfo_Player* repInfo, Scoreboard::PlayerEntry& entry) {
        for (size_t slot = 0; slot < entry.cards.size(); ++slot) {
            const FDeviceTeamInfo& card = repInfo->r_PlayerDevices[static_cast<size_t>(kCardEquipPoints[slot])];
            if (card.CurrentDeviceId > 0) entry.cards[slot] = {card.CurrentDeviceId, std::clamp(card.Level, 0, 5)};
        }
        for (size_t slot = 0; slot < entry.items.size(); ++slot) {
            const FTempItemInfo& item = repInfo->r_TempItems[slot];
            if (item.nDevId > 0) entry.items[slot] = {item.nDevId, std::clamp(item.nRank, 1, 3)};
        }
        entry.talentId = std::max(0, repInfo->r_PlayerDevices[static_cast<size_t>(ETG_EQUIP_POINT::EQP_TALENT)].CurrentDeviceId);
        if (repInfo->r_nProfileId != CONST_CHAMPION_ID_COMMANDER) return;

        // The native scoreboard resolves equipped passives from this list.
        // r_nTempPassive is only the pending selection, shown faded by the game.
        for (const FDeviceTeamInfo& device : repInfo->r_PlayerDevices) {
            const auto* passive = LoadoutCatalogue::Find(device.CurrentDeviceId);
            if (passive && passive->kind == LoadoutCatalogue::Kind::Passive) {
                entry.passiveId = device.CurrentDeviceId;
                break;
            }
        }
    }

    // Numbers the lobby's groups of two or more, allies first, so a party keeps
    // its colour while the roster order changes.
    void NumberParties(Scoreboard::Snapshot& snapshot) {
        std::map<int, std::pair<bool, int>> groups;
        for (const Scoreboard::PlayerEntry& player : snapshot.players) {
            if (!player.lobby.groupId) continue;
            auto& [isAlly, size] = groups[player.lobby.groupId];
            isAlly = isAlly || player.isAlly;
            ++size;
        }
        std::vector<std::pair<bool, int>> parties;
        for (const auto& [groupId, group] : groups) {
            if (group.second >= 2) parties.emplace_back(!group.first, groupId);
        }
        std::sort(parties.begin(), parties.end());

        std::unordered_map<int, int> numbers;
        for (const auto& [isEnemy, groupId] : parties)
            numbers.emplace(groupId, static_cast<int>(numbers.size()) + 1);
        for (Scoreboard::PlayerEntry& player : snapshot.players) {
            const auto number = numbers.find(player.lobby.groupId);
            if (number != numbers.end()) player.partyNumber = number->second;
        }
    }

    void PrefetchRoster(const Scoreboard::Snapshot& snapshot) {
        std::vector<std::string> playerIds;
        playerIds.reserve(snapshot.players.size());
        for (const Scoreboard::PlayerEntry& player : snapshot.players) {
            if (!player.isBot && !player.playerId.empty()) {
                playerIds.push_back(player.playerId);
            }
        }
        if (snapshot.isInDraft && !playerIds.empty()) {
            const std::vector<int> lobby = LobbyUpdates::PlayerIds();
            if (!lobby.empty()) playerIds.clear();
            for (const int playerId : lobby)
                playerIds.push_back(std::to_string(playerId));
        }
        PlayerProfileClient::UpdatePrefetchRoster(playerIds, snapshot.isInDraft);
    }

    void MarkListedCheaters(Scoreboard::Snapshot& snapshot) {
        for (Scoreboard::PlayerEntry& player : snapshot.players) {
            player.knownCheater = PlayerProfileClient::IsListedCheater(player.playerId);
        }
    }

    // Public draft hides non-cheater enemies so only teammates and flagged
    // cheaters appear before the match loads.
    void RedactDraftEnemies(Scoreboard::Snapshot& snapshot) {
        const std::shared_ptr<const PlayerProfileClient::RosterSnapshot> roster = PlayerProfileClient::GetRosterSnapshot();
        for (Scoreboard::PlayerEntry& player : snapshot.players) {
            if (player.isAlly) continue;
            bool cheater = player.knownCheater;
            if (!cheater && !player.isBot && !player.playerId.empty() && roster) {
                const auto found = roster->profiles.find(player.playerId);
                cheater = found != roster->profiles.end() && found->second.cheater;
            }
            if (cheater) continue;

            player.redacted = true;
            player.playerId.clear();
            player.name = "Redacted";
            player.level = 0;
            player.lobby = {};
            player.partyNumber = 0;
            player.champion.clear();
            player.championPending = false;
            player.isBot = false;
            player.canMuteChat = false;
            player.canMuteVoice = false;
            player.chatMuted = false;
            player.voiceMuted = false;
            player.muteSession = 0;
        }
    }

    std::string ReadModeName(const AGameReplicationInfo* gri) {
        if (!gri || !gri->IsA(ATgRepInfo_Game::StaticClass())) return {};
        const auto* tgGri = static_cast<const ATgRepInfo_Game*>(gri);
        if (tgGri->r_sQueueName.IsValid() && tgGri->r_sQueueName.c_str() && *tgGri->r_sQueueName.c_str()) {
            return ScoreboardFormat::Utf8(tgGri->r_sQueueName.c_str(), "");
        }
        switch (tgGri->r_GameType) {
            case ETG_GAME_TYPE::TGT_SIEGE:
                return "Siege";
            case ETG_GAME_TYPE::TGT_POINTCAPTURE:
            case ETG_GAME_TYPE::TGT_SINGLEPOINTCAPTUREANDHOLD:
                return "Onslaught";
            case ETG_GAME_TYPE::TGT_ARENA:
            case ETG_GAME_TYPE::TGT_ARENA_PRACTICE:
                return "TDM";
            case ETG_GAME_TYPE::TGT_ARENA_ESCORT:
            case ETG_GAME_TYPE::TGT_ARENA_ESCORT_PRACTICE:
                return "Payload";
            case ETG_GAME_TYPE::TGT_BATTLE_SHOOTINGRANGE:
                return "Shooting Range";
            default:
                break;
        }
        switch (tgGri->r_GameMode) {
            case EGameMode::GameMode_Siege:
                return "Siege";
            case EGameMode::GameMode_Survival:
                return "Survival";
            case EGameMode::GameMode_CapturePoint:
                return "Capture";
            default:
                return {};
        }
    }
} // namespace

void CollectScoreboardData() {
    // The scores of before a time lapse are newer than the ones in it.
    if (GameContext::InTimeLapse()) return;

    const ULONGLONG now = GetTickCount64();
    // Event capture keeps running when closed, independently of UI/profile refresh.
    ObserveEvents(now);
    const bool visible = IsScoreboardVisible();
    // Opening the scoreboard refreshes at once instead of showing hidden-rate data.
    const bool opened = visible && !g_lastRefreshVisible;
    const ULONGLONG interval = visible ? kVisibleRefreshIntervalMs : kHiddenRefreshIntervalMs;
    if (g_lastScoreboardRefreshTick != 0 && !opened && now - g_lastScoreboardRefreshTick < interval) {
        return;
    }
    g_lastScoreboardRefreshTick = now;
    g_lastRefreshVisible = visible;
    ScoreboardMute::BeginCollection();

    Scoreboard::Snapshot snapshot;
    snapshot.isInGame = GameContext::isInGame.load(std::memory_order_acquire);
    snapshot.isInDraft = ScoreboardProduct::EnableInDraft && !snapshot.isInGame && GameContext::isInDraft.load(std::memory_order_acquire);
    if (snapshot.isInGame) snapshot.matchId = GameContext::PublicMatchId();

    if (!snapshot.isInGame) {
        if (snapshot.isInDraft) {
            DraftRoster::Collect(snapshot);
            PrefetchRoster(snapshot);
            MarkListedCheaters(snapshot);
            if constexpr (ScoreboardProduct::RedactDraftEnemies) {
                RedactDraftEnemies(snapshot);
            }
            NumberParties(snapshot);
        }
        Scoreboard::DataStore::Get().UpdateFromGameThread(std::move(snapshot));
        return;
    }

    if (!GameContext::WorldInfo || !GameContext::LocalPawn || !GameContext::ReplicationInfo || !GameContext::ReplicationInfo->r_TaskForce) {
        Scoreboard::DataStore::Get().UpdateFromGameThread(std::move(snapshot));
        return;
    }

    snapshot.players.reserve(12);

    const int localTeam = GameContext::ReplicationInfo->r_TaskForce->TeamIndex;
    snapshot.allyScore = std::max(0, GameContext::ReplicationInfo->r_TaskForce->r_nScore);

    if (GameContext::WorldInfo->GRI) {
        snapshot.matchSeconds = std::max(0, GameContext::WorldInfo->GRI->ElapsedTime);
        snapshot.modeName = ReadModeName(GameContext::WorldInfo->GRI);
    }

    snapshot.cauterizePercent = ReadCauterizePercent(now);

    auto buildEntry = [localTeam](ATgPawn* pawn, bool local) {
        Scoreboard::PlayerEntry entry;
        auto* repInfo = pawn ? static_cast<ATgRepInfo_Player*>(pawn->PlayerReplicationInfo) : nullptr;
        if (!repInfo) return entry;

        entry.name = ScoreboardFormat::Utf8(repInfo->PlayerName.IsValid() ? repInfo->PlayerName.c_str() : nullptr, "Unknown");
        if (repInfo->r_nPlayerId > 0) {
            entry.playerId = std::to_string(repInfo->r_nPlayerId);
        }
        entry.champion = ChampionPortraits::ChampionName(pawn);
        // The draft's lobby details stay known for its match. The game only
        // replicates a placeholder level for other players, so the lobby's
        // level counts unless the game knows a higher one.
        entry.lobby = LobbyUpdates::Details(repInfo->r_nPlayerId).value_or(LobbyUpdates::Member{});
        entry.level = std::max(repInfo->r_nLevel, entry.lobby.level);
        entry.kills = ScoreValue(repInfo, ESCORE_TYPE::STYPE_KILLS);
        entry.deaths = ScoreValue(repInfo, ESCORE_TYPE::STYPE_DEATHS);
        entry.assists = ScoreValue(repInfo, ESCORE_TYPE::STYPE_ASSISTS);
        entry.damageDealt = ScoreValue(repInfo, ESCORE_TYPE::STYPE_PLAYER_DMG);
        entry.damageTaken = Scoreboard::CombatStats::EstimateDamageTaken(ScoreValue(repInfo, ESCORE_TYPE::STYPE_DAMAGETAKEN), entry.deaths);
        entry.healingDone = ScoreValue(repInfo, ESCORE_TYPE::STYPE_HEALING);
        if (const auto observed = g_observations.find(repInfo->ObjectInternalInteger); observed != g_observations.end() && observed->second.identity == repInfo) {
            entry.selfHealing = observed->second.healing.Total();
            entry.selfHealingObserved = observed->second.cursor.IsObserving();
            entry.hitCounts = observed->second.hits.Counts();
        }
        entry.shielding = ScoreValue(repInfo, ESCORE_TYPE::STYPE_DMG_MITIGATED);
        entry.objectiveTime = ScoreValue(repInfo, ESCORE_TYPE::STYPE_OBJ_ASSISTS);
        entry.credits = std::max(0, repInfo->r_nEarnedCredits);
        entry.pingMs = static_cast<int>(repInfo->Ping) * 4;
        entry.killStreak = std::max(0, repInfo->r_nKillstreak);
        entry.isLocal = local;
        entry.isBot = repInfo->bBot;
        entry.isDead = pawn->Health <= 0 || pawn->r_DeathInfo.bDead;
        entry.isAlly = repInfo->r_TaskForce ? repInfo->r_TaskForce->TeamIndex == localTeam : local;
        ScoreboardMute::UpdatePlayer(entry, repInfo->PlayerName, repInfo->r_nPlayerId);
        ReadLoadout(repInfo, entry);
        return entry;
    };

    snapshot.players.push_back(buildEntry(static_cast<ATgPawn*>(GameContext::LocalPawn), true));

    for (auto* pawn = static_cast<ATgPawn*>(GameContext::WorldInfo->PawnList); pawn; pawn = static_cast<ATgPawn*>(pawn->NextPawn)) {
        if (pawn == GameContext::LocalPawn || !pawn->PlayerReplicationInfo) continue;
        auto* repInfo = static_cast<ATgRepInfo_Player*>(pawn->PlayerReplicationInfo);
        if (!repInfo->PlayerName.IsValid() || !repInfo->r_TaskForce || !GameContext::TakesPart(*repInfo)) continue;
        if (snapshot.enemyScore < 0 && repInfo->r_TaskForce->TeamIndex != localTeam) {
            snapshot.enemyScore = std::max(0, repInfo->r_TaskForce->r_nScore);
        }
        snapshot.players.push_back(buildEntry(pawn, false));
    }

    NumberParties(snapshot);
    PrefetchRoster(snapshot);
    MarkListedCheaters(snapshot);

    Scoreboard::DataStore::Get().UpdateFromGameThread(std::move(snapshot));
}

void UpdateHitCounting() {
    using namespace ScoreboardProduct;
    const auto countsHits = [](const StatColumnConfig& column) { return column.visible && (column.id == StatColumn::HitRate || column.id == StatColumn::HeadshotRate); };
    const auto showsHits = [&](const ScoreboardTab& tab) { return std::any_of(tab.columns.begin(), tab.columns.end(), countsHits); };
    g_countHits = state.layoutStyle.load(std::memory_order_relaxed) != LayoutStyle::Legacy && std::any_of(state.tabs.begin(), state.tabs.end(), showsHits);
}

void ResetScoreboardData() {
    ScoreboardMute::Reset();
    g_observations.clear();
    g_observedWorld = nullptr;
    g_observedGame = nullptr;
    g_observedGameTime = 0.0f;
    g_lastEventPoll = 0;
    g_cachedCautEffect = nullptr;
    g_cachedCautEffectIndex = -1;
    g_cautWorld = nullptr;
    g_cautGame = nullptr;
    g_lastCautScanTick = 0;
    g_lastScoreboardRefreshTick = 0;
    g_lastRefreshVisible = false;
    DraftRoster::Reset();
    Scoreboard::DataStore::Get().UpdateFromGameThread({});
    PlayerProfileClient::ClearSelection();
    PlayerProfileClient::ResetPrefetchRoster();
}
