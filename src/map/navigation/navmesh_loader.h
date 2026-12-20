#pragma once

#include "navigation/navmesh_provider.h"
#include "navmesh/detour_navmesh.h"
#include "zone/zone_definition.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>

namespace bahamut::map
{

struct NavmeshHandle
{
    std::string                                  zoneName;
    std::uint32_t                                polygonCount = 0U;
    std::shared_ptr<const common::DetourNavmesh> navmesh;

    [[nodiscard]] bool IsLoaded() const;
};

struct NavmeshLoadResult
{
    std::optional<NavmeshHandle> handle;
    std::string                  error;
    // Set when the navmesh directory itself is absent. Runtime files are
    // generated outside the repository, so a missing directory is the expected
    // straight-line fallback rather than a fault.
    bool rootMissing = false;
};

class NavmeshLoader
{
public:
    virtual ~NavmeshLoader() = default;

    [[nodiscard]] virtual NavmeshLoadResult                Load(std::string_view zoneName) const       = 0;
    [[nodiscard]] virtual std::unique_ptr<NavmeshProvider> Provider(const NavmeshHandle& handle) const = 0;

    [[nodiscard]] bool ShouldReportFailure(std::string_view zoneName) const;
    [[nodiscard]] bool ShouldReportMissingRoot() const;

private:
    mutable std::mutex                      failureMutex_;
    mutable std::unordered_set<std::string> reportedFailures_;
    mutable bool                            reportedMissingRoot_ = false;
};

class FileNavmeshLoader final : public NavmeshLoader
{
public:
    explicit FileNavmeshLoader(std::filesystem::path root = "navmeshes");

    [[nodiscard]] NavmeshLoadResult                Load(std::string_view zoneName) const override;
    [[nodiscard]] std::unique_ptr<NavmeshProvider> Provider(const NavmeshHandle& handle) const override;

private:
    std::filesystem::path root_;
};

[[nodiscard]] std::optional<NavmeshHandle> LoadZoneNavmesh(
    const ZoneDefinition& zone,
    const NavmeshLoader&  loader);

[[nodiscard]] std::unique_ptr<NavmeshProvider> ZoneNavmeshProvider(
    const std::optional<NavmeshHandle>& handle,
    const NavmeshLoader&                loader);

} // namespace bahamut::map
