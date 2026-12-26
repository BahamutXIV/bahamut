#include "zone/zone_definitions.h"

#include "db/row_readers.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace bahamut::map
{
namespace
{

[[nodiscard]] std::optional<bool> ReadBool(const db::ResultSet& rset, const std::string& key)
{
    if (rset.IsNull(key))
    {
        return std::nullopt;
    }

    const std::uint32_t value = rset.Get<std::uint32_t>(key);
    if (value > 1)
    {
        return std::nullopt;
    }

    return value == 1;
}

[[nodiscard]] std::optional<ZoneDefinition> makeZoneDefinition(const db::ResultSet& rset)
{
    if (rset.IsNull("id") || rset.IsNull("zone_name") || rset.IsNull("class_path"))
    {
        return std::nullopt;
    }

    std::optional<std::uint16_t> regionId       = ReadUInt16(rset, "region_id");
    std::optional<std::uint16_t> dayMusic       = ReadUInt16(rset, "day_music");
    std::optional<std::uint16_t> nightMusic     = ReadUInt16(rset, "night_music");
    std::optional<std::uint16_t> battleMusic    = ReadUInt16(rset, "battle_music");
    std::optional<bool>          isIsolated     = ReadBool(rset, "is_isolated");
    std::optional<bool>          isInn          = ReadBool(rset, "is_inn");
    std::optional<bool>          canRideChocobo = ReadBool(rset, "can_ride_chocobo");
    std::optional<bool>          canStealth     = ReadBool(rset, "can_stealth");
    std::optional<bool>          isInstanceRaid = ReadBool(rset, "is_instance_raid");
    std::optional<bool>          loadNavMesh    = ReadBool(rset, "load_nav_mesh");
    std::optional<bool>          isWard         = ReadBool(rset, "is_ward");

    if (!regionId.has_value() || !dayMusic.has_value() || !nightMusic.has_value() || !battleMusic.has_value() || !isIsolated.has_value() || !isInn.has_value() || !canRideChocobo.has_value() || !canStealth.has_value() || !isInstanceRaid.has_value() || !loadNavMesh.has_value() || !isWard.has_value())
    {
        return std::nullopt;
    }

    return ZoneDefinition{
        rset.Get<std::uint32_t>("id"),
        rset.Get<std::string>("zone_name"),
        rset.Get<std::string>("place_name"),
        *regionId,
        rset.Get<std::string>("class_path"),
        *dayMusic,
        *nightMusic,
        *battleMusic,
        *isIsolated,
        *isInn,
        *canRideChocobo,
        *canStealth,
        *isInstanceRaid,
        *loadNavMesh,
        *isWard
    };
}

} // namespace

bool ZoneDefinitionsResult::Succeeded() const
{
    return error == ZoneDefinitionsError::None && dbStatus.Succeeded();
}

QueryZoneDefinitions::QueryZoneDefinitions(ZoneEndpoint bindEndpoint)
: bindEndpoint_(std::move(bindEndpoint))
{
}

ZoneDefinitionsResult QueryZoneDefinitions::GetZoneDefinitions()
{
    std::unique_ptr<db::ResultSet> rset;
    if (bindEndpoint_.has_value())
    {
        rset = db::PreparedStmt(std::string(kGetMapZoneDefinitionsSql), bindEndpoint_->serverIp, bindEndpoint_->serverPort);
    }
    else
    {
        rset = db::PreparedStmt(std::string(kGetAllMapZoneDefinitionsSql));
    }

    if (rset == nullptr)
    {
        return { ZoneDefinitionsError::QueryFailed, { db::DbError::QueryFailed, "zones zone definition query failed" }, {} };
    }

    ZoneDefinitionsResult result;
    while (rset->Next())
    {
        std::optional<ZoneDefinition> zone = makeZoneDefinition(*rset);
        if (!zone.has_value())
        {
            return {
                ZoneDefinitionsError::InvalidRow,
                { db::DbError::QueryFailed, "zones zone definition query returned an invalid row" },
                {}
            };
        }

        result.zones.push_back(std::move(*zone));
    }

    return result;
}

} // namespace bahamut::map
