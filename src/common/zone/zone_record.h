#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace bahamut
{

struct ZoneEndpoint
{
    std::string   serverIp;
    std::uint16_t serverPort = 0;

    [[nodiscard]] bool operator==(const ZoneEndpoint& other) const;
};

struct ServerZoneRecord
{
    std::uint32_t               id = 0;
    std::optional<ZoneEndpoint> endpoint;
};

[[nodiscard]] std::string FormatZoneEndpoint(const ZoneEndpoint& endpoint);

} // namespace bahamut
