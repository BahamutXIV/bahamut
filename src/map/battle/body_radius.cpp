#include "battle/body_radius.h"

#include "mob/mob_state.h"
#include "session_lifecycle.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>

namespace bahamut::map::battle
{
namespace
{

struct ModelSizeRecord
{
    std::uint32_t                modelId;
    std::array<std::int16_t, 8U> scales;
    std::uint8_t                 bodyRadius;
};

// Sorted by modelId.
constexpr ModelSizeRecord kModelSizes[] = {
#include "battle/model_body_radius_table.inc"
};

} // namespace

std::uint32_t NormalizeModelId(const std::uint32_t modelId) noexcept
{
    if (modelId >= 0x100U && modelId < 10000U)
    {
        return 10000U + (modelId - 0x100U);
    }
    return modelId;
}

std::optional<double> ModelBodyRadius(
    const std::uint32_t modelId, const std::uint32_t sizeSlot) noexcept
{
    const std::uint32_t key   = NormalizeModelId(modelId);
    const auto          found = std::lower_bound(
        std::begin(kModelSizes),
        std::end(kModelSizes),
        key,
        [](const ModelSizeRecord& record, const std::uint32_t id)
        {
            return record.modelId < id;
        });
    if (found == std::end(kModelSizes) || found->modelId != key)
    {
        return std::nullopt;
    }
    const double scale = sizeSlot < found->scales.size()
                             ? static_cast<double>(found->scales[sizeSlot]) / 1000.0
                             : 1.0;
    return static_cast<double>(found->bodyRadius) * 0.1 * scale;
}

double BodyRadius(const CharacterAppearance& appearance, const bool isPlayer) noexcept
{
    const std::optional<double> radius = ModelBodyRadius(
        appearance.modelId, appearance.GetId(CharacterAppearanceSlot::Size));
    if (radius.has_value())
    {
        return *radius;
    }
    return isPlayer ? kPlayerBodyRadius : kDefaultBodyRadius;
}

double BodyRadius(const MapSession& session) noexcept
{
    return session.character.has_value()
               ? BodyRadius(session.character->appearance, true)
               : kPlayerBodyRadius;
}

double BodyRadius(const MobState& mob) noexcept
{
    return std::isfinite(mob.bodyRadius) ? std::max(0.0, mob.bodyRadius) : kDefaultBodyRadius;
}

double SurfaceGap(
    const CharacterPosition& source,
    const double             sourceRadius,
    const CharacterPosition& target,
    const double             targetRadius) noexcept
{
    return std::hypot(target.x - source.x, target.z - source.z) -
           std::max(0.0, sourceRadius) - std::max(0.0, targetRadius);
}

double MeleeStopDistance(
    const double selfRadius, const double targetRadius, const double reach) noexcept
{
    const double bodies = std::max(0.0, selfRadius) + std::max(0.0, targetRadius);
    return std::max(0.0, bodies + std::min(kMeleeStopGap, reach - kMeleeReachMargin));
}

} // namespace bahamut::map::battle
