#pragma once

#include "class_id.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace bahamut::map::gathering
{

inline constexpr ClassId kClassMiner    = ClassId::Min;
inline constexpr ClassId kClassBotanist = ClassId::Btn;
inline constexpr ClassId kClassFisher   = ClassId::Fsh;

inline constexpr std::uint16_t kCommandMine      = 22002;
inline constexpr std::uint16_t kCommandLog       = 22003;
inline constexpr std::uint16_t kCommandFish      = 22004;
inline constexpr std::uint16_t kCommandQuarry    = 22006;
inline constexpr std::uint16_t kCommandHarvest   = 22007;
inline constexpr std::uint16_t kCommandSpearfish = 22008;

inline constexpr std::uint32_t kActorMine      = 1200052;
inline constexpr std::uint32_t kActorQuarry    = 1200053;
inline constexpr std::uint32_t kActorLog       = 1200054;
inline constexpr std::uint32_t kActorHarvest   = 1200055;
inline constexpr std::uint32_t kActorFish      = 1200056;
inline constexpr std::uint32_t kActorSpearfish = 1200057;

[[nodiscard]] inline std::uint16_t PlaceDrivenVariation(std::uint32_t commandId)
{
    switch (commandId)
    {
        case kCommandMine:
            return 20001;
        case kCommandLog:
            return 20002;
        case kCommandFish:
            return 20003;
        case kCommandQuarry:
            return 20005;
        case kCommandHarvest:
            return 20006;
        case kCommandSpearfish:
            return 20007;
        default:
            return 0;
    }
}

[[nodiscard]] inline std::string NormalizeGatheringType(std::string_view raw)
{
    std::string folded;
    folded.reserve(raw.size());
    for (char value : raw)
    {
        if (value == '_' || value == '-' || value == ' ')
        {
            continue;
        }
        folded.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(value))));
    }
    if (folded == "mine" || folded == "mineraldeposit" || folded == "mineraldeposits")
    {
        return "mining";
    }
    if (folded == "quarry")
    {
        return "quarrying";
    }
    if (folded == "log" || folded == "tree" || folded == "maturetree" || folded == "maturetrees")
    {
        return "logging";
    }
    if (folded == "harvest")
    {
        return "harvesting";
    }
    if (folded == "fish" || folded == "fishingspot" || folded == "schooloffish")
    {
        return "fishing";
    }
    if (folded == "spearfish" || folded == "spearfishingspot")
    {
        return "spearfishing";
    }
    return folded;
}

[[nodiscard]] inline std::string GatheringPoolType(std::string_view normalizedType)
{
    if (normalizedType == "mining" || normalizedType == "quarrying")
    {
        return "miner";
    }
    if (normalizedType == "logging" || normalizedType == "harvesting")
    {
        return "botanist";
    }
    if (normalizedType == "fishing" || normalizedType == "spearfishing")
    {
        return "fisher";
    }
    return std::string(normalizedType);
}

[[nodiscard]] inline ClassId GatheringClassForType(std::string_view normalizedType)
{
    if (normalizedType == "mining" || normalizedType == "quarrying")
    {
        return kClassMiner;
    }
    if (normalizedType == "logging" || normalizedType == "harvesting")
    {
        return kClassBotanist;
    }
    if (normalizedType == "fishing" || normalizedType == "spearfishing")
    {
        return kClassFisher;
    }
    return kNoClassId;
}

[[nodiscard]] inline bool CommandMatchesType(std::uint32_t commandId, std::string_view normalizedType)
{
    switch (commandId)
    {
        case kCommandMine:
            return normalizedType == "mining";
        case kCommandQuarry:
            return normalizedType == "quarrying";
        case kCommandLog:
            return normalizedType == "logging";
        case kCommandHarvest:
            return normalizedType == "harvesting";
        case kCommandFish:
            return normalizedType == "fishing";
        case kCommandSpearfish:
            return normalizedType == "spearfishing";
        default:
            return false;
    }
}

[[nodiscard]] inline bool IsSecondaryCommand(std::uint32_t commandId)
{
    return commandId == kCommandQuarry || commandId == kCommandHarvest;
}

[[nodiscard]] inline bool IsMainHandCommand(std::uint32_t commandId)
{
    return commandId == kCommandMine || commandId == kCommandLog;
}

struct GatheringPoint
{
    std::uint32_t id      = 0;
    std::uint32_t zoneId  = 0;
    std::uint32_t placeId = 0;
    std::string   placeName;
    std::string   gatheringType;
    ClassId       classId      = kNoClassId;
    std::uint32_t commandId    = 0;
    std::uint8_t  grade        = 1;
    std::uint8_t  minLevel     = 0;
    float         posX         = 0.000F;
    float         posY         = 0.000F;
    float         posZ         = 0.000F;
    float         rot          = 0.000F;
    float         radius       = 4.0F;
    std::uint32_t actorClassId = 0;
    std::uint32_t itemPoolId   = 0;
    std::string   label;
    bool          hidden               = false;
    bool          requiresTruth        = false;
    bool          guildlevePrivateOnly = false;

    [[nodiscard]] double DistanceSquared(float x, float z) const
    {
        const double dx = static_cast<double>(posX) - x;
        const double dz = static_cast<double>(posZ) - z;
        return dx * dx + dz * dz;
    }
};

struct LandGatheringPool
{
    std::uint32_t id            = 0;
    std::uint32_t placeId       = 0;
    std::uint16_t actionCommand = 0;
    std::string   gatheringType;
    std::uint8_t  minLevel = 0;
    std::string   label;
};

struct LandGatheringPoolEntry
{
    std::uint32_t              poolId = 0;
    std::uint32_t              itemId = 0;
    std::string                itemName;
    int                        weight      = 100;
    std::uint8_t               minQuantity = 1;
    std::uint8_t               maxQuantity = 1;
    std::optional<std::int8_t> sweetSpot;
    // Quest-only finds: offered while the character holds this quest at minPhase or later.
    std::optional<std::uint32_t> requiredQuestId;
    std::uint32_t                minPhase = 0;
};

// Actor IDs are supplied by the spawn owner after event actors have been
// emitted. Keeping the catalog point ID separate preserves both identities.
struct ActorSpawnCache
{
    std::uint32_t actorId           = 0;
    std::uint32_t pointId           = 0;
    std::uint32_t zoneId            = 0;
    std::uint32_t actorClassId      = 0;
    std::uint32_t commandId         = 0;
    std::uint32_t appearanceClassId = 0;
    float         posX              = 0.000F;
    float         posY              = 0.000F;
    float         posZ              = 0.000F;
    float         rot               = 0.000F;
    float         radius            = 0.0F;
    bool          hidden            = false;
    bool          requiresTruth     = false;
    std::string   name;
};

[[nodiscard]] inline std::uint32_t RuntimeAppearance(std::string_view normalizedType)
{
    if (normalizedType == "mining" || normalizedType == "quarrying")
    {
        return 1200029;
    }
    if (normalizedType == "logging")
    {
        return 1200002;
    }
    if (normalizedType == "harvesting")
    {
        return 1200053;
    }
    if (normalizedType == "spearfishing")
    {
        return 1200003;
    }
    return 0;
}

[[nodiscard]] inline std::optional<ActorSpawnCache> ProjectPointForActorSpawn(
    const GatheringPoint& point, std::uint32_t actorId)
{
    if (actorId == 0 || point.id == 0 || point.zoneId == 0 || point.actorClassId == 0 ||
        PlaceDrivenVariation(point.commandId) == 0 ||
        point.classId != GatheringClassForType(point.gatheringType) ||
        !CommandMatchesType(point.commandId, point.gatheringType))
    {
        return std::nullopt;
    }

    ActorSpawnCache cache;
    cache.actorId           = actorId;
    cache.pointId           = point.id;
    cache.zoneId            = point.zoneId;
    cache.actorClassId      = point.actorClassId;
    cache.commandId         = point.commandId;
    cache.appearanceClassId = RuntimeAppearance(point.gatheringType);
    cache.posX              = point.posX;
    cache.posY              = point.posY;
    cache.posZ              = point.posZ;
    cache.rot               = point.rot;
    cache.radius            = point.radius;
    cache.hidden            = point.hidden;
    cache.requiresTruth     = point.requiresTruth;
    cache.name              = point.label.empty() ? point.placeName : point.label;
    return cache;
}

} // namespace bahamut::map::gathering
