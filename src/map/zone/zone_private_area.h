#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace bahamut::map
{

struct ZonePrivateArea
{
    std::uint32_t id           = 0;
    std::uint32_t parentZoneId = 0;
    std::string   classPath;
    std::string   privateAreaName;
    std::uint32_t privateAreaType = 0;
    std::uint16_t dayMusic        = 0;
    std::uint16_t nightMusic      = 0;
    std::uint16_t battleMusic     = 0;
};

enum class ZonePrivateAreaRegistryError
{
    None,
    DuplicatePrivateAreaId,
    DuplicatePrivateAreaKey
};

class ZonePrivateAreaRegistry
{
public:
    [[nodiscard]] const ZonePrivateArea* GetPrivateArea(std::uint32_t privateAreaId) const;
    [[nodiscard]] const ZonePrivateArea* GetPrivateArea(
        std::uint32_t    parentZoneId,
        std::string_view privateAreaName,
        std::uint32_t    privateAreaType) const;

    [[nodiscard]] ZonePrivateAreaRegistryError AddPrivateArea(ZonePrivateArea privateArea);

private:
    struct ZonePrivateAreaKey
    {
        std::uint32_t parentZoneId = 0;
        std::string   privateAreaName;
        std::uint32_t privateAreaType = 0;

        [[nodiscard]] bool operator==(const ZonePrivateAreaKey& other) const;
    };

    struct ZonePrivateAreaKeyHash
    {
        [[nodiscard]] std::size_t operator()(const ZonePrivateAreaKey& key) const;
    };

    std::vector<ZonePrivateArea>                                                privateAreas_;
    std::unordered_map<std::uint32_t, std::size_t>                              idToIndex_;
    std::unordered_map<ZonePrivateAreaKey, std::size_t, ZonePrivateAreaKeyHash> keyToIndex_;
};

struct ZonePrivateAreaRegistryBuildResult
{
    std::optional<ZonePrivateAreaRegistry> registry;
    ZonePrivateAreaRegistryError           error         = ZonePrivateAreaRegistryError::None;
    std::uint32_t                          privateAreaId = 0;
    std::uint32_t                          parentZoneId  = 0;
    std::string                            privateAreaName;
    std::uint32_t                          privateAreaType = 0;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] ZonePrivateAreaRegistryBuildResult BuildZonePrivateAreaRegistry(
    std::span<const ZonePrivateArea> privateAreas);

} // namespace bahamut::map
