#pragma once

#include "actor/character_state.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace bahamut::map
{

class NavmeshProvider
{
public:
    virtual ~NavmeshProvider() = default;

    [[nodiscard]] virtual bool HasNavmesh() const
    {
        return false;
    }

    [[nodiscard]] virtual std::optional<CharacterPosition> MoveAlongSurface(
        const CharacterPosition&, const CharacterPosition&) const
    {
        return std::nullopt;
    }

    [[nodiscard]] virtual bool HasLineOfSight(
        const CharacterPosition&, const CharacterPosition&) const
    {
        return true;
    }

    [[nodiscard]] virtual std::optional<CharacterPosition> ClampStraightBattleMovement(
        const CharacterPosition&, const CharacterPosition&) const
    {
        return std::nullopt;
    }

    // Horizontal distance a straight walk from origin along (dirX, dirZ) covers before leaving the
    // walkable surface, capped at maxDist. Open ground (no mesh) returns maxDist; a loaded mesh with the
    // origin off it reports 0. The direction need not be normalized.
    [[nodiscard]] virtual double Clearance(
        const CharacterPosition& origin, double dirX, double dirZ, double maxDist) const
    {
        static_cast<void>(origin);
        static_cast<void>(dirX);
        static_cast<void>(dirZ);
        return maxDist;
    }

    // Walkable straight-line distance from a toward b, capped at their horizontal distance.
    [[nodiscard]] double ClearanceTowards(const CharacterPosition& a, const CharacterPosition& b) const;

    [[nodiscard]] virtual std::vector<CharacterPosition> GetPath(
        const CharacterPosition& start,
        const CharacterPosition& end,
        double                   stepSize,
        std::size_t              maxPoints) const = 0;

    [[nodiscard]] virtual std::vector<CharacterPosition> GetPathInRange(
        const CharacterPosition& start,
        const CharacterPosition& end,
        double                   stepSize,
        std::size_t              maxPoints,
        double                   stopRing) const
    {
        static_cast<void>(stopRing);
        return GetPath(start, end, stepSize, maxPoints);
    }

    [[nodiscard]] virtual std::optional<CharacterPosition> SnapToGround(
        const CharacterPosition& position) const = 0;
};

class NavmeshProviderLookup
{
public:
    virtual ~NavmeshProviderLookup() = default;

    // Provider lookup and all navigation queries are confined to the map engine
    // main thread and share an unsynchronized query per zone.
    [[nodiscard]] virtual const NavmeshProvider& ProviderForZone(std::uint32_t zoneId) const = 0;
};

class StraightLineNavmesh final : public NavmeshProvider
{
public:
    [[nodiscard]] std::optional<CharacterPosition> ClampStraightBattleMovement(
        const CharacterPosition& start, const CharacterPosition& end) const override;

    // Fallback pathing ignores obstacles.
    [[nodiscard]] std::vector<CharacterPosition> GetPath(
        const CharacterPosition& start,
        const CharacterPosition& end,
        double                   stepSize,
        std::size_t              maxPoints) const override;

    [[nodiscard]] std::optional<CharacterPosition> SnapToGround(
        const CharacterPosition& position) const override;
};

} // namespace bahamut::map
