#pragma once

#include "db/database.h"
#include "zone/zone_record.h"

#include <cstdint>
#include <string_view>
#include <vector>

namespace bahamut
{

inline constexpr std::string_view kGetServerZoneEndpointsSql =
    "SELECT id, server_ip, server_port "
    "FROM zones "
    "ORDER BY id";

enum class ServerZoneRepositoryError
{
    None,
    QueryFailed,
    InvalidRow
};

struct ServerZoneRecordsResult
{
    ServerZoneRepositoryError     error = ServerZoneRepositoryError::None;
    db::DbStatus                  dbStatus;
    std::vector<ServerZoneRecord> records;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] ServerZoneRecordsResult GetServerZones();

} // namespace bahamut
