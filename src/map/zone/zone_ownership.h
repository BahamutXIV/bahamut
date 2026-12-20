#pragma once

#include <cstdint>
#include <span>
#include <unordered_set>
#include <vector>

#include "zone/zone_record.h"

namespace bahamut::map
{

class ZoneOwnership
{
public:
    explicit ZoneOwnership(ZoneEndpoint bindEndpoint);

    [[nodiscard]] const ZoneEndpoint&            BindEndpoint() const;
    [[nodiscard]] bool                           OwnsZone(std::uint32_t zoneId) const;
    [[nodiscard]] std::span<const std::uint32_t> ZoneIds() const;

    void AddZone(std::uint32_t zoneId);

private:
    ZoneEndpoint                      bindEndpoint_;
    std::vector<std::uint32_t>        zoneIds_;
    std::unordered_set<std::uint32_t> zoneSet_;
};

[[nodiscard]] ZoneOwnership BuildZoneOwnership(
    const ZoneEndpoint&               bindEndpoint,
    std::span<const ServerZoneRecord> records);

} // namespace bahamut::map
