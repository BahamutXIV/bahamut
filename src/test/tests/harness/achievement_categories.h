#pragma once

#include "db/database.h"
#include "harness/require.h"

#include <cstdint>
#include <initializer_list>

namespace bahamut::test
{

// Completes the master rows, as talking to the category NPC does.
inline void UnlockAchievementCategories(std::uint32_t characterId, std::initializer_list<std::uint32_t> categoryIds)
{
    for (const auto categoryId : categoryIds)
    {
        const auto saved = bahamut::db::PreparedStmt(
            "INSERT INTO chara_achievements (character_id, achievement_id, completed_at) VALUES (?, ?, UNIX_TIMESTAMP())",
            characterId,
            categoryId);
        BAHAMUT_REQUIRE(saved != nullptr, "achievement category unlock should save");
    }
}

} // namespace bahamut::test
