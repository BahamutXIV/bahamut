#include "mob/mob_spell_list.h"

#include <algorithm>
#include <limits>
#include <memory>
#include <string>

namespace bahamut::map
{

void MobSpellListCatalog::Add(
    const std::uint32_t spellListId,
    const std::uint32_t spellId)
{
    if (spellListId == 0U || spellId == 0U)
    {
        return;
    }

    std::vector<std::uint32_t>& spells = entries_[spellListId];
    if (std::find(spells.begin(), spells.end(), spellId) == spells.end())
    {
        spells.push_back(spellId);
    }
}

const std::vector<std::uint32_t>* MobSpellListCatalog::Find(
    const std::uint32_t spellListId) const noexcept
{
    const auto found = entries_.find(spellListId);
    return found == entries_.end() ? nullptr : &found->second;
}

bool MobSpellListsResult::Succeeded() const
{
    return error == MobSpellListsError::None && dbStatus.Succeeded();
}

MobSpellListsResult QueryMobSpellLists::GetMobSpellLists()
{
    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kGetMobSpellListsSql));
    if (rset == nullptr)
    {
        return { MobSpellListsError::QueryFailed,
                 { db::DbError::QueryFailed, "mob_spell_lists query failed" },
                 {} };
    }

    if (rset->ColumnCount() < 2U)
    {
        return { MobSpellListsError::InvalidRow,
                 { db::DbError::QueryFailed,
                   "mob_spell_lists query returned an invalid row" },
                 {} };
    }

    MobSpellListsResult result;
    while (rset->Next())
    {
        if (rset->IsNull("spell_list_id") || rset->IsNull("spell_id"))
        {
            return { MobSpellListsError::InvalidRow,
                     { db::DbError::QueryFailed,
                       "mob_spell_lists query returned a null key" },
                     {} };
        }
        const auto listId  = rset->Get<std::int64_t>("spell_list_id");
        const auto spellId = rset->Get<std::int64_t>("spell_id");
        if (listId <= 0 || spellId <= 0 ||
            listId > std::numeric_limits<std::uint32_t>::max() ||
            spellId > std::numeric_limits<std::uint32_t>::max())
        {
            return { MobSpellListsError::InvalidRow,
                     { db::DbError::QueryFailed,
                       "mob_spell_lists query returned an invalid key" },
                     {} };
        }
        result.catalog.Add(
            static_cast<std::uint32_t>(listId),
            static_cast<std::uint32_t>(spellId));
    }
    return result;
}

} // namespace bahamut::map
