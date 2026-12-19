#include "LobbyTeamLabel.h"

#include <optional>
#include <string>
#include <string_view>

#include "SDK.hpp"
#include "src/Features/LobbyRoster.h"
#include "src/Game/GameContext.h"
#include "src/Platform/DebugLog.h"

namespace {
    // The game may redraw the label, so the team is written again this often.
    constexpr ULONGLONG kRewriteIntervalMs = 500;
    constexpr int kMaximumComponentDepth = 8;

    struct Label {
        UGFxObject* field = nullptr;
        std::wstring modeName;
        std::wstring written;
        ULONGLONG writtenAtMs = 0;
        bool reportedMissing = false;
    };

    Label g_label;

    std::wstring TeamSuffix(int team) {
        return L" (Team " + std::to_wstring(team) + L")";
    }

    // The label's text without a team this feature wrote before.
    std::wstring ModeName(UGFxObject* field) {
        const FString text = field->GetText();
        std::wstring name = text.IsValid() ? text.c_str() : L"";
        for (const int team : {1, 2}) {
            const std::wstring suffix = TeamSuffix(team);
            if (std::wstring_view(name).ends_with(suffix)) name.erase(name.size() - suffix.size());
        }
        return name;
    }

    UUIComponent_MatchLobbyMap* FindMapComponent(UUIComponent* component, int depth) {
        if (!component || depth > kMaximumComponentDepth) return nullptr;
        if (component->IsA(UUIComponent_MatchLobbyMap::StaticClass())) return static_cast<UUIComponent_MatchLobbyMap*>(component);
        for (size_t index = 0; index < component->m_Components.Num(); ++index) {
            if (auto* map = FindMapComponent(component->m_Components[index], depth + 1)) return map;
        }
        return nullptr;
    }

    UUIScene* FindLobbyScene(ATgClientHUD* hud) {
        for (size_t index = 0; index < hud->m_SceneStack.Num(); ++index) {
            UTgGfxScene* scene = hud->m_SceneStack[index];
            if (scene && scene->m_UIScene && scene->m_UIScene->IsA(UUIScene_UIMatchLobby::StaticClass())) return scene->m_UIScene;
        }
        return nullptr;
    }

    std::optional<int> LocalTeam(const UUIData_Match* match) {
        for (size_t index = 0; index < match->MatchMembers.Num(); ++index) {
            const UUIData_MatchMember* member = match->MatchMembers[index];
            if (member && member->pPlayerData && member->pPlayerData->bIsSelf) return LobbyRoster::Team(member);
        }
        return std::nullopt;
    }
} // namespace

namespace LobbyTeamLabel {
    void Update() {
        auto* hud = GameContext::LocalController ? static_cast<ATgClientHUD*>(GameContext::LocalController->myHUD) : nullptr;
        if (!hud || !hud->IsA(ATgLobbyHUD::StaticClass()) || !hud->m_pMovie || !hud->m_pMovie->m_UIDataManager || !hud->m_pMovie->m_UIDataManager->m_Match) return;

        const std::optional<int> team = LocalTeam(hud->m_pMovie->m_UIDataManager->m_Match);
        UUIScene* scene = FindLobbyScene(hud);
        if (!team || !scene) return;

        UUIComponent_MatchLobbyMap* map = FindMapComponent(scene, 0);
        UGFxObject* field = map ? map->m_mcModeName : nullptr;
        if (!field) {
            if (!g_label.reportedMissing) DebugLog::Print("team label: the lobby screen has no mode label");
            g_label.reportedMissing = true;
            return;
        }
        if (field != g_label.field) g_label = {.field = field, .reportedMissing = g_label.reportedMissing};
        // Read once per label: the game allocates every string it returns.
        if (g_label.modeName.empty()) g_label.modeName = ModeName(field);
        if (g_label.modeName.empty()) return;

        const std::wstring text = g_label.modeName + TeamSuffix(*team);
        const ULONGLONG now = GetTickCount64();
        if (text == g_label.written && now - g_label.writtenAtMs < kRewriteIntervalMs) return;
        field->SetText(FString(text.c_str()), nullptr);
        g_label.written = text;
        g_label.writtenAtMs = now;
    }

    void Reset() {
        g_label = {};
    }
} // namespace LobbyTeamLabel
