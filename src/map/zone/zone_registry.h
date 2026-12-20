#pragma once

#include "zone/zone_definition.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

namespace bahamut::map
{

enum class ZoneRegistryError
{
    None,
    DuplicateZoneId
};

class ZoneRegistry
{
public:
    [[nodiscard]] std::span<const ZoneDefinition> Zones() const;
    [[nodiscard]] const ZoneDefinition*           GetZone(std::uint32_t zoneId) const;
    [[nodiscard]] std::size_t                     ZoneCount() const;

    [[nodiscard]] ZoneRegistryError AddZone(ZoneDefinition zone);

private:
    std::vector<ZoneDefinition>                    zones_;
    std::unordered_map<std::uint32_t, std::size_t> zoneToIndex_;
};

struct ZoneRegistryBuildResult
{
    std::optional<ZoneRegistry> registry;
    ZoneRegistryError           error  = ZoneRegistryError::None;
    std::uint32_t               zoneId = 0;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] ZoneRegistryBuildResult BuildZoneRegistry(std::span<const ZoneDefinition> zones);

} // namespace bahamut::map
