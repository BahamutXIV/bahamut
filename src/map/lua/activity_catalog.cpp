#include "activity_catalog.h"

#include "data/loader.h"

#include <exception>
#include <utility>

namespace bahamut::map
{

ActivityCatalogResult LoadActivityCatalogs(const std::filesystem::path& gatheringPath, const std::filesystem::path& fishingPath)
{
    try
    {
        auto gatheringRecords = data::LoadGatheringCatalog(gatheringPath);
        auto fishingRecords   = data::LoadFishingCatalog(fishingPath);
        auto gatheringCatalog = std::make_shared<const GatheringCatalog>(std::move(gatheringRecords.points), std::move(gatheringRecords.pools), std::move(gatheringRecords.entries), gatheringRecords.policy);
        auto fishingCatalog   = std::make_shared<const FishingCatalog>(std::move(fishingRecords.pools), std::move(fishingRecords.entries), std::move(fishingRecords.areas), std::move(fishingRecords.baitRules));
        return { std::move(gatheringCatalog), std::move(fishingCatalog), {} };
    }
    catch (const std::exception& error)
    {
        return { nullptr, nullptr, error.what() };
    }
}

} // namespace bahamut::map
