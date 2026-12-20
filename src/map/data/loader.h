#pragma once

#include "data/datasets/fishing/dataset.h"
#include "data/datasets/gathering/dataset.h"
#include "data/datasets/guildleves/dataset.h"
#include "data/datasets/mob_pools/dataset.h"

#include "data/datasets/zones/mobs/dataset.h"

#include <array>
#include <filesystem>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace bahamut::map
{

struct MapLuaItemEntry;

}

namespace bahamut::map::data
{

struct ActorClass
{
    std::string   classPath;
    std::uint32_t propertyFlags{};
    std::uint32_t displayNameId{};
    std::string   eventConditions;
};

struct Population
{
    pools::Dataset::Records             pools;
    std::vector<mobs::Records>          zones;
    std::map<std::uint32_t, ActorClass> actorClasses;
    // Drops by actor class for Behest and guildleve mobs whose own template has none.
    std::map<std::uint32_t, std::shared_ptr<const mobs::LootDefinition>> contentMobDrops;
};

struct MobRaceAffinity
{
    std::uint8_t element = 0;
    // Damage taken by Fire, Ice, Wind, Earth, Lightning, Water.
    std::array<double, 6> multipliers{ 1.0, 1.0, 1.0, 1.0, 1.0, 1.0 };
};

// Race data is loaded at population startup, before battle dispatch begins.
[[nodiscard]] MobRaceAffinity FindMobRaceAffinity(std::uint32_t raceId);

[[nodiscard]] std::string ReadFile(const std::filesystem::path& path);
[[nodiscard]] Population  LoadPopulationFiles(const std::filesystem::path& root = "data");
[[nodiscard]] Population  LoadMobPopulation(
    std::span<const MapLuaItemEntry> itemCatalog,
    const std::filesystem::path&     root = "data");
// Errors carry the file path as a prefix.
[[nodiscard]] fishing_catalog::Records        LoadFishingCatalog(const std::filesystem::path& path = "data/fishing.yaml");
[[nodiscard]] gathering_catalog::Records      LoadGatheringCatalog(const std::filesystem::path& path = "data/gathering.yaml");
[[nodiscard]] std::vector<guildleves::Record> LoadGuildlevePlacementFiles(
    const std::filesystem::path& root = "data/guildleves");
[[nodiscard]] std::string ResolveClassPath(const pools::Pool& pool, const ActorClass& actorClass);
// The pool's modifier rows with the spawn's rows replacing any of the same id and kind.
[[nodiscard]] std::vector<pools::Modifier> EffectiveModifiers(const pools::Pool& pool, const mobs::Spawn& spawn);

} // namespace bahamut::map::data
