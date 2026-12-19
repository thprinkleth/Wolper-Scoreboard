#pragma once

#include <cstdint>
#include <optional>

#include "SDK.hpp"
#include "src/Platform/ReadableMemory.h"

// The lobby's native roster behind UIData_Match: one record per player, both
// teams included, outside the UObject data.
namespace LobbyRoster {
    // The member's roster record, or null.
    const std::uint8_t* Record(ReadableMemory::RegionCache& memory, const UUIData_MatchMember* member);

    // The member's team (1 or 2), or nullopt when the record is unavailable or
    // has no team yet.
    std::optional<int> Team(const UUIData_MatchMember* member);
} // namespace LobbyRoster
