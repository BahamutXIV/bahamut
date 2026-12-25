#include "zone/aetheryte_spawn.h"

#include "data/enums/aetheryte_topology.h"
#include "map_settings.h"

#include <algorithm>
#include <array>
#include <utility>

namespace bahamut::map
{

namespace
{

// The client's teleport list shows cost 0 for these (xivl-client-scripts:docs/aetheryte-list-widget-contract.md).
constexpr std::array<std::uint32_t, 5> kFreeTeleportAetherytes{ 1280035U, 1280094U, 1280095U, 1280121U, 1280122U };
// Free only in Calamity mode, per the same page.
constexpr std::array<std::uint32_t, 5> kCalamityFreeAetherytes{ 1280032U, 1280034U, 1280064U, 1280065U, 1280092U };

[[nodiscard]] std::uint8_t aetheryteRegion(const std::uint32_t aetheryteId) noexcept
{
    for (const auto& range : kAetheryteRegionRanges)
    {
        if (aetheryteId >= range.first && aetheryteId <= range.last)
        {
            return range.region;
        }
    }
    return 0U;
}

[[nodiscard]] std::uint8_t zoneRegion(const std::uint32_t zoneId) noexcept
{
    for (const auto& entry : kAetheryteRegionZones)
    {
        if (entry.zone == zoneId)
        {
            return entry.region;
        }
    }
    return 0U;
}

[[nodiscard]] bool isCityAetheryte(const std::uint32_t aetheryteId) noexcept
{
    return std::find(kAetheryteCities.begin(), kAetheryteCities.end(), aetheryteId) !=
           kAetheryteCities.end();
}

[[nodiscard]] bool isFavoredAetheryte(const CharacterCore& character, const std::uint32_t aetheryteId) noexcept
{
    return std::any_of(
        character.vars.begin(),
        character.vars.end(),
        [aetheryteId](const CharacterVar& var)
        {
            return std::cmp_equal(var.value, aetheryteId) &&
                   std::find(kFavoredAetheryteVarNames.begin(), kFavoredAetheryteVarNames.end(), var.name) !=
                       kFavoredAetheryteVarNames.end();
        });
}

[[nodiscard]] bool isAetheryteGatePair(
    const std::uint32_t source,
    const std::uint32_t destination) noexcept
{
    const auto pairs = AetheryteGatePairs();
    return std::any_of(
        pairs.begin(),
        pairs.end(),
        [source, destination](const auto pair)
        {
            return (pair.first == source && pair.second == destination) ||
                   (pair.first == destination && pair.second == source);
        });
}

} // namespace

std::span<const std::pair<std::uint32_t, std::uint32_t>> AetheryteGatePairs() noexcept
{
    return kAetheryteGatePairs;
}

std::uint16_t GetAetheryteTravelCost(
    const CharacterCore& character,
    const std::uint32_t  destinationAetheryteId,
    const std::uint32_t  sourceAetheryteId) noexcept
{
    if (isAetheryteGatePair(sourceAetheryteId, destinationAetheryteId))
    {
        return 1U;
    }
    if (std::find(kFreeTeleportAetherytes.begin(), kFreeTeleportAetherytes.end(), destinationAetheryteId) !=
        kFreeTeleportAetherytes.end())
    {
        return 0U;
    }
    if (ActiveMapSettings().calamityMode &&
        std::find(kCalamityFreeAetherytes.begin(), kCalamityFreeAetherytes.end(), destinationAetheryteId) !=
            kCalamityFreeAetherytes.end())
    {
        return 0U;
    }

    const std::uint8_t originRegion = zoneRegion(character.EffectiveZoneId());
    const std::uint8_t targetRegion = aetheryteRegion(destinationAetheryteId);
    if (isCityAetheryte(destinationAetheryteId))
    {
        return originRegion != 0U && originRegion == targetRegion ? 2U : 3U;
    }
    const std::uint16_t campCost = originRegion != 0U && originRegion == targetRegion ? 4U : 6U;
    return isFavoredAetheryte(character, destinationAetheryteId) ? campCost / 2U : campCost;
}

const AetheryteSpawn* AetheryteSpawnRegistry::Lookup(
    const std::uint32_t aetheryteId) const noexcept
{
    auto iter = byAetheryteId_.find(aetheryteId);
    if (iter == byAetheryteId_.end())
    {
        return nullptr;
    }
    return &spawns_[iter->second];
}

bool AetheryteSpawnRegistry::Contains(const std::uint32_t aetheryteId) const noexcept
{
    return byAetheryteId_.contains(aetheryteId);
}

std::size_t AetheryteSpawnRegistry::Size() const noexcept
{
    return spawns_.size();
}

void AetheryteSpawnRegistry::Install(AetheryteSpawn spawn)
{
    const std::uint32_t aetheryteId = spawn.aetheryteId;
    const std::size_t   index       = spawns_.size();
    spawns_.push_back(std::move(spawn));
    byAetheryteId_.emplace(aetheryteId, index);
}

AetheryteSpawnRegistryBuildResult BuildAetheryteSpawnRegistry(
    const std::span<const AetheryteSpawn> spawns)
{
    AetheryteSpawnRegistry registry;
    for (const AetheryteSpawn& spawn : spawns)
    {
        if (registry.Contains(spawn.aetheryteId))
        {
            return {
                AetheryteSpawnRegistryError::DuplicateAetheryteId,
                std::nullopt,
                spawn.aetheryteId
            };
        }
        registry.Install(spawn);
    }

    AetheryteSpawnRegistryBuildResult result;
    result.registry = std::move(registry);
    return result;
}

} // namespace bahamut::map
