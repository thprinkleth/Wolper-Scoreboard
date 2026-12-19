#include "DraftPicks.h"

#include "src/Features/ScoreboardFormat.h"

namespace DraftPicks {
    void EnsureInstalled() {}

    std::string Champion(const UUIDataManager*, const UUIData_MatchMember* member, bool isAlly) {
        if (!isAlly || !member->m_pSelectedChamp) return {};
        const UUIDataChampion* champion = member->m_pSelectedChamp->m_pChampion;
        return champion && champion->m_sName.IsValid() ? ScoreboardFormat::Utf8(champion->m_sName.c_str(), "") : std::string();
    }
} // namespace DraftPicks
