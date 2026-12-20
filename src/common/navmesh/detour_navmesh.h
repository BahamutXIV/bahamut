#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace bahamut::common
{

struct NavmeshPoint
{
    float x = 0.000f;
    float y = 0.000f;
    float z = 0.000f;
};

struct NavmeshPolygonId
{
    std::uint64_t value = 0;

    [[nodiscard]] bool IsValid() const;
};

struct NearestNavmeshPolygon
{
    NavmeshPolygonId polygon;
    NavmeshPoint     point;
};

struct NavmeshPathCorridor
{
    bool                          found   = false;
    bool                          partial = false;
    std::vector<NavmeshPolygonId> corridor;
    std::vector<NavmeshPoint>     points;
    std::string                   error;
};

class DetourNavmesh
{
public:
    ~DetourNavmesh();

    DetourNavmesh(const DetourNavmesh&)            = delete;
    DetourNavmesh& operator=(const DetourNavmesh&) = delete;

    [[nodiscard]] static std::unique_ptr<DetourNavmesh> LoadFromFile(
        const std::filesystem::path& path,
        std::string&                 error);

    [[nodiscard]] bool          IsLoaded() const;
    [[nodiscard]] std::uint32_t TileCount() const;
    [[nodiscard]] std::uint32_t PolygonCount() const;

    [[nodiscard]] std::optional<NearestNavmeshPolygon> FindNearestPolygon(
        const NavmeshPoint& point,
        const NavmeshPoint& extents) const;

    [[nodiscard]] NavmeshPathCorridor FindPathCorridor(
        const NavmeshPoint& start,
        const NavmeshPoint& end,
        const NavmeshPoint& extents) const;

    [[nodiscard]] std::optional<NavmeshPoint> ClampStraightMovement(
        const NavmeshPoint& start, const NavmeshPoint& end) const;

    [[nodiscard]] bool HasLineOfSight(
        const NavmeshPoint& start,
        const NavmeshPoint& end,
        const NavmeshPoint& extents) const;

    // Horizontal distance a straight walk from start toward end covers before the mesh ends,
    // capped at the start-to-end distance. Nullopt when start is not near a polygon.
    [[nodiscard]] std::optional<float> RaycastDistance(
        const NavmeshPoint& start,
        const NavmeshPoint& end,
        const NavmeshPoint& extents) const;

    // The result stays on the last polygon visited from the start surface.
    [[nodiscard]] std::optional<NavmeshPoint> MoveAlongSurface(
        const NavmeshPoint& start,
        const NavmeshPoint& end,
        const NavmeshPoint& extents) const;

    [[nodiscard]] std::optional<NavmeshPoint> SnapToGround(
        const NavmeshPoint& point,
        const NavmeshPoint& extents) const;

private:
    struct Impl;

    DetourNavmesh();

    std::unique_ptr<Impl> impl_;
    std::uint32_t         tileCount_    = 0;
    std::uint32_t         polygonCount_ = 0;
};

} // namespace bahamut::common
