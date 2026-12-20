#include "zone/zone_record.h"

#include <string>

namespace bahamut
{

bool ZoneEndpoint::operator==(const ZoneEndpoint& other) const
{
    return serverIp == other.serverIp && serverPort == other.serverPort;
}

std::string FormatZoneEndpoint(const ZoneEndpoint& endpoint)
{
    std::string formatted(endpoint.serverIp);
    formatted += ":";
    formatted += std::to_string(endpoint.serverPort);
    return formatted;
}

} // namespace bahamut
