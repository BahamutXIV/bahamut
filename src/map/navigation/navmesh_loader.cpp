#include "navigation/navmesh_loader.h"

#include "log/log.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <system_error>
#include <unordered_map>
#include <utility>

namespace bahamut::map
{

namespace
{

constexpr common::NavmeshPoint kPathQueryExtents{ 4.000f, 8.000f, 4.000f };
// Partial endpoints allow at least one horizontal yalm, or the caller's stop ring.
constexpr double kPartialPathMinimumHorizontalToleranceYalms = 1.0;
// Partial endpoints must also be within one vertical yalm of the goal.
constexpr double kPartialPathVerticalToleranceYalms = 1.0;

[[nodiscard]] bool isZoneFileStem(std::string_view zoneName)
{
    if (zoneName.empty())
    {
        return false;
    }
    return std::all_of(
        zoneName.begin(),
        zoneName.end(),
        [](char value)
        {
            return (value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z') ||
                   (value >= '0' && value <= '9') || value == '_' || value == '-';
        });
}

[[nodiscard]] common::NavmeshPoint toNavmeshPoint(const CharacterPosition& position)
{
    return common::NavmeshPoint{
        static_cast<float>(position.x),
        static_cast<float>(position.y),
        static_cast<float>(position.z)
    };
}

[[nodiscard]] CharacterPosition toCharacterPosition(
    const common::NavmeshPoint& point,
    double                      rotation)
{
    return CharacterPosition{ point.x, point.y, point.z, rotation };
}

void appendSegment(
    const CharacterPosition&        from,
    const CharacterPosition&        to,
    double                          stepSize,
    std::size_t                     maxPoints,
    std::vector<CharacterPosition>& path)
{
    if (path.size() >= maxPoints)
    {
        return;
    }

    const double      dx          = to.x - from.x;
    const double      dy          = to.y - from.y;
    const double      dz          = to.z - from.z;
    const double      distance    = std::sqrt(dx * dx + dz * dz);
    const double      boundedStep = std::isfinite(stepSize) && stepSize > 0.0 ? stepSize : std::max(distance, 1.0);
    const std::size_t remaining   = maxPoints - path.size();
    const double      rawSteps    = std::ceil(distance / boundedStep);
    const std::size_t stepCount   = rawSteps >= static_cast<double>(remaining)
                                        ? remaining
                                        : std::max<std::size_t>(1U, static_cast<std::size_t>(rawSteps));

    for (std::size_t step = 1U; step <= stepCount && path.size() < maxPoints; ++step)
    {
        const double ratio = static_cast<double>(step) / static_cast<double>(stepCount);
        path.push_back(CharacterPosition{
            from.x + dx * ratio,
            from.y + dy * ratio,
            from.z + dz * ratio,
            from.rotation });
    }
}

struct FileStamp
{
    std::uintmax_t                  size = 0U;
    std::filesystem::file_time_type writeTime;

    [[nodiscard]] bool operator==(const FileStamp&) const = default;
};

[[nodiscard]] std::optional<FileStamp> stampFile(const std::filesystem::path& path)
{
    std::error_code error;
    const auto      size = std::filesystem::file_size(path, error);
    if (error)
    {
        return std::nullopt;
    }
    const auto writeTime = std::filesystem::last_write_time(path, error);
    if (error)
    {
        return std::nullopt;
    }
    return FileStamp{ size, writeTime };
}

// A loaded mesh is immutable, so every loader in the process shares one copy per
// file. An entry is reused only while the file's size and write time still match,
// which keeps a regenerated .nav file from being served stale.
class LoadedNavmeshCache
{
public:
    [[nodiscard]] std::shared_ptr<const common::DetourNavmesh> Find(
        const std::string& key, const FileStamp& stamp) const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto                  found = entries_.find(key);
        return found != entries_.end() && found->second.stamp == stamp ? found->second.navmesh : nullptr;
    }

    void Store(const std::string& key, const FileStamp& stamp, std::shared_ptr<const common::DetourNavmesh> navmesh)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        entries_.insert_or_assign(key, Entry{ stamp, std::move(navmesh) });
    }

private:
    struct Entry
    {
        FileStamp                                    stamp;
        std::shared_ptr<const common::DetourNavmesh> navmesh;
    };

    mutable std::mutex                     mutex_;
    std::unordered_map<std::string, Entry> entries_;
};

LoadedNavmeshCache& navmeshCache()
{
    static LoadedNavmeshCache cache;
    return cache;
}

class DetourNavmeshProvider final : public NavmeshProvider
{
public:
    explicit DetourNavmeshProvider(std::shared_ptr<const common::DetourNavmesh> navmesh)
    : navmesh_(std::move(navmesh))
    {
    }

    [[nodiscard]] bool HasNavmesh() const override
    {
        return navmesh_ != nullptr && navmesh_->IsLoaded();
    }

    [[nodiscard]] std::optional<CharacterPosition> MoveAlongSurface(
        const CharacterPosition& start, const CharacterPosition& end) const override
    {
        const auto surface = navmesh_ ? navmesh_->MoveAlongSurface(toNavmeshPoint(start), toNavmeshPoint(end), kPathQueryExtents) : std::nullopt;
        return surface ? std::optional{ toCharacterPosition(*surface, start.rotation) } : std::nullopt;
    }

    [[nodiscard]] bool HasLineOfSight(
        const CharacterPosition& start, const CharacterPosition& end) const override
    {
        return navmesh_ && navmesh_->HasLineOfSight(toNavmeshPoint(start), toNavmeshPoint(end), kPathQueryExtents);
    }

    [[nodiscard]] std::optional<CharacterPosition> ClampStraightBattleMovement(
        const CharacterPosition& start, const CharacterPosition& end) const override
    {
        const auto floor = navmesh_ ? navmesh_->ClampStraightMovement(toNavmeshPoint(start), toNavmeshPoint(end)) : std::nullopt;
        return floor ? std::optional{ toCharacterPosition(*floor, start.rotation) } : std::nullopt;
    }

    [[nodiscard]] double Clearance(
        const CharacterPosition& origin, double dirX, double dirZ, double maxDist) const override
    {
        const double length = std::hypot(dirX, dirZ);
        if (navmesh_ == nullptr || length <= 1e-9 || !(maxDist > 0.0))
        {
            return std::max(0.0, maxDist);
        }
        const common::NavmeshPoint end{
            static_cast<float>(origin.x + dirX / length * maxDist),
            static_cast<float>(origin.y),
            static_cast<float>(origin.z + dirZ / length * maxDist)
        };
        const std::optional<float> reach = navmesh_->RaycastDistance(toNavmeshPoint(origin), end, kPathQueryExtents);
        // A mesh query that fails (no polygon near the origin) reports blocked, not open.
        return reach.has_value() ? std::min(maxDist, static_cast<double>(*reach)) : 0.0;
    }

    [[nodiscard]] std::vector<CharacterPosition> GetPath(
        const CharacterPosition& start,
        const CharacterPosition& end,
        double                   stepSize,
        std::size_t              maxPoints) const override
    {
        return GetPathInRange(start, end, stepSize, maxPoints, 0.0);
    }

    [[nodiscard]] std::vector<CharacterPosition> GetPathInRange(
        const CharacterPosition& start,
        const CharacterPosition& end,
        double                   stepSize,
        std::size_t              maxPoints,
        double                   stopRing) const override
    {
        if (navmesh_ == nullptr || maxPoints == 0U)
        {
            return {};
        }

        const common::NavmeshPathCorridor corridor =
            navmesh_->FindPathCorridor(toNavmeshPoint(start), toNavmeshPoint(end), kPathQueryExtents);
        if (!corridor.found || corridor.points.empty())
        {
            return {};
        }
        if (corridor.partial)
        {
            const auto&  terminal            = corridor.points.back();
            const double horizontalTolerance = std::max(
                kPartialPathMinimumHorizontalToleranceYalms,
                std::isfinite(stopRing) ? stopRing : 0.0);
            if (std::hypot(static_cast<double>(terminal.x) - end.x,
                           static_cast<double>(terminal.z) - end.z) > horizontalTolerance ||
                std::abs(static_cast<double>(terminal.y) - end.y) > kPartialPathVerticalToleranceYalms)
            {
                return {};
            }
        }

        std::vector<CharacterPosition> path;
        path.reserve(std::min(maxPoints, corridor.points.size()));
        CharacterPosition previous = start;
        for (const common::NavmeshPoint& point : corridor.points)
        {
            const CharacterPosition target = toCharacterPosition(point, start.rotation);
            const double            dx     = target.x - previous.x;
            const double            dz     = target.z - previous.z;
            if (std::sqrt(dx * dx + dz * dz) > 1e-6)
            {
                appendSegment(previous, target, stepSize, maxPoints, path);
            }
            previous = target;
            if (path.size() >= maxPoints)
            {
                break;
            }
        }
        return path;
    }

    [[nodiscard]] std::optional<CharacterPosition> SnapToGround(
        const CharacterPosition& position) const override
    {
        if (navmesh_ == nullptr)
        {
            return std::nullopt;
        }

        const std::optional<common::NavmeshPoint> snapped =
            navmesh_->SnapToGround(toNavmeshPoint(position), kPathQueryExtents);
        if (!snapped.has_value())
        {
            return std::nullopt;
        }
        return toCharacterPosition(*snapped, position.rotation);
    }

private:
    std::shared_ptr<const common::DetourNavmesh> navmesh_;
};

} // namespace

bool NavmeshHandle::IsLoaded() const
{
    return navmesh != nullptr && navmesh->IsLoaded();
}

bool NavmeshLoader::ShouldReportFailure(std::string_view zoneName) const
{
    std::lock_guard<std::mutex> lock(failureMutex_);
    return reportedFailures_.emplace(zoneName).second;
}

bool NavmeshLoader::ShouldReportMissingRoot() const
{
    std::lock_guard<std::mutex> lock(failureMutex_);
    return !std::exchange(reportedMissingRoot_, true);
}

FileNavmeshLoader::FileNavmeshLoader(std::filesystem::path root)
: root_(std::move(root))
{
}

NavmeshLoadResult FileNavmeshLoader::Load(std::string_view zoneName) const
{
    NavmeshLoadResult result;
    if (!isZoneFileStem(zoneName))
    {
        result.error = "zone '" + std::string(zoneName) + "' is not a valid navmesh file stem";
        return result;
    }

    // status() reports not_found without throwing; a root that exists but is
    // not a directory falls through to per-zone failures below.
    std::error_code rootError;
    if (std::filesystem::status(root_, rootError).type() == std::filesystem::file_type::not_found)
    {
        result.rootMissing = true;
        result.error       = "navmesh directory " + root_.string() + " does not exist";
        return result;
    }

    const std::filesystem::path    path = root_ / (std::string(zoneName) + ".nav");
    std::error_code                keyError;
    const std::string              cacheKey = std::filesystem::absolute(path, keyError).lexically_normal().string();
    const std::optional<FileStamp> stamp    = keyError ? std::nullopt : stampFile(path);
    // A file that stats but no longer opens must fail as a fresh load would.
    if (stamp.has_value() && std::ifstream(path, std::ios::binary).is_open())
    {
        if (auto cached = navmeshCache().Find(cacheKey, *stamp))
        {
            result.handle = NavmeshHandle{ std::string(zoneName), cached->PolygonCount(), std::move(cached) };
            return result;
        }
    }

    std::string                            loadError;
    std::unique_ptr<common::DetourNavmesh> loaded = common::DetourNavmesh::LoadFromFile(path, loadError);
    if (loaded == nullptr)
    {
        result.error = "zone '" + std::string(zoneName) + "': " + loadError;
        return result;
    }

    std::shared_ptr<const common::DetourNavmesh> shared(std::move(loaded));
    if (stamp.has_value())
    {
        navmeshCache().Store(cacheKey, *stamp, shared);
    }
    result.handle = NavmeshHandle{ std::string(zoneName), shared->PolygonCount(), std::move(shared) };
    return result;
}

std::unique_ptr<NavmeshProvider> FileNavmeshLoader::Provider(const NavmeshHandle& handle) const
{
    if (!handle.IsLoaded())
    {
        return std::make_unique<StraightLineNavmesh>();
    }
    return std::make_unique<DetourNavmeshProvider>(handle.navmesh);
}

std::optional<NavmeshHandle> LoadZoneNavmesh(const ZoneDefinition& zone, const NavmeshLoader& loader)
{
    if (!zone.loadNavMesh)
    {
        return std::nullopt;
    }

    NavmeshLoadResult result = loader.Load(zone.zoneName);
    if (!result.handle.has_value())
    {
        if (result.rootMissing)
        {
            if (loader.ShouldReportMissingRoot())
            {
                ShowInfoFmt("Navmesh directory absent, zones use straight-line paths: {}", result.error);
            }
        }
        else if (loader.ShouldReportFailure(zone.zoneName))
        {
            ShowWarningFmt("Navmesh load failed for zone '{}': {}", zone.zoneName, result.error);
        }
    }
    return std::move(result.handle);
}

std::unique_ptr<NavmeshProvider> ZoneNavmeshProvider(
    const std::optional<NavmeshHandle>& handle,
    const NavmeshLoader&                loader)
{
    if (!handle.has_value())
    {
        return std::make_unique<StraightLineNavmesh>();
    }
    return loader.Provider(*handle);
}

} // namespace bahamut::map
