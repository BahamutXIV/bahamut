#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "zone/zone_record.h"

namespace bahamut::world
{

class ZoneServer
{
public:
    ZoneServer(ZoneEndpoint endpoint, std::uint32_t firstZoneId);

    [[nodiscard]] const ZoneEndpoint&            Endpoint() const;
    [[nodiscard]] std::span<const std::uint32_t> OwnedZoneIds() const;
    [[nodiscard]] bool                           OwnsZone(std::uint32_t zoneId) const;

    void AddLoadedZone(std::uint32_t zoneId);

private:
    ZoneEndpoint               endpoint_;
    std::vector<std::uint32_t> ownedZoneIds_;
};

} // namespace bahamut::world
