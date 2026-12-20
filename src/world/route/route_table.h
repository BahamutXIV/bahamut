#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

#include "zone/zone_record.h"
#include "zone_server.h"

namespace bahamut::world
{

enum class RouteTableError
{
    None,
    MissingEndpoint,
    DuplicateZoneId
};

class RouteTable
{
public:
    [[nodiscard]] std::span<const ZoneServer> ZoneServers() const;
    [[nodiscard]] const ZoneServer*           GetZoneServer(std::uint32_t zoneId) const;
    [[nodiscard]] std::size_t                 ZoneServerCount() const;
    [[nodiscard]] std::size_t                 ZoneCount() const;

    [[nodiscard]] RouteTableError AddServerZone(const ServerZoneRecord& record);

private:
    std::vector<ZoneServer>                        zoneServers_;
    std::unordered_map<std::uint32_t, std::size_t> zoneToServer_;
};

struct RouteTableBuildResult
{
    std::optional<RouteTable> table;
    RouteTableError           error  = RouteTableError::None;
    std::uint32_t             zoneId = 0;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] RouteTableBuildResult BuildRouteTable(std::span<const ServerZoneRecord> records);

} // namespace bahamut::world
