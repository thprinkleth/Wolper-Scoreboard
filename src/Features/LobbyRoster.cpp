#include "LobbyRoster.h"

#include <cstddef>

#include "src/Game/MatchMessages.h"

namespace {
    // Roster vtable slot 0x30: copies the record at a member's m_nMctsMatchIndex.
    using GetRecordFn = bool (*)(void* roster, unsigned index, const std::uint8_t** record);

    constexpr std::size_t kLobbyRosterOffset = 0x138;
    constexpr std::size_t kGetRecordSlot = 0x30 / sizeof(void*);
    // Message field 0x444 (TASK_FORCE).
    constexpr std::size_t kRecordTeamOffset = 0x6D;

    template<typename T>
    bool Read(ReadableMemory::RegionCache& memory, const void* address, T* value) {
        if (!memory.IsReadable(address, sizeof(T))) return false;
        *value = *static_cast<const T*>(address);
        return true;
    }
} // namespace

namespace LobbyRoster {
    const std::uint8_t* Record(ReadableMemory::RegionCache& memory, const UUIData_MatchMember* member) {
        void* lobby = MatchMessages::Client();
        void* roster = nullptr;
        void* const* vtable = nullptr;
        GetRecordFn getRecord = nullptr;
        if (!member || member->m_nMctsMatchIndex < 0 || !lobby) return nullptr;
        if (!Read(memory, static_cast<const std::uint8_t*>(lobby) + kLobbyRosterOffset, &roster) || !roster) return nullptr;
        if (!Read(memory, roster, &vtable) || !Read(memory, vtable + kGetRecordSlot, &getRecord) || !getRecord) return nullptr;

        const std::uint8_t* record = nullptr;
        return getRecord(roster, static_cast<unsigned>(member->m_nMctsMatchIndex), &record) ? record : nullptr;
    }

    std::optional<int> Team(const UUIData_MatchMember* member) {
        ReadableMemory::RegionCache memory;
        const std::uint8_t* record = Record(memory, member);
        std::uint8_t team = 0;
        if (!record || !Read(memory, record + kRecordTeamOffset, &team) || (team != 1 && team != 2)) return std::nullopt;
        return team;
    }
} // namespace LobbyRoster
