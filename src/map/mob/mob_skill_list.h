#pragma once

#include "db/database.h"

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace bahamut::map
{

inline constexpr std::string_view kGetMobSkillListsSql =
    "SELECT skill_list_id, skill_id FROM mob_skill_lists "
    "ORDER BY skill_list_id, skill_id";

class MobSkillListCatalog
{
public:
    void Add(std::uint32_t skillListId, std::uint32_t skillId);

    [[nodiscard]] const std::vector<std::uint32_t>* Find(
        std::uint32_t skillListId) const noexcept;

    [[nodiscard]] std::size_t Size() const noexcept
    {
        return entries_.size();
    }

private:
    std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> entries_;
};

enum class MobSkillListsError
{
    None,
    QueryFailed,
    InvalidRow
};

struct MobSkillListsResult
{
    MobSkillListsError  error = MobSkillListsError::None;
    db::DbStatus        dbStatus;
    MobSkillListCatalog catalog;

    [[nodiscard]] bool Succeeded() const;
};

class QueryMobSkillLists
{
public:
    [[nodiscard]] MobSkillListsResult GetMobSkillLists();
};

} // namespace bahamut::map
