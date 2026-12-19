#include "DraftLobby.h"

#include <cstddef>
#include <cstdint>

#include "src/Features/LobbyRoster.h"
#include "src/Platform/ModuleScanner.h"
#include "src/Platform/ReadableMemory.h"

namespace {
    using IsAllyFn = int (*)(const UUIData_MatchMember*);

    // Message field 0x540: the player's champion-select step. The lobby
    // screen treats 3 as picking, 4 as a chosen champion and 5 as locked in.
    constexpr std::size_t kRecordPickStateOffset = 0xC4;
    constexpr int kPickStateLockedIn = 5;

    IsAllyFn NativeIsAlly() {
        // UIData_MatchMember's ally test.
        static const IsAllyFn isAlly = reinterpret_cast<IsAllyFn>(ModuleScanner::FindPattern("48 89 5C 24 08 57 48 83 EC 20 48 8B F9 E8 ?? ?? ?? ?? 48 85 C0 74 1D 48 8B C8 E8 ?? ?? ?? ?? 8B D8 85 C0 75 3E 33 C9 8B C1 48 8B 5C 24 30 48 83 C4 20 5F C3 48 8B 05 ?? ?? ?? ?? 48 8B 88 38 01 00 00", L"Paladins.exe"));
        return isAlly;
    }

    template<typename T>
    bool Read(ReadableMemory::RegionCache& memory, const void* address, T* value) {
        if (!memory.IsReadable(address, sizeof(T))) return false;
        *value = *static_cast<const T*>(address);
        return true;
    }
} // namespace

namespace DraftLobby {
    std::optional<bool> IsAlly(const UUIData_MatchMember* member) {
        const IsAllyFn isAlly = NativeIsAlly();
        if (!isAlly || !member) return std::nullopt;
        return isAlly(member) != 0;
    }

    std::optional<bool> IsLockedIn(const UUIData_MatchMember* member) {
        ReadableMemory::RegionCache memory;
        const std::uint8_t* record = LobbyRoster::Record(memory, member);
        int pickState = 0;
        if (!record || !Read(memory, record + kRecordPickStateOffset, &pickState)) return std::nullopt;
        return pickState >= kPickStateLockedIn;
    }
} // namespace DraftLobby
