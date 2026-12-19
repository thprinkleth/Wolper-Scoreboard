#include "ScoreboardMute.h"

#include <algorithm>
#include <cstdint>
#include <mutex>
#include <vector>

#include "SDK/PL_Basic.hpp"
#include "src/Platform/ModuleScanner.h"
#include "src/Platform/ReadableMemory.h"
#include "src/Platform/RelativeAddress.h"

namespace {
    // Hi-Rez's native identity is separate from UE3's eight-byte FUniqueNetId.
    struct VoicePlayerId {
        std::uint64_t account = 0;
        std::uint64_t platform = 0;
        std::uint32_t player = 0;
    };

    struct NativeApi {
        void* (*chatManager)() = nullptr;
        bool (*chatMuted)(void*, const SDK::FString*) = nullptr;
        void (*chatMute)(void*, const SDK::FString*) = nullptr;
        void (*chatUnmute)(void*, const SDK::FString*) = nullptr;
        void** backendClient = nullptr;
        bool (*voicePlayerId)(VoicePlayerId*, std::uint64_t) = nullptr;
        void (*voiceMute)(void*, const VoicePlayerId*, bool) = nullptr;
        bool (*voiceMuted)(void*, const VoicePlayerId*) = nullptr;
        int* (*voicePreference)(void*, const VoicePlayerId*) = nullptr;
        std::size_t voicePreferencesOffset = 0;
    };

    NativeApi g_api;
    bool g_resolved = false;

    struct Request {
        std::string playerId;
        std::string name;
        std::uint64_t session = 0;
        ScoreboardMute::Channel channel = ScoreboardMute::Channel::Chat;
        bool muted = false;
    };
    std::mutex g_requestMutex;
    std::vector<Request> g_requests;
    std::vector<Request> g_currentRequests;
    std::uint64_t g_session = 1;

    void ResolveNativeApi() {
        if (g_resolved) return;
        g_resolved = true;
        const auto chat = ModuleScanner::FindPattern("40 53 48 83 EC 20 48 8B DA E8 ?? ?? ?? ?? 48 8B D3 48 8B C8 E8 ?? ?? ?? ?? 84 C0 74 15 E8 ?? ?? ?? ?? 48 8B D3 48 8B C8 48 83 C4 20 5B E9 ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B D3 48 8B C8 48 83 C4 20 5B E9", L"Paladins.exe");
        if (chat) {
            g_api.chatManager = RelativeAddress::ResolveCallTarget<decltype(g_api.chatManager)>(chat + 9);
            g_api.chatMuted = RelativeAddress::ResolveCallTarget<decltype(g_api.chatMuted)>(chat + 20);
            g_api.chatUnmute = RelativeAddress::ResolveCallTarget<decltype(g_api.chatUnmute)>(chat + 45);
            g_api.chatMute = RelativeAddress::ResolveCallTarget<decltype(g_api.chatMute)>(chat + 66);
        }

        // The native scoreboard supplies the backend pointer and identity builder.
        const auto voice = ModuleScanner::FindPattern("48 89 5C 24 08 57 48 83 EC 40 48 8B 05 ?? ?? ?? ?? 41 8B F8 48 8B 98 80 04 00 00 48 85 DB 0F 84 ?? ?? ?? ?? 48 8B 9B F8 01 00 00 48 85 DB 74 ?? 83 FA 04", L"Paladins.exe");
        const auto setter = ModuleScanner::FindPattern("48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 40 48 8B 02 48 8B FA 41 0F B6 F0 48 89 44 24 20 48 8B 42 08 48 8B D9 48 89 44 24 28 8B 42 10 48 8D 54 24 20 89 44 24 30 E8", L"Paladins.exe");
        const auto getter = ModuleScanner::FindPattern("48 89 5C 24 10 48 89 7C 24 18 55 48 8D AC 24 90 FE FF FF 48 81 EC 70 02 00 00", L"Paladins.exe");
        if (voice && setter && getter && voice[0x8d] == 0xe8 && setter[0x3b] == 0x48 && setter[0x3c] == 0x8d && setter[0x3d] == 0x8b && setter[0x45] == 0xe8) {
            g_api.backendClient = RelativeAddress::ResolveRipRelativeTarget<void**>(voice + 10);
            g_api.voicePlayerId = RelativeAddress::ResolveCallTarget<decltype(g_api.voicePlayerId)>(voice + 0x8d);
            g_api.voiceMute = reinterpret_cast<decltype(g_api.voiceMute)>(setter);
            g_api.voiceMuted = reinterpret_cast<decltype(g_api.voiceMuted)>(getter);
            g_api.voicePreference = RelativeAddress::ResolveCallTarget<decltype(g_api.voicePreference)>(setter + 0x45);
            g_api.voicePreferencesOffset = *reinterpret_cast<const std::uint32_t*>(setter + 0x3e);
        }
    }

    void* VoiceInterface(ReadableMemory::RegionCache& memory) {
        __try {
            if (!g_api.backendClient || !memory.IsReadable(g_api.backendClient, sizeof(void*))) return nullptr;
            const auto client = static_cast<const std::uint8_t*>(*g_api.backendClient);
            if (!memory.IsReadable(client, 0x488)) return nullptr;
            const auto services = *reinterpret_cast<const std::uint8_t* const*>(client + 0x480);
            if (!memory.IsReadable(services, 0x200)) return nullptr;
            auto* voice = *reinterpret_cast<void* const*>(services + 0x1f8);
            if (!memory.IsReadable(voice, (std::max)(std::size_t(0x2d8), g_api.voicePreferencesOffset + 16))) return nullptr;
            const auto vtable = *static_cast<void***>(voice);
            if (!memory.IsReadable(vtable, 0xe0) || vtable[0xa8 / 8] != reinterpret_cast<void*>(g_api.voiceMute) || vtable[0xd8 / 8] != reinterpret_cast<void*>(g_api.voiceMuted)) return nullptr;
            // Vivox owns this connection; resolve it again on each collection pass.
            const auto connection = *reinterpret_cast<void* const*>(static_cast<const std::uint8_t*>(voice) + 0x2d0);
            return memory.IsReadable(connection, 0x45c) ? voice : nullptr;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return nullptr;
        }
    }

    bool ReadChat(const SDK::FString& name, bool& muted, const bool* desired) {
        if (!g_api.chatManager) return false;
        __try {
            auto* manager = g_api.chatManager();
            if (!manager) return false;
            muted = g_api.chatMuted(manager, &name);
            if (desired && muted != *desired) {
                (*desired ? g_api.chatMute : g_api.chatUnmute)(manager, &name);
                muted = g_api.chatMuted(manager, &name);
            }
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    bool ReadVoice(void* voice, int playerId, bool& muted, const bool* desired) {
        if (!voice || playerId <= 0) return false;
        __try {
            VoicePlayerId identity;
            if (!g_api.voicePlayerId(&identity, static_cast<std::uint64_t>(playerId))) return false;
            muted = g_api.voiceMuted(voice, &identity);
            if (desired) {
                // Always store the preference, including before this talker joins.
                g_api.voiceMute(voice, &identity, *desired);
                muted = g_api.voiceMuted(voice, &identity);
            }
            // The saved preference also covers talkers who have not joined yet.
            // Vivox's participant getter can lag until its asynchronous reply.
            const int preference = *g_api.voicePreference(static_cast<std::uint8_t*>(voice) + g_api.voicePreferencesOffset, &identity);
            if (preference != 0) muted = preference == 2;
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }
} // namespace

namespace ScoreboardMute {
    void QueueToggle(const Scoreboard::PlayerEntry& player, Channel channel) {
        if (player.isLocal || player.isBot || player.playerId.empty()) return;
        const bool chat = channel == Channel::Chat;
        if (chat ? !player.canMuteChat : !player.canMuteVoice) return;
        std::lock_guard lock(g_requestMutex);
        if (player.muteSession != g_session) return;
        const Request request{player.playerId, player.name, player.muteSession, channel, !(chat ? player.chatMuted : player.voiceMuted)};
        const auto existing = std::find_if(g_requests.begin(), g_requests.end(), [&](const Request& pending) { return pending.playerId == request.playerId && pending.name == request.name && pending.channel == channel; });
        if (existing != g_requests.end()) {
            *existing = request;
        } else if (g_requests.size() < 32) {
            g_requests.push_back(request);
        }
    }

    void BeginCollection() {
        std::lock_guard lock(g_requestMutex);
        g_currentRequests.clear();
        g_currentRequests.swap(g_requests);
    }

    void UpdatePlayer(Scoreboard::PlayerEntry& player, const SDK::FString& name, int playerId) {
        player.muteSession = g_session;
        if (player.isLocal || player.isBot || playerId <= 0 || !name.IsValid() || !*name.c_str()) return;
        ResolveNativeApi();
        const bool* chatDesired = nullptr;
        const bool* voiceDesired = nullptr;
        for (const Request& request : g_currentRequests) {
            if (request.session != g_session || request.playerId != player.playerId || request.name != player.name) continue;
            (request.channel == Channel::Chat ? chatDesired : voiceDesired) = &request.muted;
        }
        player.canMuteChat = ReadChat(name, player.chatMuted, chatDesired);
        ReadableMemory::RegionCache memory;
        player.canMuteVoice = ReadVoice(VoiceInterface(memory), playerId, player.voiceMuted, voiceDesired);
    }

    void Reset() {
        std::lock_guard lock(g_requestMutex);
        ++g_session;
        g_requests.clear();
        g_currentRequests.clear();
    }
} // namespace ScoreboardMute
