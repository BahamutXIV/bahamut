#pragma once

#include "db/database.h"

#include <cstdint>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace bahamut::map
{

inline constexpr std::string_view kGetMobSpellListsSql =
    "SELECT spell_list_id, spell_id FROM mob_spell_lists "
    "ORDER BY spell_list_id, spell_id";

class MobSpellListCatalog
{
public:
    void Add(std::uint32_t spellListId, std::uint32_t spellId);

    [[nodiscard]] const std::vector<std::uint32_t>* Find(
        std::uint32_t spellListId) const noexcept;

private:
    std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> entries_;
};

enum class MobSpellListsError
{
    None,
    QueryFailed,
    InvalidRow
};

struct MobSpellListsResult
{
    MobSpellListsError  error = MobSpellListsError::None;
    db::DbStatus        dbStatus;
    MobSpellListCatalog catalog;

    [[nodiscard]] bool Succeeded() const;
};

class QueryMobSpellLists
{
public:
    [[nodiscard]] MobSpellListsResult GetMobSpellLists();
};

} // namespace bahamut::map
