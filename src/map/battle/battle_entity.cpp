#include "battle_entity.h"

#include "actor/character_state.h"
#include "data/combat_parameters.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace bahamut::map::battle
{
namespace
{

double hitboxSegmentDistance(
    const CharacterPosition& source,
    const CharacterPosition& target,
    const CombatHitbox&      sourceHitbox,
    const CombatHitbox&      targetHitbox) noexcept
{
    if (!std::isfinite(source.x) || !std::isfinite(source.z) ||
        !std::isfinite(source.rotation) || !std::isfinite(target.x) ||
        !std::isfinite(target.z) || !std::isfinite(target.rotation) ||
        !std::isfinite(sourceHitbox.halfLength) ||
        !std::isfinite(targetHitbox.halfLength))
    {
        return std::numeric_limits<double>::quiet_NaN();
    }

    const double sourceHalfLength = std::max(0.0, sourceHitbox.halfLength);
    const double targetHalfLength = std::max(0.0, targetHitbox.halfLength);
    const double sourceDirectionX = std::sin(source.rotation);
    const double sourceDirectionZ = std::cos(source.rotation);
    const double targetDirectionX = std::sin(target.rotation);
    const double targetDirectionZ = std::cos(target.rotation);
    const double sourceStartX     = source.x - sourceDirectionX * sourceHalfLength;
    const double sourceStartZ     = source.z - sourceDirectionZ * sourceHalfLength;
    const double sourceEndX       = source.x + sourceDirectionX * sourceHalfLength;
    const double sourceEndZ       = source.z + sourceDirectionZ * sourceHalfLength;
    const double targetStartX     = target.x - targetDirectionX * targetHalfLength;
    const double targetStartZ     = target.z - targetDirectionZ * targetHalfLength;
    const double targetEndX       = target.x + targetDirectionX * targetHalfLength;
    const double targetEndZ       = target.z + targetDirectionZ * targetHalfLength;

    const auto cross = [](const double ax,
                          const double az,
                          const double bx,
                          const double bz) noexcept
    {
        return ax * bz - az * bx;
    };
    const auto pointSegmentDistance = [](const double px,
                                         const double pz,
                                         const double ax,
                                         const double az,
                                         const double bx,
                                         const double bz) noexcept
    {
        const double dx       = bx - ax;
        const double dz       = bz - az;
        const double lengthSq = dx * dx + dz * dz;
        if (lengthSq == 0.0)
        {
            return std::hypot(px - ax, pz - az);
        }
        const double fraction = std::clamp(
            ((px - ax) * dx + (pz - az) * dz) / lengthSq, 0.0, 1.0);
        return std::hypot(px - (ax + fraction * dx),
                          pz - (az + fraction * dz));
    };

    const double     sourceDx           = sourceEndX - sourceStartX;
    const double     sourceDz           = sourceEndZ - sourceStartZ;
    const double     targetDx           = targetEndX - targetStartX;
    const double     targetDz           = targetEndZ - targetStartZ;
    const double     offsetX            = targetStartX - sourceStartX;
    const double     offsetZ            = targetStartZ - sourceStartZ;
    const double     crossDirections    = cross(sourceDx, sourceDz, targetDx, targetDz);
    const double     crossOffsetSource  = cross(offsetX, offsetZ, sourceDx, sourceDz);
    constexpr double kParallelTolerance = 1.0e-12;
    if (std::abs(crossDirections) > kParallelTolerance)
    {
        const double sourceFraction =
            cross(offsetX, offsetZ, targetDx, targetDz) / crossDirections;
        const double targetFraction = crossOffsetSource / crossDirections;
        if (sourceFraction >= -kParallelTolerance && sourceFraction <= 1.0 + kParallelTolerance &&
            targetFraction >= -kParallelTolerance && targetFraction <= 1.0 + kParallelTolerance)
        {
            return 0.0;
        }
    }
    else if (std::abs(crossOffsetSource) <= kParallelTolerance &&
             std::abs(cross(offsetX, offsetZ, targetDx, targetDz)) <= kParallelTolerance)
    {
        const double sourceLengthSq = sourceDx * sourceDx + sourceDz * sourceDz;
        if (sourceLengthSq == 0.0)
        {
            if (pointSegmentDistance(
                    sourceStartX, sourceStartZ, targetStartX, targetStartZ, targetEndX, targetEndZ) ==
                0.0)
            {
                return 0.0;
            }
        }
        else
        {
            const double sourceFraction =
                ((targetStartX - sourceStartX) * sourceDx +
                 (targetStartZ - sourceStartZ) * sourceDz) /
                sourceLengthSq;
            const double targetFraction =
                ((targetEndX - sourceStartX) * sourceDx +
                 (targetEndZ - sourceStartZ) * sourceDz) /
                sourceLengthSq;
            if (std::max(0.0, std::min(sourceFraction, targetFraction)) <=
                std::min(1.0, std::max(sourceFraction, targetFraction)) +
                    kParallelTolerance)
            {
                return 0.0;
            }
        }
    }

    return std::min({ pointSegmentDistance(sourceStartX, sourceStartZ, targetStartX, targetStartZ, targetEndX, targetEndZ),
                      pointSegmentDistance(sourceEndX, sourceEndZ, targetStartX, targetStartZ, targetEndX, targetEndZ),
                      pointSegmentDistance(targetStartX, targetStartZ, sourceStartX, sourceStartZ, sourceEndX, sourceEndZ),
                      pointSegmentDistance(targetEndX, targetEndZ, sourceStartX, sourceStartZ, sourceEndX, sourceEndZ) });
}

} // namespace

double HorizontalDistance(
    const CharacterPosition& source,
    const CharacterPosition& target) noexcept
{
    return std::hypot(target.x - source.x, target.z - source.z);
}

double GetAttackRange(
    const CharacterPosition& source,
    const CharacterPosition& target,
    double                   baseRange,
    const CombatHitbox&      sourceHitbox,
    const CombatHitbox&      targetHitbox) noexcept
{
    if (!std::isfinite(baseRange) || !std::isfinite(sourceHitbox.radius) ||
        !std::isfinite(targetHitbox.radius))
    {
        return std::numeric_limits<double>::quiet_NaN();
    }
    const double centerDistance = HorizontalDistance(source, target);
    const double coreDistance   = hitboxSegmentDistance(
        source, target, sourceHitbox, targetHitbox);
    if (!std::isfinite(centerDistance) || !std::isfinite(coreDistance))
    {
        return std::numeric_limits<double>::quiet_NaN();
    }
    return std::max(0.0, baseRange) + std::max(0.0, sourceHitbox.radius) +
           std::max(0.0, targetHitbox.radius) + std::max(0.0, centerDistance - coreDistance);
}

bool WithinAutoAttackHeight(
    const CharacterPosition& source,
    const CharacterPosition& target) noexcept
{
    if (!std::isfinite(source.y) || !std::isfinite(target.y))
    {
        return false;
    }
    return std::abs(target.y - source.y) <= kAutoAttackHeightLimit;
}

bool IsFacingTarget(
    const CharacterPosition& source,
    const CharacterPosition& target,
    double                   halfAngleRadians) noexcept
{
    const double dx = static_cast<double>(target.x) - static_cast<double>(source.x);
    const double dz = static_cast<double>(target.z) - static_cast<double>(source.z);
    if (!std::isfinite(dx) || !std::isfinite(dz) || !std::isfinite(source.rotation))
    {
        return false;
    }
    if (dx == 0.0 && dz == 0.0)
    {
        return true;
    }
    constexpr double kPi      = 3.14159265358979323846;
    double           relative = std::remainder(std::atan2(dx, dz) - static_cast<double>(source.rotation), 2.0 * kPi);
    return std::abs(relative) <= halfAngleRadians;
}

} // namespace bahamut::map::battle
