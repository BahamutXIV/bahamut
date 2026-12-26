#pragma once

#include <cstdint>
#include <string>

namespace bahamut::map
{

struct ZoneDefinition
{
    std::uint32_t id = 0;
    std::string   zoneName;
    // Retail place name (zones.place_name).
    std::string   placeName;
    std::uint16_t regionId = 0;
    std::string   classPath;
    std::uint16_t dayMusic       = 0;
    std::uint16_t nightMusic     = 0;
    std::uint16_t battleMusic    = 0;
    bool          isIsolated     = false;
    bool          isInn          = false;
    bool          canRideChocobo = false;
    bool          canStealth     = false;
    bool          isInstanceRaid = false;
    bool          loadNavMesh    = false;
    // A market ward, which lowers the shown bazaar tax as an inn room does.
    bool isWard = false;
};

} // namespace bahamut::map
