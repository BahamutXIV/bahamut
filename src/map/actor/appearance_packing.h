#pragma once

#include "character_state.h"

#include <cstdint>

namespace bahamut::db
{

class ResultSet;

} // namespace bahamut::db

namespace bahamut::map
{

[[nodiscard]] constexpr std::uint32_t MaskBits(std::uint32_t value, std::uint8_t bitCount)
{
    if (bitCount >= 32)
    {
        return value;
    }

    return value & ((1U << bitCount) - 1U);
}

[[nodiscard]] inline std::uint32_t PackColorInfo(
    std::uint16_t skinColor,
    std::uint16_t hairColor,
    std::uint16_t eyeColor)
{
    // Mask each 10-bit field before shifting so overflow cannot corrupt its neighbor.
    return MaskBits(skinColor, 10) | (MaskBits(hairColor, 10) << 10) | (MaskBits(eyeColor, 10) << 20);
}

[[nodiscard]] inline std::uint32_t PackFaceInfo(
    std::uint8_t characteristics,
    std::uint8_t characteristicsColor,
    std::uint8_t faceType,
    std::uint8_t ears,
    std::uint8_t faceMouth,
    std::uint8_t faceFeatures,
    std::uint8_t faceNose,
    std::uint8_t faceEyeShape,
    std::uint8_t faceIrisSize,
    std::uint8_t faceEyebrows)
{
    return MaskBits(characteristics, 5) | (MaskBits(characteristicsColor, 3) << 5) | (MaskBits(faceType, 6) << 8) | (MaskBits(ears, 2) << 14) | (MaskBits(faceMouth, 2) << 16) | (MaskBits(faceFeatures, 2) << 18) | (MaskBits(faceNose, 3) << 20) | (MaskBits(faceEyeShape, 3) << 23) | (MaskBits(faceIrisSize, 1) << 26) | (MaskBits(faceEyebrows, 3) << 27);
}

[[nodiscard]] inline std::uint32_t PackHighlightHair(
    std::uint16_t hairHighlightColor,
    std::uint16_t hairVariation,
    std::uint16_t hairStyle)
{
    // Wire layout is highlight(5), variation(5), then style.
    return MaskBits(hairHighlightColor, 5) | (MaskBits(hairVariation, 5) << 5) | (MaskBits(hairStyle, 22) << 10);
}

struct ActorAppearanceColumns
{
    std::uint32_t base                 = 0;
    std::uint32_t size                 = 0;
    std::uint32_t hairStyle            = 0;
    std::uint32_t hairHighlightColor   = 0;
    std::uint32_t hairVariation        = 0;
    std::uint32_t faceType             = 0;
    std::uint32_t characteristics      = 0;
    std::uint32_t characteristicsColor = 0;
    std::uint32_t faceEyebrows         = 0;
    std::uint32_t faceIrisSize         = 0;
    std::uint32_t faceEyeShape         = 0;
    std::uint32_t faceNose             = 0;
    std::uint32_t faceFeatures         = 0;
    std::uint32_t faceMouth            = 0;
    std::uint32_t ears                 = 0;
    std::uint32_t hairColor            = 0;
    std::uint32_t skinColor            = 0;
    std::uint32_t eyeColor             = 0;
    std::uint32_t voice                = 0;
    std::uint32_t mainHand             = 0;
    std::uint32_t offHand              = 0;
    std::uint32_t spMainHand           = 0;
    std::uint32_t spOffHand            = 0;
    std::uint32_t throwing             = 0;
    std::uint32_t pack                 = 0;
    std::uint32_t pouch                = 0;
    std::uint32_t head                 = 0;
    std::uint32_t body                 = 0;
    std::uint32_t legs                 = 0;
    std::uint32_t hands                = 0;
    std::uint32_t feet                 = 0;
    std::uint32_t waist                = 0;
    std::uint32_t neck                 = 0;
    std::uint32_t leftEar              = 0;
    std::uint32_t rightEar             = 0;
    std::uint32_t leftIndex            = 0;
    std::uint32_t rightIndex           = 0;
    std::uint32_t leftFinger           = 0;
    std::uint32_t rightFinger          = 0;
};

[[nodiscard]] CharacterAppearance MakeActorAppearance(const ActorAppearanceColumns& columns);

// Reads the appearance columns of an actor_class_graphic row; a NULL cell reads as 0.
[[nodiscard]] ActorAppearanceColumns ReadActorAppearanceColumns(const db::ResultSet& rset);

} // namespace bahamut::map
