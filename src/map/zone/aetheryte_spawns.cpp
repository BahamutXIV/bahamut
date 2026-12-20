#include "zone/aetheryte_spawns.h"

#include "db/row_readers.h"

#include <memory>
#include <optional>
#include <string>

namespace bahamut::map
{
namespace
{

[[nodiscard]] std::optional<AetheryteSpawn> makeAetheryteSpawn(const db::ResultSet& rset)
{
    if (rset.IsNull("aetheryte_id") || rset.IsNull("zone_id"))
    {
        return std::nullopt;
    }

    std::optional<double> x        = ReadFloat(rset, "position_x");
    std::optional<double> y        = ReadFloat(rset, "position_y");
    std::optional<double> z        = ReadFloat(rset, "position_z");
    std::optional<double> rotation = ReadFloat(rset, "rotation");

    if (!x.has_value() || !y.has_value() || !z.has_value() || !rotation.has_value())
    {
        return std::nullopt;
    }

    return AetheryteSpawn{
        rset.Get<std::uint32_t>("aetheryte_id"),
        rset.Get<std::uint32_t>("zone_id"),
        CharacterPosition{ *x, *y, *z, *rotation }
    };
}

} // namespace

bool AetheryteSpawnsResult::Succeeded() const
{
    return error == AetheryteSpawnsError::None && dbStatus.Succeeded();
}

AetheryteSpawnsResult QueryAetheryteSpawns::GetAetheryteSpawns()
{
    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kGetAetheryteSpawnsSql));
    if (rset == nullptr)
    {
        return { AetheryteSpawnsError::QueryFailed, { db::DbError::QueryFailed, "aetheryte_spawns query failed" }, {} };
    }

    AetheryteSpawnsResult result;
    while (rset->Next())
    {
        std::optional<AetheryteSpawn> spawn = makeAetheryteSpawn(*rset);
        if (!spawn.has_value())
        {
            return {
                AetheryteSpawnsError::InvalidRow,
                { db::DbError::QueryFailed,
                  "aetheryte_spawns query returned an invalid row" },
                {}
            };
        }

        result.spawns.push_back(std::move(*spawn));
    }

    return result;
}

} // namespace bahamut::map
