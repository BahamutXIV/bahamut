#pragma once

#include "actor/character_state.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

namespace bahamut::map
{

struct ZoneLineBox
{
    double x1 = 0.000;
    double z1 = 0.000;
    double x2 = 0.000;
    double z2 = 0.000;
};

struct ZoneLine
{
    std::uint32_t         id           = 0;
    std::uint32_t         sourceZoneId = 0;
    ZoneLineBox           sourceBox;
    std::optional<double> heightMin;
    std::optional<double> heightMax;
    std::uint32_t         destinationZoneId   = 0;
    std::uint16_t         spawnType           = 0;
    double                destinationX        = 0.000;
    double                destinationY        = 0.000;
    double                destinationZ        = 0.000;
    double                destinationRotation = 0.000;
    double                lateralSpread       = 0.0;
};

enum class ZoneLineActionKind
{
    None,
    ZoneChange
};

struct ZoneLineAction
{
    ZoneLineActionKind kind                = ZoneLineActionKind::None;
    std::uint32_t      lineId              = 0;
    std::uint32_t      destinationZoneId   = 0;
    std::uint16_t      spawnType           = 0;
    double             destinationX        = 0.000;
    double             destinationY        = 0.000;
    double             destinationZ        = 0.000;
    double             destinationRotation = 0.000;
    double             lateralSpread       = 0.0;
};

class ZoneLineRegistry
{
public:
    [[nodiscard]] std::span<const ZoneLine> Lines() const;
    [[nodiscard]] std::size_t               LineCount() const;
    [[nodiscard]] ZoneLineAction            Evaluate(
        std::uint32_t sourceZoneId,
        double        x,
        double        z,
        double        y,
        bool          hasPreviousSample = false,
        double        previousX         = 0.000,
        double        previousZ         = 0.0) const;

    void AddLine(ZoneLine line);

private:
    std::vector<ZoneLine>                                       lines_;
    std::unordered_map<std::uint32_t, std::vector<std::size_t>> sourceZoneToLineIndexes_;
};

struct ZoneLineRegistryBuildResult
{
    std::optional<ZoneLineRegistry> registry;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] bool IsPointInZoneLineBounds(double x, double z, const ZoneLineBox& box);
[[nodiscard]] bool IsHeightInZoneLineBand(double y, const ZoneLine& line);
// lateralSample in [-1, 1] fans the arrival along the perpendicular of the
// row's facing; the landing height never moves.
[[nodiscard]] CharacterPosition ZoneLineLanding(const ZoneLine& line, double lateralSample);

[[nodiscard]] ZoneLineRegistryBuildResult BuildZoneLineRegistry(std::span<const ZoneLine> lines);

// Observed on an overland cross-region walk: the client received 15 in the
// 0x00E2 body value that precedes SetMap.
inline constexpr std::uint32_t kOverlandZoneLineChangeState = 0x0F;

} // namespace bahamut::map
