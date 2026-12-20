#include "zone/zone_entrances.h"

#include "db/row_readers.h"

#include <limits>
#include <memory>
#include <optional>
#include <string>

namespace bahamut::map
{
namespace
{

inline constexpr std::uint32_t kDefaultZoneEntrancePrivateAreaType = 1;

[[nodiscard]] std::optional<std::uint8_t> ReadUInt8(const db::ResultSet& rset, const std::string& key)
{
    if (rset.IsNull(key))
    {
        return std::nullopt;
    }

    const std::uint32_t value = rset.Get<std::uint32_t>(key);
    if (value > std::numeric_limits<std::uint8_t>::max())
    {
        return std::nullopt;
    }

    return static_cast<std::uint8_t>(value);
}

[[nodiscard]] std::optional<ZoneEntrance> makeZoneEntrance(const db::ResultSet& rset)
{
    if (rset.IsNull("id") || rset.IsNull("zone_id") || rset.IsNull("spawn_x") || rset.IsNull("spawn_y") || rset.IsNull("spawn_z") || rset.IsNull("spawn_rotation"))
    {
        return std::nullopt;
    }

    std::optional<std::string> privateAreaName;
    ReadOptionalString(rset, "private_area_name", privateAreaName);
    std::optional<std::uint8_t> spawnType = ReadUInt8(rset, "spawn_type");

    if (!spawnType.has_value())
    {
        return std::nullopt;
    }

    return ZoneEntrance{
        rset.Get<std::uint32_t>("id"),
        rset.Get<std::uint32_t>("zone_id"),
        std::move(privateAreaName),
        kDefaultZoneEntrancePrivateAreaType,
        *spawnType,
        CharacterPosition{
            rset.Get<double>("spawn_x"),
            rset.Get<double>("spawn_y"),
            rset.Get<double>("spawn_z"),
            rset.Get<double>("spawn_rotation") }
    };
}

} // namespace

bool ZoneEntrancesResult::Succeeded() const
{
    return error == ZoneEntrancesError::None && dbStatus.Succeeded();
}

ZoneEntrancesResult QueryZoneEntrances::GetZoneEntrances()
{
    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kGetMapZoneEntrancesSql));
    if (rset == nullptr)
    {
        return { ZoneEntrancesError::QueryFailed, { db::DbError::QueryFailed, "zone_entrances query failed" }, {} };
    }

    ZoneEntrancesResult result;
    while (rset->Next())
    {
        std::optional<ZoneEntrance> entrance = makeZoneEntrance(*rset);
        if (!entrance.has_value())
        {
            return {
                ZoneEntrancesError::InvalidRow,
                { db::DbError::QueryFailed,
                  "zone_entrances query returned an invalid row" },
                {}
            };
        }

        result.entrances.push_back(std::move(*entrance));
    }

    return result;
}

} // namespace bahamut::map
