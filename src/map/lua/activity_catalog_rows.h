#pragma once

#include "fishing/fishing_data.h"
#include "gathering/gathering_point.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace bahamut::map::activity_records
{

// Every native catalog acquisition path applies these row rules.
template <typename Record, typename Row>
[[nodiscard]] std::optional<Record> InvalidRecord(const Row& row, const char* field)
{
    if constexpr (requires { row.InvalidField(field); })
    {
        row.InvalidField(field);
    }
    else
    {
        return std::nullopt;
    }
}

template <typename Row>
[[nodiscard]] std::optional<std::uint32_t> ReadUInt32(const Row& row, const std::string& column)
{
    if (row.isNull(column))
    {
        return std::nullopt;
    }
    const std::int64_t value = row.template get<std::int64_t>(column);
    if (value < 0 || static_cast<std::uint64_t>(value) > std::numeric_limits<std::uint32_t>::max())
    {
        return std::nullopt;
    }
    return static_cast<std::uint32_t>(value);
}

template <typename Row>
[[nodiscard]] std::optional<std::uint8_t> ReadUInt8(const Row& row, const std::string& column)
{
    const auto value = ReadUInt32(row, column);
    if (!value || *value > std::numeric_limits<std::uint8_t>::max())
    {
        return std::nullopt;
    }
    return static_cast<std::uint8_t>(*value);
}

template <typename Row>
[[nodiscard]] std::optional<std::int8_t> ReadInt8(const Row& row, const std::string& column)
{
    if (row.isNull(column))
    {
        return std::nullopt;
    }
    const std::int64_t value = row.template get<std::int64_t>(column);
    if (value < std::numeric_limits<std::int8_t>::min() || value > std::numeric_limits<std::int8_t>::max())
    {
        return std::nullopt;
    }
    return static_cast<std::int8_t>(value);
}

template <typename Row>
[[nodiscard]] std::optional<float> ReadFloat(const Row& row, const std::string& column)
{
    if (row.isNull(column))
    {
        return std::nullopt;
    }
    const float value = row.template get<float>(column);
    return std::isfinite(value) ? std::optional<float>(value) : std::nullopt;
}

template <typename Row>
[[nodiscard]] std::optional<std::string> ReadString(const Row& row, const std::string& column)
{
    if (row.isNull(column))
    {
        return std::nullopt;
    }
    return row.template get<std::string>(column);
}

template <typename Row>
[[nodiscard]] std::optional<bool> ReadBool(const Row& row, const std::string& column)
{
    const auto value = ReadUInt32(row, column);
    if (!value || *value > 1)
    {
        return std::nullopt;
    }
    return *value != 0;
}

template <typename Row>
[[nodiscard]] std::optional<double> ReadDouble(const Row& row, const std::string& column)
{
    if (row.isNull(column))
    {
        return std::nullopt;
    }
    const double value = row.template get<double>(column);
    return std::isfinite(value) ? std::optional<double>(value) : std::nullopt;
}

template <typename Row>
[[nodiscard]] std::optional<std::string> ReadLower(const Row& row, const std::string& column)
{
    auto value = ReadString(row, column);
    if (!value || value->empty())
    {
        return std::nullopt;
    }
    std::transform(value->begin(), value->end(), value->begin(), [](unsigned char character)
                   {
                       return static_cast<char>(std::tolower(character));
                   });
    return value;
}

template <typename Row, typename Record>
[[nodiscard]] bool ReadQuestGate(const Row& row, Record& record)
{
    if (row.isNull("required_quest_id"))
    {
        return row.isNull("min_phase");
    }
    const auto questId = ReadUInt32(row, "required_quest_id");
    if (!questId || *questId == 0)
    {
        return false;
    }
    record.requiredQuestId = *questId;
    if (!row.isNull("min_phase"))
    {
        const auto phase = ReadUInt32(row, "min_phase");
        if (!phase)
        {
            return false;
        }
        record.minPhase = *phase;
    }
    return true;
}

namespace land
{

template <typename Row>
[[nodiscard]] std::optional<gathering::GatheringPoint> MakePoint(const Row& row)
{
    const auto        id             = ReadUInt32(row, "id");
    const auto        zoneId         = ReadUInt32(row, "zone_id");
    const auto        placeId        = ReadUInt32(row, "place_id");
    const auto        placeName      = ReadString(row, "place_name");
    const auto        gatheringType  = ReadString(row, "gathering_type");
    const auto        classId        = ReadUInt8(row, "class_id");
    const auto        commandId      = ReadUInt32(row, "command_id");
    const auto        grade          = ReadUInt8(row, "grade");
    const auto        minLevel       = ReadUInt8(row, "min_level");
    const auto        posX           = ReadFloat(row, "pos_x");
    const auto        posY           = ReadFloat(row, "pos_y");
    const auto        posZ           = ReadFloat(row, "pos_z");
    const auto        rot            = ReadFloat(row, "rot");
    const auto        radius         = ReadFloat(row, "radius");
    const auto        actorClassId   = ReadUInt32(row, "actor_class_id");
    const auto        itemPoolId     = ReadUInt32(row, "item_pool_id");
    const auto        label          = ReadString(row, "label");
    const auto        hidden         = ReadBool(row, "hidden");
    const auto        requiresTruth  = ReadBool(row, "requires_truth");
    const std::string normalizedType = gatheringType
                                           ? gathering::NormalizeGatheringType(*gatheringType)
                                           : std::string{};
    if (!id || *id == 0)
    {
        return InvalidRecord<gathering::GatheringPoint>(row, "id");
    }
    if (!zoneId || *zoneId == 0)
    {
        return InvalidRecord<gathering::GatheringPoint>(row, "zone_id");
    }
    if (!placeId)
    {
        return InvalidRecord<gathering::GatheringPoint>(row, "place_id");
    }
    if (!placeName)
    {
        return InvalidRecord<gathering::GatheringPoint>(row, "place_name");
    }
    if (!gatheringType || normalizedType.empty())
    {
        return InvalidRecord<gathering::GatheringPoint>(row, "gathering_type");
    }
    if (!classId || ClassIdFromValue(*classId) != gathering::GatheringClassForType(normalizedType))
    {
        return InvalidRecord<gathering::GatheringPoint>(row, "class_id");
    }
    if (!commandId || *commandId > std::numeric_limits<std::uint16_t>::max() || !gathering::CommandMatchesType(*commandId, normalizedType))
    {
        return InvalidRecord<gathering::GatheringPoint>(row, "command_id");
    }
    if (!grade || *grade == 0)
    {
        return InvalidRecord<gathering::GatheringPoint>(row, "grade");
    }
    if (!minLevel)
    {
        return InvalidRecord<gathering::GatheringPoint>(row, "min_level");
    }
    if (!posX)
    {
        return InvalidRecord<gathering::GatheringPoint>(row, "pos_x");
    }
    if (!posY)
    {
        return InvalidRecord<gathering::GatheringPoint>(row, "pos_y");
    }
    if (!posZ)
    {
        return InvalidRecord<gathering::GatheringPoint>(row, "pos_z");
    }
    if (!rot)
    {
        return InvalidRecord<gathering::GatheringPoint>(row, "rot");
    }
    if (!radius || *radius <= 0.0F)
    {
        return InvalidRecord<gathering::GatheringPoint>(row, "radius");
    }
    if (!actorClassId || *actorClassId == 0)
    {
        return InvalidRecord<gathering::GatheringPoint>(row, "actor_class_id");
    }
    if (!itemPoolId)
    {
        return InvalidRecord<gathering::GatheringPoint>(row, "item_pool_id");
    }
    if (!label)
    {
        return InvalidRecord<gathering::GatheringPoint>(row, "label");
    }
    if (!hidden)
    {
        return InvalidRecord<gathering::GatheringPoint>(row, "hidden");
    }
    if (!requiresTruth)
    {
        return InvalidRecord<gathering::GatheringPoint>(row, "requires_truth");
    }

    gathering::GatheringPoint point;
    point.id            = *id;
    point.zoneId        = *zoneId;
    point.placeId       = *placeId;
    point.placeName     = *placeName;
    point.gatheringType = normalizedType;
    point.classId       = ClassIdFromValue(*classId);
    point.commandId     = *commandId;
    point.grade         = *grade;
    point.minLevel      = *minLevel;
    point.posX          = *posX;
    point.posY          = *posY;
    point.posZ          = *posZ;
    point.rot           = *rot;
    point.radius        = *radius;
    point.actorClassId  = *actorClassId;
    point.itemPoolId    = *itemPoolId;
    point.label         = *label;
    point.hidden        = *hidden;
    point.requiresTruth = *requiresTruth;
    return point;
}

template <typename Row>
[[nodiscard]] std::optional<gathering::LandGatheringPool> MakePool(const Row& row)
{
    const auto id            = ReadUInt32(row, "id");
    const auto placeId       = ReadUInt32(row, "place_id");
    const auto actionCommand = ReadUInt32(row, "action_command");
    const auto gatheringType = ReadString(row, "gathering_type");
    const auto minLevel      = ReadUInt8(row, "min_level");
    const auto label         = ReadString(row, "label");
    if (!id || *id == 0)
    {
        return InvalidRecord<gathering::LandGatheringPool>(row, "id");
    }
    if (!placeId)
    {
        return InvalidRecord<gathering::LandGatheringPool>(row, "place_id");
    }
    if (!actionCommand || *actionCommand > std::numeric_limits<std::uint16_t>::max())
    {
        return InvalidRecord<gathering::LandGatheringPool>(row, "action_command");
    }
    if (!gatheringType || gathering::NormalizeGatheringType(*gatheringType).empty())
    {
        return InvalidRecord<gathering::LandGatheringPool>(row, "gathering_type");
    }
    if (!minLevel)
    {
        return InvalidRecord<gathering::LandGatheringPool>(row, "min_level");
    }
    if (!label)
    {
        return InvalidRecord<gathering::LandGatheringPool>(row, "label");
    }
    return gathering::LandGatheringPool{
        *id,
        *placeId,
        static_cast<std::uint16_t>(*actionCommand),
        gathering::NormalizeGatheringType(*gatheringType),
        *minLevel,
        *label
    };
}

template <typename Row>
[[nodiscard]] std::optional<gathering::LandGatheringPoolEntry> MakeEntry(const Row& row)
{
    const auto                 poolId      = ReadUInt32(row, "pool_id");
    const auto                 itemId      = ReadUInt32(row, "item_id");
    const auto                 itemName    = ReadString(row, "item_name");
    const auto                 weight      = ReadUInt32(row, "weight");
    const auto                 minQuantity = ReadUInt8(row, "min_quantity");
    const auto                 maxQuantity = ReadUInt8(row, "max_quantity");
    std::optional<std::int8_t> sweetSpot;
    if (!row.isNull("sweet_spot"))
    {
        sweetSpot = ReadInt8(row, "sweet_spot");
    }
    if (!poolId || *poolId == 0)
    {
        return InvalidRecord<gathering::LandGatheringPoolEntry>(row, "pool_id");
    }
    if (!itemId || *itemId == 0)
    {
        return InvalidRecord<gathering::LandGatheringPoolEntry>(row, "item_id");
    }
    if (!itemName)
    {
        return InvalidRecord<gathering::LandGatheringPoolEntry>(row, "item_name");
    }
    if (!weight || *weight == 0 || *weight > static_cast<std::uint32_t>(std::numeric_limits<int>::max()))
    {
        return InvalidRecord<gathering::LandGatheringPoolEntry>(row, "weight");
    }
    if (!minQuantity || *minQuantity == 0)
    {
        return InvalidRecord<gathering::LandGatheringPoolEntry>(row, "min_quantity");
    }
    if (!maxQuantity || *maxQuantity < *minQuantity)
    {
        return InvalidRecord<gathering::LandGatheringPoolEntry>(row, "max_quantity");
    }
    if (!row.isNull("sweet_spot") && (!sweetSpot || *sweetSpot < -5 || *sweetSpot > 5))
    {
        return InvalidRecord<gathering::LandGatheringPoolEntry>(row, "sweet_spot");
    }
    gathering::LandGatheringPoolEntry entry{
        *poolId,
        *itemId,
        *itemName,
        static_cast<int>(*weight),
        *minQuantity,
        *maxQuantity,
        sweetSpot
    };
    if (!ReadQuestGate(row, entry))
    {
        return InvalidRecord<gathering::LandGatheringPoolEntry>(row, "required_quest_id");
    }
    return entry;
}

} // namespace land

namespace fish
{

template <typename Row>
[[nodiscard]] std::optional<fishing::FishingPool> MakePool(const Row& row)
{
    const auto id        = ReadUInt32(row, "id");
    const auto placeId   = ReadUInt32(row, "place_id");
    const auto type      = ReadLower(row, "gathering_type");
    const auto grade     = ReadUInt8(row, "grade");
    const auto waterType = ReadLower(row, "water_type");
    const auto label     = ReadString(row, "label");
    if (!id || *id == 0)
    {
        return InvalidRecord<fishing::FishingPool>(row, "id");
    }
    if (!placeId)
    {
        return InvalidRecord<fishing::FishingPool>(row, "place_id");
    }
    if (!type || (*type != "fishing" && *type != "spearfishing"))
    {
        return InvalidRecord<fishing::FishingPool>(row, "gathering_type");
    }
    if (!grade || *grade == 0)
    {
        return InvalidRecord<fishing::FishingPool>(row, "grade");
    }
    if (!waterType)
    {
        return InvalidRecord<fishing::FishingPool>(row, "water_type");
    }
    if (!label)
    {
        return InvalidRecord<fishing::FishingPool>(row, "label");
    }
    return fishing::FishingPool{ *id, *placeId, *type, *grade, *waterType, *label };
}

template <typename Row>
[[nodiscard]] std::optional<fishing::FishingPoolEntry> MakeEntry(const Row& row)
{
    const auto                 poolId     = ReadUInt32(row, "pool_id");
    const auto                 itemId     = ReadUInt32(row, "item_id");
    const auto                 weight     = ReadUInt32(row, "weight");
    const auto                 minDepth   = ReadUInt8(row, "min_depth");
    const auto                 maxDepth   = ReadUInt8(row, "max_depth");
    const auto                 difficulty = ReadUInt8(row, "difficulty");
    const auto                 minRank    = ReadUInt8(row, "min_rank");
    std::optional<std::int8_t> sweetSpot;
    if (!row.isNull("sweet_spot"))
    {
        sweetSpot = ReadInt8(row, "sweet_spot");
    }
    if (!poolId || *poolId == 0)
    {
        return InvalidRecord<fishing::FishingPoolEntry>(row, "pool_id");
    }
    if (!itemId || *itemId == 0)
    {
        return InvalidRecord<fishing::FishingPoolEntry>(row, "item_id");
    }
    if (!weight || *weight == 0 || *weight > static_cast<std::uint32_t>(std::numeric_limits<int>::max()))
    {
        return InvalidRecord<fishing::FishingPoolEntry>(row, "weight");
    }
    if (!minDepth)
    {
        return InvalidRecord<fishing::FishingPoolEntry>(row, "min_depth");
    }
    if (!maxDepth || *maxDepth > 10 || *minDepth > *maxDepth)
    {
        return InvalidRecord<fishing::FishingPoolEntry>(row, "max_depth");
    }
    if (!difficulty)
    {
        return InvalidRecord<fishing::FishingPoolEntry>(row, "difficulty");
    }
    if (!minRank || *minRank == 0)
    {
        return InvalidRecord<fishing::FishingPoolEntry>(row, "min_rank");
    }
    if (!row.isNull("sweet_spot") && (!sweetSpot || *sweetSpot < -5 || *sweetSpot > 5))
    {
        return InvalidRecord<fishing::FishingPoolEntry>(row, "sweet_spot");
    }
    fishing::FishingPoolEntry entry{
        *poolId,
        *itemId,
        static_cast<int>(*weight),
        *minDepth,
        *maxDepth,
        sweetSpot,
        *difficulty,
        *minRank
    };
    if (!ReadQuestGate(row, entry))
    {
        return InvalidRecord<fishing::FishingPoolEntry>(row, "required_quest_id");
    }
    return entry;
}

template <typename Row>
[[nodiscard]] std::optional<fishing::FishingArea> MakeArea(const Row& row)
{
    const auto id                 = ReadUInt32(row, "id");
    const auto zoneId             = ReadUInt32(row, "zone_id");
    const auto placeId            = ReadUInt32(row, "place_id");
    const auto placeName          = ReadString(row, "place_name");
    const auto region             = ReadUInt8(row, "region");
    const auto grade              = ReadUInt8(row, "grade");
    const auto anchorX            = ReadFloat(row, "anchor_x");
    const auto anchorZ            = ReadFloat(row, "anchor_z");
    const auto fishingPoolId      = ReadUInt32(row, "fishing_pool_id");
    const auto spearfishingPoolId = ReadUInt32(row, "spearfishing_pool_id");
    const auto waterType          = ReadLower(row, "water_type");
    if (!id || *id == 0)
    {
        return InvalidRecord<fishing::FishingArea>(row, "id");
    }
    if (!zoneId || *zoneId == 0)
    {
        return InvalidRecord<fishing::FishingArea>(row, "zone_id");
    }
    if (!placeId)
    {
        return InvalidRecord<fishing::FishingArea>(row, "place_id");
    }
    if (!placeName)
    {
        return InvalidRecord<fishing::FishingArea>(row, "place_name");
    }
    if (!region)
    {
        return InvalidRecord<fishing::FishingArea>(row, "region");
    }
    if (!grade || *grade == 0)
    {
        return InvalidRecord<fishing::FishingArea>(row, "grade");
    }
    if (!anchorX)
    {
        return InvalidRecord<fishing::FishingArea>(row, "anchor_x");
    }
    if (!anchorZ)
    {
        return InvalidRecord<fishing::FishingArea>(row, "anchor_z");
    }
    if (!fishingPoolId)
    {
        return InvalidRecord<fishing::FishingArea>(row, "fishing_pool_id");
    }
    if (!spearfishingPoolId)
    {
        return InvalidRecord<fishing::FishingArea>(row, "spearfishing_pool_id");
    }
    if (!waterType)
    {
        return InvalidRecord<fishing::FishingArea>(row, "water_type");
    }
    return fishing::FishingArea{
        *id,
        *zoneId,
        *placeId,
        *placeName,
        *region,
        *grade,
        *anchorX,
        *anchorZ,
        *fishingPoolId,
        *spearfishingPoolId,
        *waterType
    };
}

template <typename Row>
[[nodiscard]] std::optional<fishing::FishingBaitRule> MakeBaitRule(const Row& row)
{
    const auto itemId           = ReadUInt32(row, "item_id");
    const auto waterType        = ReadLower(row, "water_type");
    const auto poolId           = ReadUInt32(row, "pool_id");
    const auto biteBonus        = ReadDouble(row, "bite_bonus");
    const auto weightMultiplier = ReadDouble(row, "weight_multiplier");
    const auto lureLossChance   = ReadDouble(row, "lure_loss_chance");
    if (!itemId || *itemId == 0)
    {
        return InvalidRecord<fishing::FishingBaitRule>(row, "item_id");
    }
    if (!waterType)
    {
        return InvalidRecord<fishing::FishingBaitRule>(row, "water_type");
    }
    if (!poolId)
    {
        return InvalidRecord<fishing::FishingBaitRule>(row, "pool_id");
    }
    if (!biteBonus)
    {
        return InvalidRecord<fishing::FishingBaitRule>(row, "bite_bonus");
    }
    if (!weightMultiplier || *weightMultiplier <= 0.0)
    {
        return InvalidRecord<fishing::FishingBaitRule>(row, "weight_multiplier");
    }
    if (!lureLossChance || *lureLossChance < 0.0 || *lureLossChance > 1.0)
    {
        return InvalidRecord<fishing::FishingBaitRule>(row, "lure_loss_chance");
    }
    return fishing::FishingBaitRule{
        *itemId, *waterType, *poolId, *biteBonus, *weightMultiplier, *lureLossChance
    };
}

} // namespace fish

} // namespace bahamut::map::activity_records
