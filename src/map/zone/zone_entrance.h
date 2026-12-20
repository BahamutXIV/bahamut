#pragma once

#include "actor/character_state.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace bahamut::map
{

struct ZoneEntrance
{
    std::uint32_t              id     = 0;
    std::uint32_t              zoneId = 0;
    std::optional<std::string> privateAreaName;
    std::uint32_t              privateAreaType = 1;
    std::uint8_t               spawnType       = 0;
    CharacterPosition          position;
};

enum class ZoneEntranceRegistryError
{
    None,
    DuplicateEntranceId
};

class ZoneEntranceRegistry
{
public:
    [[nodiscard]] std::span<const ZoneEntrance> Entrances() const;
    [[nodiscard]] const ZoneEntrance*           GetEntrance(std::uint32_t entranceId) const;
    [[nodiscard]] std::size_t                   EntranceCount() const;

    [[nodiscard]] ZoneEntranceRegistryError AddEntrance(ZoneEntrance entrance);

private:
    std::vector<ZoneEntrance>                      entrances_;
    std::unordered_map<std::uint32_t, std::size_t> entranceToIndex_;
};

struct ZoneEntranceRegistryBuildResult
{
    std::optional<ZoneEntranceRegistry> registry;
    ZoneEntranceRegistryError           error      = ZoneEntranceRegistryError::None;
    std::uint32_t                       entranceId = 0;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] ZoneEntranceRegistryBuildResult BuildZoneEntranceRegistry(
    std::span<const ZoneEntrance> entrances);

} // namespace bahamut::map
