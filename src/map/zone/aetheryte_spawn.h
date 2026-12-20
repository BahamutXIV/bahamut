#pragma once

#include "actor/character_state.h"

#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

namespace bahamut::map
{

struct AetheryteSpawn
{
    std::uint32_t     aetheryteId = 0;
    std::uint32_t     zoneId      = 0;
    CharacterPosition position;
};

[[nodiscard]] std::span<const std::pair<std::uint32_t, std::uint32_t>>
AetheryteGatePairs() noexcept;

[[nodiscard]] std::uint16_t GetAetheryteTravelCost(
    const CharacterCore& character,
    std::uint32_t        destinationAetheryteId,
    std::uint32_t        sourceAetheryteId = 0) noexcept;

enum class AetheryteSpawnRegistryError
{
    None,
    DuplicateAetheryteId
};

class AetheryteSpawnRegistry
{
public:
    [[nodiscard]] const AetheryteSpawn* Lookup(std::uint32_t aetheryteId) const noexcept;
    [[nodiscard]] bool                  Contains(std::uint32_t aetheryteId) const noexcept;
    [[nodiscard]] std::size_t           Size() const noexcept;

    void Install(AetheryteSpawn spawn);

private:
    std::vector<AetheryteSpawn>                    spawns_;
    std::unordered_map<std::uint32_t, std::size_t> byAetheryteId_;
};

struct AetheryteSpawnRegistryBuildResult
{
    AetheryteSpawnRegistryError           error = AetheryteSpawnRegistryError::None;
    std::optional<AetheryteSpawnRegistry> registry;
    std::uint32_t                         aetheryteId = 0;

    [[nodiscard]] bool Succeeded() const
    {
        return error == AetheryteSpawnRegistryError::None;
    }
};

[[nodiscard]] AetheryteSpawnRegistryBuildResult BuildAetheryteSpawnRegistry(
    std::span<const AetheryteSpawn> spawns);

} // namespace bahamut::map
