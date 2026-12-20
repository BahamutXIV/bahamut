#include "mob/mob_skill_list.h"

#include <algorithm>
#include <memory>
#include <string>

namespace bahamut::map
{

void MobSkillListCatalog::Add(
    const std::uint32_t skillListId,
    const std::uint32_t skillId)
{
    if (skillListId == 0U || skillId == 0U)
    {
        return;
    }

    std::vector<std::uint32_t>& skills = entries_[skillListId];
    if (std::find(skills.begin(), skills.end(), skillId) == skills.end())
    {
        skills.push_back(skillId);
    }
}

const std::vector<std::uint32_t>* MobSkillListCatalog::Find(
    const std::uint32_t skillListId) const noexcept
{
    const auto found = entries_.find(skillListId);
    return found == entries_.end() ? nullptr : &found->second;
}

bool MobSkillListsResult::Succeeded() const
{
    return error == MobSkillListsError::None && dbStatus.Succeeded();
}

MobSkillListsResult QueryMobSkillLists::GetMobSkillLists()
{
    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kGetMobSkillListsSql));
    if (rset == nullptr)
    {
        return { MobSkillListsError::QueryFailed,
                 { db::DbError::QueryFailed, "mob_skill_lists query failed" },
                 {} };
    }

    if (rset->ColumnCount() < 2U)
    {
        return { MobSkillListsError::InvalidRow,
                 { db::DbError::QueryFailed,
                   "mob_skill_lists query returned an invalid row" },
                 {} };
    }

    MobSkillListsResult result;
    while (rset->Next())
    {
        if (rset->IsNull("skill_list_id") || rset->IsNull("skill_id"))
        {
            return { MobSkillListsError::InvalidRow,
                     { db::DbError::QueryFailed,
                       "mob_skill_lists query returned a null key" },
                     {} };
        }
        result.catalog.Add(
            rset->Get<std::uint32_t>("skill_list_id"),
            rset->Get<std::uint32_t>("skill_id"));
    }
    return result;
}

} // namespace bahamut::map
