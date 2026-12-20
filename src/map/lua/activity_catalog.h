#pragma once

#include "fishing_catalog.h"
#include "gathering_catalog.h"

#include <filesystem>
#include <memory>
#include <string>

namespace bahamut::map
{

struct ActivityCatalogResult
{
    std::shared_ptr<const GatheringCatalog> gathering;
    std::shared_ptr<const FishingCatalog>   fishing;
    std::string                             message;

    [[nodiscard]] bool Succeeded() const
    {
        return gathering && fishing;
    }
};

// Both catalogs come from their YAML files; failure publishes neither.
[[nodiscard]] ActivityCatalogResult LoadActivityCatalogs(
    const std::filesystem::path& gatheringPath = "data/gathering.yaml",
    const std::filesystem::path& fishingPath   = "data/fishing.yaml");

} // namespace bahamut::map
