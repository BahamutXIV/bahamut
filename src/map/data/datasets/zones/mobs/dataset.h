#pragma once

#include "actor/character_state.h"
#include "data/datasets/mob_pools/dataset.h"
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::map::data::mobs
{

struct Attributes
{
    std::string   privateAreaName{};
    std::uint32_t privateAreaLevel{ 0 };
    std::uint32_t spawnType{ 0 };
    std::uint32_t animationId{ 0 };
    std::uint32_t actorState{ 0 };
    bool          isAmbient{ false };
    std::uint8_t  spawnStartHour{ 0 };
    std::uint8_t  spawnEndHour{ 0 };
    std::uint16_t spawnWeather{ 0 };
    std::uint32_t respawnTime{ 0 };
    std::uint32_t hp{ 0 };
    std::uint32_t mp{ 0 };
    std::uint32_t allegiance{ 0 };
    std::uint16_t spellId{ 0 };
    std::uint16_t spellDamage{ 0 };
    double        spellRange{ 0 };
    std::uint32_t castMs{ 0 };
    std::uint32_t recastMs{ 0 };
    std::uint8_t  castType{ 0 };
    bool          despawnOnConditionLoss{ true };
    bool          noExperience{ false };
};

struct AuthoredDrop
{
    std::string   item;
    std::uint32_t quantity{};
    double        chancePercent{};
    std::uint8_t  requiredPart{};
};

struct LootDrop
{
    std::uint32_t itemId{};
    std::uint32_t quantity{};
    double        chancePercent{};
    // 0 = always; 1..8 = only when that body part broke before death.
    std::uint8_t requiredPart{};
};

struct LootDefinition
{
    std::vector<LootDrop> drops;
};

struct Template
{
    std::string                           name;
    Attributes                            attributes;
    std::uint32_t                         id{ 0 };
    std::string                           pool{};
    std::string                           script{};
    std::vector<AuthoredDrop>             authoredDrops;
    std::shared_ptr<const LootDefinition> loot;
};

struct Spawn
{
    std::uint32_t                id{};
    CharacterPosition            position;
    std::uint16_t                minLevel{};
    std::uint16_t                maxLevel{};
    std::string                  templateName{};
    std::string                  script{};
    std::string                  uniqueId{};
    std::string                  customDisplayName{};
    std::uint16_t                hpOverride{ 0 };
    std::uint16_t                mpOverride{ 0 };
    std::string                  slotKey{};
    std::string                  linkGroup{};
    bool                         roams{ true };
    std::optional<std::uint32_t> member{};
    // Rows that replace the pool's own row of the same id and kind.
    std::vector<pools::Modifier> modifiers{};
};

struct Records
{
    std::uint32_t                   zoneId{};
    std::map<std::string, Template> templates;
    std::vector<Spawn>              spawns;
};

struct Dataset
{
    static Records Decode(std::string_view text);
    static void    VerifyZone(const Records& records, std::uint32_t zoneId);
};

} // namespace bahamut::map::data::mobs
