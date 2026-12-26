#pragma once

#include "protocol/sub_packet.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace bahamut::protocol::map
{

inline constexpr std::string_view kCharaExperienceParameterName   = "charaWork/exp";
inline constexpr std::string_view kCharaBattleParameterName       = "charaWork/battleParameter";
inline constexpr std::string_view kCharaSkillLevelPropertyName    = "charaWork.battleSave.skillLevel";
inline constexpr std::string_view kCharaSkillLevelCapPropertyName = "charaWork.battleSave.skillLevelCap";
inline constexpr std::string_view kGuildleveInfoTarget            = "guildleveWork/infoVariable";
inline constexpr std::string_view kGuildleveMarkerTarget          = "guildleveWork/marker";
inline constexpr std::string_view kGuildleveSignalTarget          = "guildleveWork/signal";
inline constexpr std::string_view kGuildleveStartTarget           = "guildleveWork/start";

// Bitfield work-sync replies. The property names hash to the retail property
// table's ids (playerWork.questScenarioComplete -> 0xB2A3A7CB,
// work.event_achieve_aetheryte -> 0x759AAC1A) and the targets are that table's
// group names.
inline constexpr std::string_view kCompletedQuestBitfieldPropertyName    = "playerWork.questScenarioComplete";
inline constexpr std::string_view kCompletedQuestBitfieldTarget          = "playerWork/questCompleteS";
inline constexpr std::string_view kAchievedAetheryteBitfieldPropertyName = "work.event_achieve_aetheryte";
inline constexpr std::string_view kAchievedAetheryteBitfieldTarget       = "work/achieveAetheryte";

inline constexpr std::array<std::uint32_t, 4> kGuildleveAimNumProperties = {
    0x35BFF43E,
    0x5A0A8ADC,
    0x3C9858B4,
    0x80889AEC
};
inline constexpr std::array<std::uint32_t, 4> kGuildleveAimNumNowProperties = {
    0x586B94F7,
    0x4F1C2DE0,
    0xFDCE1AF4,
    0x3CC5B743
};
inline constexpr std::array<std::uint32_t, 4> kGuildleveUiStateProperties = {
    0x5E86025A,
    0x5BBBC40B,
    0x50F4B3EE,
    0xB3507930
};
inline constexpr std::array<std::array<std::uint32_t, 3>, 3> kGuildleveMarkerProperties  = { { { 0x1467992E, 0xD04A9224, 0x5AEC8736 },
                                                                                               { 0xCE187DFB, 0x4503C8C3, 0xDF624D49 },
                                                                                               { 0x55FE7021, 0x6081E88A, 0x1B3205E3 } } };
inline constexpr std::uint32_t                               kGuildleveSignalProperty    = 0xAFEDF257;
inline constexpr std::uint32_t                               kGuildleveStartTimeProperty = 0xD2C67973;

// The captured 168-byte subpacket includes both 16-byte headers.
// xivl-captures:derived/payload_samples.json, s2c "0x0137".
// xivl-opcodes:docs/catalog-reference.md, Entry fields (payloadLengths).
inline constexpr std::size_t kSetActorPropertyPayloadSize = 0x88;

// Buffer paging is per array, not per property: retail pages every
// continuation chunk 0x01 and every closing chunk 0x03, and the property id
// alone says which array is being filled.
inline constexpr std::uint8_t kSetActorPropertyPageArrayMore = 0x01;
inline constexpr std::uint8_t kSetActorPropertyPageFinal     = 0x03;

enum class SetActorPropertyValueKind
{
    Byte,
    UInt16,
    UInt32,
    Float32,
    String
};

struct SetActorPropertyValue
{
    std::uint32_t             propertyId   = 0;
    SetActorPropertyValueKind kind         = SetActorPropertyValueKind::Byte;
    std::uint32_t             integerValue = 0;
    float                     floatValue   = 0.0F;
    std::string               stringValue  = {};
};

[[nodiscard]] SetActorPropertyValue MakeSetActorPropertyByte(
    std::uint32_t propertyId,
    std::uint8_t  value);

[[nodiscard]] SetActorPropertyValue MakeSetActorPropertyUInt16(
    std::uint32_t propertyId,
    std::uint16_t value);

[[nodiscard]] SetActorPropertyValue MakeSetActorPropertyUInt32(
    std::uint32_t propertyId,
    std::uint32_t value);

[[nodiscard]] SetActorPropertyValue MakeSetActorPropertyFloat32(
    std::uint32_t propertyId,
    float         value);

[[nodiscard]] SetActorPropertyValue MakeSetActorPropertyString(
    std::uint32_t    propertyId,
    std::string_view value);

[[nodiscard]] std::optional<SubPacket> BuildSetActorPropertyValuesPacket(
    std::uint32_t                          sourceActorId,
    std::string_view                       targetName,
    std::span<const SetActorPropertyValue> values,
    bool                                   isMore      = false,
    bool                                   isArrayMode = false,
    std::uint32_t                          timestamp   = 0);

// Values that one trailing target closes.
struct SetActorPropertyGroup
{
    std::string_view                       targetName;
    std::span<const SetActorPropertyValue> values;
};

// Packs several closed groups into one property stream, in order.
[[nodiscard]] std::optional<SubPacket> BuildSetActorPropertyGroupsPacket(
    std::uint32_t                          sourceActorId,
    std::span<const SetActorPropertyGroup> groups,
    std::uint32_t                          timestamp = 0);

// True for a SetActorProperty values packet whose last target has this name.
[[nodiscard]] bool IsSetActorPropertyTarget(const SubPacket& packet, std::string_view targetName);

[[nodiscard]] std::optional<SubPacket> BuildSetActorPropertyBufferPacket(
    std::uint32_t                 sourceActorId,
    std::string_view              targetName,
    std::uint32_t                 propertyId,
    std::span<const std::uint8_t> buffer,
    std::uint8_t                  page,
    bool                          isArrayMode = true,
    std::uint32_t                 timestamp   = 0);

// Largest slice, in bytes, that the bitfield admission guard accepts against the
// 0x7D running-byte budget once the bitfield target block is paid for. Callers clamp
// their window to it rather than failing the reply.
[[nodiscard]] std::size_t MaxSetActorPropertyBitfieldPayload(std::string_view targetName);

[[nodiscard]] std::optional<SubPacket> BuildSetActorPropertyBitfieldPacket(
    std::uint32_t                 sourceActorId,
    std::string_view              targetName,
    std::uint32_t                 propertyId,
    std::span<const std::uint8_t> slice,
    std::uint8_t                  page,
    std::uint16_t                 bitFrom,
    std::uint16_t                 bitTo,
    std::uint32_t                 timestamp = 0);

} // namespace bahamut::protocol::map
