#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

namespace bahamut::map
{

// `z1` and `z2` hold the second horizontal axis; the height band holds the
// world y. A box has a height band only when both bounds are present.
struct SeamlessBoundaryBox
{
    double                x1        = 0.000;
    double                z1        = 0.000;
    double                x2        = 0.000;
    double                z2        = 0.000;
    std::optional<double> heightMin = std::nullopt;
    std::optional<double> heightMax = std::nullopt;
};

struct SeamlessBoundary
{
    std::uint32_t       id       = 0;
    std::uint32_t       regionId = 0;
    std::uint32_t       zoneId1  = 0;
    std::uint32_t       zoneId2  = 0;
    SeamlessBoundaryBox zone1Box;
    SeamlessBoundaryBox zone2Box;
    SeamlessBoundaryBox mergeBox;
};

enum class SeamlessBoundaryActionKind
{
    None,
    ZoneChange
};

struct SeamlessBoundaryAction
{
    SeamlessBoundaryActionKind kind       = SeamlessBoundaryActionKind::None;
    std::uint32_t              zoneId     = 0;
    std::uint32_t              boundaryId = 0;
};

class SeamlessBoundaryRegistry
{
public:
    [[nodiscard]] std::span<const SeamlessBoundary> Boundaries() const;
    [[nodiscard]] std::size_t                       BoundaryCount() const;
    [[nodiscard]] SeamlessBoundaryAction            Evaluate(
        std::uint32_t regionId,
        std::uint32_t currentZoneId,
        double        x,
        double        z,
        double        height,
        bool          hasPreviousSample = false,
        double        previousX         = 0.000,
        double        previousZ         = 0.0) const;

    // The zone that owns a point saved while the session names currentZoneId:
    // the other zone of a covering row when the point lies in its own box, the
    // nearer own box when the point lies in the neutral merge strip. Empty
    // when the saved zone already fits or no row speaks for the point.
    [[nodiscard]] std::optional<std::uint32_t> ResolveOwningZone(
        std::uint32_t regionId,
        std::uint32_t currentZoneId,
        double        x,
        double        z,
        double        height) const;

    void AddBoundary(SeamlessBoundary boundary);

private:
    std::vector<SeamlessBoundary>                               boundaries_;
    std::unordered_map<std::uint32_t, std::vector<std::size_t>> regionToBoundaryIndexes_;
};

struct SeamlessBoundaryRegistryBuildResult
{
    std::optional<SeamlessBoundaryRegistry> registry;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] bool IsPointInSeamlessBounds(
    double                     x,
    double                     z,
    const SeamlessBoundaryBox& box);
[[nodiscard]] bool IsHeightInSeamlessBand(double height, const SeamlessBoundaryBox& box);

[[nodiscard]] SeamlessBoundaryRegistryBuildResult BuildSeamlessBoundaryRegistry(
    std::span<const SeamlessBoundary> boundaries);

} // namespace bahamut::map
