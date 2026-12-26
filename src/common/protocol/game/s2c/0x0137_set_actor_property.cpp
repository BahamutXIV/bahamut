#include "protocol/game/s2c/0x0137_set_actor_property.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/opcodes.h"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <limits>
#include <span>
#include <vector>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;

namespace
{

inline constexpr std::size_t  kSetActorPropertyMaxRunningBytes        = 0x7D;
inline constexpr std::uint8_t kSetActorPropertyArrayTargetMarkerBase  = 0xA4;
inline constexpr std::uint8_t kSetActorPropertySingleTargetMarkerBase = 0x82;
inline constexpr std::uint8_t kSetActorPropertyMoreTargetMarkerBase   = 0x60;

// A bitfield reply pays 6 bytes ahead of the slice (length byte, u32 property
// id, page byte) and 6 more behind it (target marker, 0x09, u16 from, u16 to)
// on top of the target name, all charged to the running-byte budget.
inline constexpr std::size_t kSetActorPropertyBitfieldOverhead = 12;

// The admission guard counts one byte more than is written, so it is a byte
// tighter than the bytes actually written [DESIGN]. The clamp follows the guard.
inline constexpr std::size_t  kSetActorPropertyBitfieldGuardOverhead = 13;
inline constexpr std::uint8_t kSetActorPropertyBitfieldMarkerBias    = 5;
inline constexpr std::uint8_t kSetActorPropertyBitfieldMarker        = 0x09;

void WriteUInt32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value)
{
    bytes[offset]     = static_cast<std::uint8_t>(value & 0xFF);
    bytes[offset + 1] = static_cast<std::uint8_t>((value >> 8) & 0xFF);
    bytes[offset + 2] = static_cast<std::uint8_t>((value >> 16) & 0xFF);
    bytes[offset + 3] = static_cast<std::uint8_t>((value >> 24) & 0xFF);
}

void WriteUInt16(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint16_t value)
{
    bytes[offset]     = static_cast<std::uint8_t>(value & 0xFF);
    bytes[offset + 1] = static_cast<std::uint8_t>((value >> 8) & 0xFF);
}

[[nodiscard]] std::size_t ValuePayloadSize(const SetActorPropertyValue& value)
{
    switch (value.kind)
    {
        case SetActorPropertyValueKind::Byte:
            return 1;
        case SetActorPropertyValueKind::UInt16:
            return sizeof(std::uint16_t);
        case SetActorPropertyValueKind::UInt32:
        case SetActorPropertyValueKind::Float32:
            return sizeof(std::uint32_t);
        case SetActorPropertyValueKind::String:
            return value.stringValue.size() + 1U;
    }

    return 0;
}

[[nodiscard]] std::optional<std::uint8_t> BuildTargetMarker(
    std::string_view targetName,
    bool             isMore,
    bool             isArrayMode)
{
    const std::uint8_t markerBase = isArrayMode
                                        ? kSetActorPropertyArrayTargetMarkerBase
                                        : (isMore ? kSetActorPropertyMoreTargetMarkerBase : kSetActorPropertySingleTargetMarkerBase);
    if (targetName.size() > std::numeric_limits<std::uint8_t>::max() - markerBase)
    {
        return std::nullopt;
    }

    return static_cast<std::uint8_t>(markerBase + targetName.size());
}

[[nodiscard]] bool WriteTarget(
    std::vector<std::uint8_t>& payload,
    std::size_t&               offset,
    std::string_view           targetName,
    bool                       isMore,
    bool                       isArrayMode)
{
    std::optional<std::uint8_t> marker = BuildTargetMarker(targetName, isMore, isArrayMode);
    if (!marker.has_value())
    {
        return false;
    }

    payload[offset++] = *marker;
    for (char value : targetName)
    {
        payload[offset++] = static_cast<std::uint8_t>(value);
    }

    return true;
}

[[nodiscard]] bool WriteSetActorPropertyValue(
    std::vector<std::uint8_t>&   payload,
    std::size_t&                 offset,
    const SetActorPropertyValue& value)
{
    const std::size_t valueSize = ValuePayloadSize(value);
    if (valueSize > std::numeric_limits<std::uint8_t>::max())
    {
        return false;
    }

    payload[offset++] = static_cast<std::uint8_t>(valueSize);
    WriteUInt32(payload, offset, value.propertyId);
    offset += sizeof(std::uint32_t);

    switch (value.kind)
    {
        case SetActorPropertyValueKind::Byte:
            payload[offset++] = static_cast<std::uint8_t>(value.integerValue & 0xFF);
            return true;
        case SetActorPropertyValueKind::UInt16:
            WriteUInt16(payload, offset, static_cast<std::uint16_t>(value.integerValue & 0xFFFF));
            offset += sizeof(std::uint16_t);
            return true;
        case SetActorPropertyValueKind::UInt32:
            WriteUInt32(payload, offset, value.integerValue);
            offset += sizeof(std::uint32_t);
            return true;
        case SetActorPropertyValueKind::Float32:
            WriteUInt32(payload, offset, std::bit_cast<std::uint32_t>(value.floatValue));
            offset += sizeof(std::uint32_t);
            return true;
        case SetActorPropertyValueKind::String:
            for (const char byte : value.stringValue)
            {
                payload[offset++] = static_cast<std::uint8_t>(byte);
            }
            payload[offset++] = 0U;
            return true;
    }

    return false;
}

[[nodiscard]] std::optional<SubPacket> buildPropertyGroupsPacket(
    std::uint32_t                          sourceActorId,
    std::span<const SetActorPropertyGroup> groups,
    bool                                   isMore,
    bool                                   isArrayMode,
    std::uint32_t                          timestamp)
{
    std::size_t runningByteTotal = 0;
    for (const SetActorPropertyGroup& group : groups)
    {
        runningByteTotal += 1 + group.targetName.size();
        for (const SetActorPropertyValue& value : group.values)
        {
            runningByteTotal += 1 + sizeof(std::uint32_t) + ValuePayloadSize(value);
        }
    }

    if (groups.empty() || runningByteTotal > kSetActorPropertyMaxRunningBytes)
    {
        return std::nullopt;
    }

    std::vector<std::uint8_t> payload(kSetActorPropertyPayloadSize, 0);
    payload[0] = static_cast<std::uint8_t>(runningByteTotal);

    std::size_t offset = 1;
    for (const SetActorPropertyGroup& group : groups)
    {
        for (const SetActorPropertyValue& value : group.values)
        {
            if (!WriteSetActorPropertyValue(payload, offset, value))
            {
                return std::nullopt;
            }
        }

        if (!WriteTarget(payload, offset, group.targetName, isMore, isArrayMode))
        {
            return std::nullopt;
        }
    }

    return MakeMapServerPacket(MapServerOpcode::SetActorProperty,
                               sourceActorId,
                               payload,
                               timestamp);
}

} // namespace

SetActorPropertyValue MakeSetActorPropertyByte(std::uint32_t propertyId, std::uint8_t value)
{
    return { propertyId, SetActorPropertyValueKind::Byte, value, 0.0F };
}

SetActorPropertyValue MakeSetActorPropertyUInt16(std::uint32_t propertyId, std::uint16_t value)
{
    return { propertyId, SetActorPropertyValueKind::UInt16, value, 0.0F };
}

SetActorPropertyValue MakeSetActorPropertyUInt32(std::uint32_t propertyId, std::uint32_t value)
{
    return { propertyId, SetActorPropertyValueKind::UInt32, value, 0.0F };
}

SetActorPropertyValue MakeSetActorPropertyFloat32(std::uint32_t propertyId, float value)
{
    return { propertyId, SetActorPropertyValueKind::Float32, 0, value };
}

SetActorPropertyValue MakeSetActorPropertyString(std::uint32_t propertyId, std::string_view value)
{
    // This encoder uses NUL framing; no source establishes it.
    // xivl-decomp:docs/net/confirm-work-publication.md leaves string framing unobserved.
    SetActorPropertyValue result;
    result.propertyId  = propertyId;
    result.kind        = SetActorPropertyValueKind::String;
    result.stringValue = value;
    return result;
}

std::optional<SubPacket> BuildSetActorPropertyValuesPacket(
    std::uint32_t                          sourceActorId,
    std::string_view                       targetName,
    std::span<const SetActorPropertyValue> values,
    bool                                   isMore,
    bool                                   isArrayMode,
    std::uint32_t                          timestamp)
{
    const SetActorPropertyGroup group{ targetName, values };
    return buildPropertyGroupsPacket(sourceActorId, { &group, 1 }, isMore, isArrayMode, timestamp);
}

std::optional<SubPacket> BuildSetActorPropertyGroupsPacket(
    std::uint32_t                          sourceActorId,
    std::span<const SetActorPropertyGroup> groups,
    std::uint32_t                          timestamp)
{
    return buildPropertyGroupsPacket(sourceActorId, groups, false, false, timestamp);
}

bool IsSetActorPropertyTarget(const SubPacket& packet, const std::string_view targetName)
{
    if (packet.GameOpcode() != static_cast<std::uint16_t>(MapServerOpcode::SetActorProperty) || packet.payload.empty())
    {
        return false;
    }
    // The leading count ends on the last byte of the target name.
    const std::size_t end    = packet.payload[0];
    const auto        marker = BuildTargetMarker(targetName, false, false);
    if (!marker.has_value() || end <= targetName.size() || end >= packet.payload.size() || packet.payload[end - targetName.size()] != *marker)
    {
        return false;
    }
    return std::equal(targetName.begin(), targetName.end(), packet.payload.begin() + static_cast<std::ptrdiff_t>(end - targetName.size() + 1));
}

std::optional<SubPacket> BuildSetActorPropertyBufferPacket(
    std::uint32_t                 sourceActorId,
    std::string_view              targetName,
    std::uint32_t                 propertyId,
    std::span<const std::uint8_t> buffer,
    std::uint8_t                  page,
    bool                          isArrayMode,
    std::uint32_t                 timestamp)
{
    if (buffer.size() + 1 > std::numeric_limits<std::uint8_t>::max())
    {
        return std::nullopt;
    }

    std::optional<std::uint8_t> targetMarker = BuildTargetMarker(targetName, false, isArrayMode);
    if (!targetMarker.has_value())
    {
        return std::nullopt;
    }

    const std::size_t runningByteTotal = 6 + buffer.size() + 1 + targetName.size();
    if (runningByteTotal > kSetActorPropertyMaxRunningBytes)
    {
        return std::nullopt;
    }

    std::vector<std::uint8_t> payload(kSetActorPropertyPayloadSize, 0);
    payload[0] = static_cast<std::uint8_t>(runningByteTotal);

    std::size_t offset = 1;
    payload[offset++]  = static_cast<std::uint8_t>(buffer.size() + 1);
    WriteUInt32(payload, offset, propertyId);
    offset += sizeof(std::uint32_t);

    std::copy(buffer.begin(), buffer.end(), payload.begin() + static_cast<std::ptrdiff_t>(offset));
    offset += buffer.size();

    payload[offset++] = page;
    payload[offset++] = *targetMarker;

    for (char value : targetName)
    {
        payload[offset++] = static_cast<std::uint8_t>(value);
    }

    return MakeMapServerPacket(MapServerOpcode::SetActorProperty,
                               sourceActorId,
                               payload,
                               timestamp);
}

std::size_t MaxSetActorPropertyBitfieldPayload(std::string_view targetName)
{
    const std::size_t overhead = kSetActorPropertyBitfieldGuardOverhead + targetName.size();
    if (overhead >= kSetActorPropertyMaxRunningBytes)
    {
        return 0;
    }

    return kSetActorPropertyMaxRunningBytes - overhead;
}

std::optional<SubPacket> BuildSetActorPropertyBitfieldPacket(
    std::uint32_t                 sourceActorId,
    std::string_view              targetName,
    std::uint32_t                 propertyId,
    std::span<const std::uint8_t> slice,
    std::uint8_t                  page,
    std::uint16_t                 bitFrom,
    std::uint16_t                 bitTo,
    std::uint32_t                 timestamp)
{
    if (slice.empty() || slice.size() > MaxSetActorPropertyBitfieldPayload(targetName))
    {
        return std::nullopt;
    }

    // The bitfield marker carries the window block's 5 extra bytes on top of the
    // single-target base.
    const std::size_t markerValue =
        static_cast<std::size_t>(kSetActorPropertySingleTargetMarkerBase) + kSetActorPropertyBitfieldMarkerBias + targetName.size();
    if (markerValue > std::numeric_limits<std::uint8_t>::max())
    {
        return std::nullopt;
    }

    const std::size_t runningByteTotal =
        kSetActorPropertyBitfieldOverhead + slice.size() + targetName.size();

    std::vector<std::uint8_t> payload(kSetActorPropertyPayloadSize, 0);
    payload[0] = static_cast<std::uint8_t>(runningByteTotal);

    std::size_t offset = 1;
    // The client reads the slice and its trailing page byte as one blob, so the
    // length byte counts the page byte too.
    payload[offset++] = static_cast<std::uint8_t>(slice.size() + 1);
    WriteUInt32(payload, offset, propertyId);
    offset += sizeof(std::uint32_t);

    std::copy(slice.begin(), slice.end(), payload.begin() + static_cast<std::ptrdiff_t>(offset));
    offset += slice.size();

    payload[offset++] = page;
    payload[offset++] = static_cast<std::uint8_t>(markerValue);
    payload[offset++] = kSetActorPropertyBitfieldMarker;
    WriteUInt16(payload, offset, bitFrom);
    offset += sizeof(std::uint16_t);
    WriteUInt16(payload, offset, bitTo);
    offset += sizeof(std::uint16_t);

    for (char value : targetName)
    {
        payload[offset++] = static_cast<std::uint8_t>(value);
    }

    return MakeMapServerPacket(MapServerOpcode::SetActorProperty,
                               sourceActorId,
                               payload,
                               timestamp);
}

} // namespace bahamut::protocol::map
