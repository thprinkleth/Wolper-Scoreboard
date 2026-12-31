#include "ScoreboardProductExtension.h"

#include <array>
#include <atomic>
#include <mutex>

#include <windows.h>
#include <wincred.h>

#include "ext/imgui/imgui.h"
#include "Features/DraftRoster.h"
#include "Features/LobbyTeamLabel.h"
#include "Features/GameScoreboardCommands.h"
#include "Features/PlayerProfileClient.h"
#include "Features/ScoreboardDataCollector.h"
#include "Features/ScoreboardLegacyView.h"
#include "Features/ScoreboardLiveView.h"
#include "Features/ScoreboardOverlay.h"
#include "src/Game/GameContext.h"
#include "src/Game/LobbyUpdates.h"
#include "src/Input/InputBinding.h"
#include "src/Overlay/MenuSection.h"
#include "src/Runtime/BuildConfig.h"
#include "src/Runtime/ProductExtension.h"
#include "src/Runtime/ProductRuntimeContext.h"
#include "src/Settings/Settings.h"
#include "src/ScoreboardState.h"
#include "src/State/OverlayState.h"
#include "src/ScoreboardUi.h"

namespace {
    std::array<bool, InputBinding::BindingCount> g_previousDown{};
    bool g_toggled = false;
    bool g_wasDraft = false;

    bool IsBound(const int key) {
        return InputBinding::IsValidCode(key) && key != InputBinding::Unbound;
    }

    struct KeySample {
        bool down = false;
        bool justPressed = false;
    };

    KeySample SampleKey(const int key) {
        if (!IsBound(key)) return {};
        const bool down = InputBinding::IsDown(key);
        const bool justPressed = down && !g_previousDown[InputBinding::Index(key)];
        g_previousDown[InputBinding::Index(key)] = down;
        return {down, justPressed};
    }

    void ObserveKeys() {
        const int toggleKey = ScoreboardProduct::state.toggleKey.load(std::memory_order_relaxed);
        const int holdKey = ScoreboardProduct::state.holdKey.load(std::memory_order_relaxed);
        const int switchTabKey = ScoreboardProduct::state.switchTabKey.load(std::memory_order_relaxed);
        for (const int key : {toggleKey, holdKey, switchTabKey}) {
            if (IsBound(key)) g_previousDown[InputBinding::Index(key)] = InputBinding::IsDown(key);
        }
    }

    void SetVisible(const bool visible) {
        ScoreboardProduct::state.visible.store(visible, std::memory_order_relaxed);
    }

    void ResetState() {
        g_previousDown.fill(false);
        g_toggled = false;
        SetVisible(false);
        DraftRoster::EndMatch();
        ResetScoreboardData();
    }

    void UpdateInput(const ProductRuntimeContext::Update& update) {
        const bool inMatch = update.inGame || (ScoreboardProduct::EnableInDraft && update.inDraft);
        const bool enabled = ScoreboardProduct::state.enabled.load(std::memory_order_relaxed);
        const int toggleKey = ScoreboardProduct::state.toggleKey.load(std::memory_order_relaxed);
        const int holdKey = ScoreboardProduct::state.holdKey.load(std::memory_order_relaxed);
        // A key shared with the game's scoreboard opens only this one.
        GameScoreboardCommands::Update(inMatch && enabled, toggleKey, holdKey);
        if (!inMatch || update.menuOpen || !update.foreground) {
            ObserveKeys();
            if (!inMatch) g_toggled = false;
            SetVisible(inMatch && !update.menuOpen && enabled && g_toggled);
            return;
        }

        const KeySample toggle = SampleKey(toggleKey);
        const KeySample hold = holdKey == toggleKey ? toggle : SampleKey(holdKey);
        const int switchTabKey = ScoreboardProduct::state.switchTabKey.load(std::memory_order_relaxed);
        const KeySample switchTab = SampleKey(switchTabKey);
        if (enabled && toggle.justPressed) {
            g_toggled = !g_toggled;
        }
        const bool show = enabled && (g_toggled || hold.down);
        SetVisible(show);
        if (show && switchTab.justPressed) {
            if (ScoreboardProduct::state.layoutStyle.load(std::memory_order_relaxed) == ScoreboardProduct::LayoutStyle::Legacy) {
                ScoreboardLegacyView::ToggleTab();
            } else {
                ScoreboardLiveView::NextTab();
            }
        }
    }

    void UpdateBlurBehind(const ProductRuntimeContext::Update& update) {
        static bool applied = false;
        const bool wanted = update.inGame && ScoreboardProduct::state.blurBehind.load(std::memory_order_relaxed) && ScoreboardProduct::state.visible.load(std::memory_order_relaxed);
        if (wanted == applied) return;
        // The menu took over the blur when it opened and clears it when it closes.
        if (update.menuOpen) {
            applied = false;
            return;
        }
        if (GameContext::ApplyBlurredBackdrop(wanted) || !wanted) applied = wanted;
    }

    void RefreshCheaters() {
        if (ScoreboardProduct::state.enabled.load(std::memory_order_relaxed) && ScoreboardProduct::state.showReportBadges) PlayerProfileClient::RefreshCheaters();
    }

    void OnFrameUpdate(const ProductFrameUpdate* frame) {
        ProductRuntimeContext::Update update;
        if (!ProductRuntimeContext::BeginUpdate(*frame, &update)) {
            return;
        }
        // Ready before the first draft.
        static std::once_flag firstUpdate;
        std::call_once(firstUpdate, [] {
            RefreshCheaters();
            UpdateHitCounting();
        });
        // Before any draft, so its first lobby update is seen.
        LobbyUpdates::EnsureInstalled();
        DraftRoster::EnsureInstalled();
        const bool scoreboardCustomized = ConsumeScoreboardCustomizeEnded();
        if (ProductRuntimeContext::ConsumeMenuClosed() || scoreboardCustomized) {
            SaveSettings();
            UpdateHitCounting();
        }
        if (update.sessionEnded || update.matchEnded) ResetState();
        if (update.inDraft && !g_wasDraft && !update.sessionEnded) {
            ResetScoreboardData();
            LobbyTeamLabel::Reset();
            RefreshCheaters();
        }
        g_wasDraft = update.inDraft;
        if (update.inDraft) LobbyTeamLabel::Update();
        UpdateInput(update);
        UpdateBlurBehind(update);
        if ((update.inGame || update.inDraft) && ScoreboardProduct::state.enabled.load(std::memory_order_relaxed)) {
            CollectScoreboardData();
        }
    }

    bool ShouldRenderScoreboard() {
        return IsScoreboardVisible() || IsScoreboardCustomizing() || HasDraftCheaterAlert();
    }

    bool ShouldCaptureInput() {
        return IsScoreboardInteractionActive() || IsScoreboardCustomizing();
    }

    bool IsControlHoldBinding() {
        const int holdKey = ScoreboardProduct::state.holdKey.load(std::memory_order_relaxed);
        return ((InputBinding::ModifiersOf(holdKey) | InputBinding::ModifierOf(holdKey)) & InputBinding::Ctrl) != 0;
    }

    void ReleaseImGuiControlModifier() {
        if (!ImGui::GetCurrentContext()) return;
        ImGuiIO& io = ImGui::GetIO();
        io.AddKeyEvent(ImGuiKey_LeftCtrl, false);
        io.AddKeyEvent(ImGuiKey_RightCtrl, false);
    }

    bool HandleScoreboardWndProc(const UINT message, const WPARAM wParam, const LPARAM) {
        // Escape leaves the full-screen editor, so the game does not open its own menu behind it.
        if (IsScoreboardCustomizing()) return wParam == VK_ESCAPE && (message == WM_KEYDOWN || message == WM_CHAR);
        if (!IsScoreboardInteractionActive() || !IsControlHoldBinding()) return false;
        switch (message) {
            case WM_MOUSEWHEEL:
            case WM_MOUSEHWHEEL:
                // Dear ImGui reserves Ctrl+wheel and otherwise ignores it for
                // scrolling. Ctrl is a Scoreboard hold key here, not a modifier.
                ReleaseImGuiControlModifier();
                break;
            case WM_KEYDOWN:
            case WM_KEYUP:
            case WM_SYSKEYDOWN:
            case WM_SYSKEYUP:
                if (wParam == VK_CONTROL || wParam == VK_LCONTROL || wParam == VK_RCONTROL) ReleaseImGuiControlModifier();
                break;
            default:
                break;
        }
        return false;
    }

    const ProductExtensionApi kApi{
        .structSize = sizeof(ProductExtensionApi),
        .apiVersion = ProductExtension::ApiVersion,
        .productFlag = BuildConfig::ProductFlag,
        .tabId = BuildConfig::ProductTab,
        .tabLabel = "Scoreboard",
        .drawRailGlyph = ScoreboardUi::DrawGlyph,
        .isReady = ProductRuntimeContext::IsReady,
        .onFrameUpdate = OnFrameUpdate,
        .handleWndProc = HandleScoreboardWndProc,
        .shouldRenderOverlay = ShouldRenderScoreboard,
        .shouldCaptureInput = ShouldCaptureInput,
        .renderOverlay = ScoreboardUi::RenderOverlay,
        .renderTab = ScoreboardUi::RenderTab,
        .renderKeybinds = ScoreboardUi::RenderKeybinds,
    };
} // namespace

namespace ScoreboardProduct {
    void RegisterExtension() {
        // Earlier versions could save a PaladinsCat login here; nothing signs in any more.
        CredDeleteW(L"Wolper/PaladinsCat", CRED_TYPE_GENERIC, 0);
        RegisterSettings();
        ProductExtension::RegisterBuiltIn(&kApi);
    }
} // namespace ScoreboardProduct
