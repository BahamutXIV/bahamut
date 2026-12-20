#pragma once

#include "zone/server_zone.h"
#include "zone/zone_ownership.h"
#include "zone/zone_record.h"

#include <optional>

namespace bahamut::map
{

enum class ZoneOwnershipLoadError
{
    None,
    QueryFailed,
    InvalidRow,
    NoZones,
    NoZonesForEndpoint
};

struct ZoneOwnershipLoadResult
{
    std::optional<ZoneOwnership> ownership;
    ZoneOwnershipLoadError       error           = ZoneOwnershipLoadError::None;
    ServerZoneRepositoryError    repositoryError = ServerZoneRepositoryError::None;
    db::DbStatus                 dbStatus;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] ZoneOwnershipLoadResult LoadZoneOwnership(const ZoneEndpoint& bindEndpoint);

} // namespace bahamut::map
