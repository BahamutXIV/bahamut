#include "zone/zone_ownership_loader.h"

#include <utility>

namespace bahamut::map
{
namespace
{

[[nodiscard]] ZoneOwnershipLoadError toLoadError(ServerZoneRepositoryError error)
{
    switch (error)
    {
        case ServerZoneRepositoryError::None:
            return ZoneOwnershipLoadError::None;
        case ServerZoneRepositoryError::QueryFailed:
            return ZoneOwnershipLoadError::QueryFailed;
        case ServerZoneRepositoryError::InvalidRow:
            return ZoneOwnershipLoadError::InvalidRow;
    }

    return ZoneOwnershipLoadError::InvalidRow;
}

} // namespace

bool ZoneOwnershipLoadResult::Succeeded() const
{
    return ownership.has_value() && error == ZoneOwnershipLoadError::None && dbStatus.Succeeded();
}

ZoneOwnershipLoadResult LoadZoneOwnership(const ZoneEndpoint& bindEndpoint)
{
    ServerZoneRecordsResult records = GetServerZones();
    if (!records.Succeeded())
    {
        return {
            std::nullopt,
            toLoadError(records.error),
            records.error,
            records.dbStatus
        };
    }

    if (records.records.empty())
    {
        return {
            std::nullopt,
            ZoneOwnershipLoadError::NoZones,
            ServerZoneRepositoryError::None,
            records.dbStatus
        };
    }

    ZoneOwnership ownership = BuildZoneOwnership(bindEndpoint, records.records);
    if (ownership.ZoneIds().empty())
    {
        return {
            std::nullopt,
            ZoneOwnershipLoadError::NoZonesForEndpoint,
            ServerZoneRepositoryError::None,
            records.dbStatus
        };
    }

    return {
        std::move(ownership),
        ZoneOwnershipLoadError::None,
        ServerZoneRepositoryError::None,
        records.dbStatus
    };
}

} // namespace bahamut::map
