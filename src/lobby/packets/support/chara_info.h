#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace bahamut::protocol::lobby
{

inline constexpr std::size_t kCharaInfoNewCharMinimumDecodedSize = 0x49;
inline constexpr std::size_t kCharaInfoCharacterListBufferSize   = 0x100;

struct CharaInfoAppearance
{
    std::uint8_t  size                 = 0;
    std::uint8_t  voice                = 0;
    std::uint16_t skinColor            = 0;
    std::uint16_t hairStyle            = 0;
    std::uint16_t hairColor            = 0;
    std::uint16_t hairHighlightColor   = 0;
    std::uint16_t hairVariation        = 0;
    std::uint16_t eyeColor             = 0;
    std::uint8_t  characteristicsColor = 0;
    std::uint8_t  faceType             = 0;
    std::uint8_t  faceEyebrows         = 0;
    std::uint8_t  faceEyeShape         = 0;
    std::uint8_t  faceIrisSize         = 0;
    std::uint8_t  faceNose             = 0;
    std::uint8_t  faceMouth            = 0;
    std::uint8_t  faceFeatures         = 0;
    std::uint8_t  characteristics      = 0;
    std::uint8_t  ears                 = 0;
    std::uint32_t mainHand             = 0;
    std::uint32_t offHand              = 0;
    std::uint32_t head                 = 0;
    std::uint32_t body                 = 0;
    std::uint32_t legs                 = 0;
    std::uint32_t hands                = 0;
    std::uint32_t feet                 = 0;
    std::uint32_t waist                = 0;
    std::uint32_t neck                 = 0;
    std::uint32_t rightEar             = 0;
    std::uint32_t leftEar              = 0;
    std::uint32_t rightIndex           = 0;
    std::uint32_t leftIndex            = 0;
    std::uint32_t rightFinger          = 0;
    std::uint32_t leftFinger           = 0;
};

struct CharaInfo
{
    CharaInfoAppearance appearance;
    std::uint32_t       guardian     = 0;
    std::uint32_t       birthMonth   = 0;
    std::uint32_t       birthDay     = 0;
    std::uint32_t       currentClass = 0;
    std::uint32_t       currentJob   = 0;
    std::uint32_t       initialTown  = 0;
    std::uint32_t       tribe        = 0;
    std::uint16_t       zoneId       = 0;
    float               x            = 0.000F;
    float               y            = 0.000F;
    float               z            = 0.000F;
    float               rot          = 0.000F;
    std::uint32_t       currentLevel = 1;
    std::uint32_t       weapon1      = 0;
    std::uint32_t       weapon2      = 0;
    std::uint32_t       head         = 0;
    std::uint32_t       body         = 0;
    std::uint32_t       hands        = 0;
    std::uint32_t       legs         = 0;
    std::uint32_t       feet         = 0;
    std::uint32_t       belt         = 0;
};

struct CharaInfoParseResult
{
    std::optional<CharaInfo> charaInfo;
    PacketParseError         error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] CharaInfoParseResult ParseCharaInfoFromNewCharRequest(
    std::string_view encoded);

[[nodiscard]] std::optional<std::string> BuildCharaInfoForCharaList(
    std::string_view characterName,
    const CharaInfo& charaInfo,
    std::string_view location1 = "prv0Inn01",
    std::string_view location2 = "defaultTerritory");

[[nodiscard]] std::uint32_t GetTribeModel(std::uint8_t tribe);

} // namespace bahamut::protocol::lobby
