#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>

namespace bahamut::map
{

namespace data::guildleves
{

struct Placement;

}

struct MapLuaGuildleveEntry
{
    // faction_credit_required is not exposed to Lua.
    std::uint32_t                                      guildleveId           = 0;
    std::uint32_t                                      classType             = 0;
    std::uint32_t                                      location              = 0;
    std::uint16_t                                      level                 = 0;
    std::uint32_t                                      aetheryte             = 0;
    std::uint32_t                                      plateId               = 0;
    std::uint32_t                                      borderId              = 0;
    std::uint32_t                                      objective             = 0;
    std::uint32_t                                      partyRecommended      = 0;
    std::uint32_t                                      targetLocation        = 0;
    std::uint32_t                                      authority             = 0;
    std::uint8_t                                       timeLimit             = 0;
    std::uint32_t                                      skill                 = 0;
    std::uint8_t                                       favorCount            = 0;
    std::int8_t                                        aim1                  = 0;
    std::int8_t                                        aim2                  = 0;
    std::int8_t                                        aim3                  = 0;
    std::int8_t                                        aim4                  = 0;
    std::uint32_t                                      item1                 = 0;
    std::uint32_t                                      item2                 = 0;
    std::uint32_t                                      item3                 = 0;
    std::uint32_t                                      item4                 = 0;
    std::uint32_t                                      mob1                  = 0;
    std::uint32_t                                      mob2                  = 0;
    std::uint32_t                                      mob3                  = 0;
    std::uint32_t                                      mob4                  = 0;
    std::uint16_t                                      factionCreditRequired = 0;
    std::shared_ptr<const data::guildleves::Placement> placement;
};

struct MapLuaLocalGuildleveVariant
{
    std::uint8_t  variant           = 0;
    std::uint32_t objectiveItemId   = 0;
    std::uint32_t objectiveQuantity = 0;
    std::uint32_t numberOfAttempts  = 0;
    std::uint32_t recommendedLevel  = 0;
    std::uint32_t rewardItemId      = 0;
    std::uint32_t rewardQuantity    = 0;
};

struct MapLuaLocalGuildleveEntry
{
    std::uint32_t                              guildleveId         = 0;
    std::uint32_t                              plateId             = 0;
    std::uint32_t                              borderId            = 0;
    std::uint32_t                              recommendedClass    = 0;
    std::uint32_t                              issuingLocation     = 0;
    std::uint32_t                              guildleveLocation   = 0;
    std::uint32_t                              deliveryDisplayName = 0;
    std::array<std::uint32_t, 4>               unknown{};
    std::array<MapLuaLocalGuildleveVariant, 4> variants{};
};

struct MapLuaGuildleveDefinition
{
    MapLuaGuildleveEntry catalog;
    std::string          directorPath;
    std::string          contentScript;
};

} // namespace bahamut::map
