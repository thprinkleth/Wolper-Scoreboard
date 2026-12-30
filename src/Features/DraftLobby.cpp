#include "DraftLobby.h"

#include <cstddef>
#include <cstdint>

#include "src/Features/LobbyRoster.h"
#include "src/Platform/ReadableMemory.h"

namespace {
    // Message field 0x540: the player's champion-select step. The lobby
    // screen treats 3 as picking, 4 as a chosen champion and 5 as locked in.
    constexpr std::size_t kRecordPickStateOffset = 0xC4;
    constexpr int kPickStateLockedIn = 5;

    template<typename T>
    bool Read(ReadableMemory::RegionCache& memory, const void* address, T* value) {
        if (!memory.IsReadable(address, sizeof(T))) return false;
        *value = *static_cast<const T*>(address);
        return true;
    }
} // namespace

namespace DraftLobby {
    std::optional<bool> IsLockedIn(const UUIData_MatchMember* member) {
        ReadableMemory::RegionCache memory;
        const std::uint8_t* record = LobbyRoster::Record(memory, member);
        int pickState = 0;
        if (!record || !Read(memory, record + kRecordPickStateOffset, &pickState)) return std::nullopt;
        return pickState >= kPickStateLockedIn;
    }
} // namespace DraftLobby
