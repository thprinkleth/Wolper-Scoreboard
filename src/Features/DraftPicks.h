#pragma once

#include <string>

#include "SDK.hpp"

// The champion each draft member shows as picked.
namespace DraftPicks {
    // Called on the game thread before any draft.
    void EnsureInstalled();

    // The member's pick, or empty. isAlly is the game's own word that the
    // member is on the local player's team; a name match is not enough.
    std::string Champion(const UUIDataManager* data, const UUIData_MatchMember* member, bool isAlly);
} // namespace DraftPicks
