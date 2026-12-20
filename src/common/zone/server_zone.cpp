#include "zone/server_zone.h"

#include "db/row_readers.h"
#include "env.h"

#include <memory>
#include <optional>
#include <string>

namespace bahamut
{
namespace
{

[[nodiscard]] std::optional<ServerZoneRecord> MakeServerZoneRecord(const db::ResultSet& rset)
{
    if (rset.IsNull("id") || rset.IsNull("server_ip"))
    {
        return std::nullopt;
    }

    const std::uint32_t          id         = rset.Get<std::uint32_t>("id");
    const std::string            serverIp   = rset.Get<std::string>("server_ip");
    std::optional<std::uint16_t> serverPort = ReadUInt16(rset, "server_port");
    if (!serverPort.has_value())
    {
        return std::nullopt;
    }

    // BAHAMUT_MAP_HOST overrides the map host loaded from zones so
    // a containerized world can reach the map service by its compose
    // network name (e.g. "map") instead of the seed's loopback default.
    // Unset (native runs) keeps the per-zone DB value. Host only; the
    // per-zone port is preserved.
    std::string host = serverIp;
    if (std::optional<std::string> mapHost = bahamut::common::GetEnv("BAHAMUT_MAP_HOST");
        mapHost.has_value() && !mapHost->empty())
    {
        host = *mapHost;
    }

    return ServerZoneRecord{
        id,
        ZoneEndpoint{ host, *serverPort }
    };
}

} // namespace

bool ServerZoneRecordsResult::Succeeded() const
{
    return error == ServerZoneRepositoryError::None && dbStatus.Succeeded();
}

ServerZoneRecordsResult GetServerZones()
{
    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kGetServerZoneEndpointsSql));
    if (rset == nullptr)
    {
        return { ServerZoneRepositoryError::QueryFailed, { db::DbError::QueryFailed, "zones query failed" }, {} };
    }

    ServerZoneRecordsResult result;
    while (rset->Next())
    {
        std::optional<ServerZoneRecord> record = MakeServerZoneRecord(*rset);
        if (!record.has_value())
        {
            return {
                ServerZoneRepositoryError::InvalidRow,
                { db::DbError::QueryFailed, "zones query returned an invalid row" },
                {}
            };
        }

        result.records.push_back(*record);
    }

    return result;
}

} // namespace bahamut
