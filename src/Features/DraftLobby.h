#pragma once

#include <optional>

#include "SDK.hpp"

// Native champion-select state behind UIData_Match. The lobby keeps one roster
// record per player, both teams included, outside the UObject data.
namespace DraftLobby {
    // The lobby's own ally test, or nullopt when its code was not found.
    std::optional<bool> IsAlly(const UUIData_MatchMember* member);

    // Whether the member has locked in their champion rather than only chosen
    // it, or nullopt when the lobby record is unavailable.
    std::optional<bool> IsLockedIn(const UUIData_MatchMember* member);
} // namespace DraftLobby
