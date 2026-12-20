#include "battle_npc_appearances.h"

#include "actor/appearance_packing.h"

#include <memory>
#include <optional>
#include <string>

namespace bahamut::map
{
namespace
{

// A complete row contains the id and packed appearance columns.
inline constexpr std::uint32_t kBattleNpcAppearanceColumnCount = 40;

[[nodiscard]] std::optional<MapBattleNpcAppearanceEntry> makeBattleNpcAppearanceEntry(const db::ResultSet& rset)
{
    if (rset.IsNull("id"))
    {
        return std::nullopt;
    }

    MapBattleNpcAppearanceEntry entry;
    entry.actorClassId = rset.Get<std::uint32_t>("id");
    entry.appearance   = MakeActorAppearance(ReadActorAppearanceColumns(rset));
    return entry;
}

} // namespace

bool BattleNpcAppearancesResult::Succeeded() const
{
    return error == BattleNpcAppearancesError::None && dbStatus.Succeeded();
}

BattleNpcAppearancesResult QueryBattleNpcAppearances::GetBattleNpcAppearances()
{
    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kGetBattleNpcAppearanceSql));
    if (rset == nullptr)
    {
        return { BattleNpcAppearancesError::QueryFailed, { db::DbError::QueryFailed, "actor_class_graphic query failed" }, {} };
    }

    if (rset->ColumnCount() < kBattleNpcAppearanceColumnCount)
    {
        return { BattleNpcAppearancesError::InvalidRow, { db::DbError::QueryFailed, "actor_class_graphic query returned an invalid row" }, {} };
    }

    BattleNpcAppearancesResult result;
    for (std::size_t rowIndex = 0; rset->Next(); ++rowIndex)
    {
        std::optional<MapBattleNpcAppearanceEntry> entry = makeBattleNpcAppearanceEntry(*rset);
        if (!entry.has_value())
        {
            // Include the actor class id when reporting a malformed row.
            const std::string idText = rset->IsNull("id")
                                           ? std::string("unavailable")
                                           : std::to_string(rset->Get<std::uint32_t>("id"));
            return {
                BattleNpcAppearancesError::InvalidRow,
                { db::DbError::QueryFailed,
                  "actor_class_graphic query returned an invalid row (index " + std::to_string(rowIndex) + ", actor class id " + idText + ")" },
                {}
            };
        }

        result.entries.push_back(std::move(*entry));
    }

    return result;
}

} // namespace bahamut::map
