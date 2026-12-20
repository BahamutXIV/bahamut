#include "protocol/game/s2c/0x017a_synch_group_work_values.h"

#include "protocol/game/support/group_wire.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <cstring>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::CanWriteAt;
using support::MakeMapServerPacket;
using support::WriteUInt16At;
using support::WriteUInt32At;
using support::WriteUInt64At;
using support::WriteUInt8At;

namespace
{

// Stream capacity: xivl-captures:studies/group-combat-wire-contracts/README.md, Group work 0x017A.
inline constexpr std::size_t  kSynchGroupWorkValuesStreamCapacity   = 135;
inline constexpr std::size_t  kSynchGroupWorkValuesBodyOffset       = 0x09;
inline constexpr std::size_t  kSynchGroupWorkValuesPayloadSize      = kSynchGroupWorkValuesBodyOffset + kSynchGroupWorkValuesStreamCapacity;
inline constexpr std::uint8_t kSynchGroupWorkValuesTargetMarkerBase = 0x82;

[[nodiscard]] bool WriteBytesAt(
    std::vector<std::uint8_t>&    payload,
    std::size_t                   offset,
    std::span<const std::uint8_t> bytes)
{
    if (!CanWriteAt(payload, offset, bytes.size()))
    {
        return false;
    }

    for (std::size_t index = 0; index < bytes.size(); ++index)
    {
        payload[offset + index] = bytes[index];
    }

    return true;
}

[[nodiscard]] std::optional<std::size_t> GroupWorkValuePayloadSize(
    const GroupWorkValue& value)
{
    switch (value.kind)
    {
        case GroupWorkValueKind::Byte:
            return 1 + sizeof(std::uint32_t) + sizeof(std::uint8_t);
        case GroupWorkValueKind::UInt16:
            return 1 + sizeof(std::uint32_t) + sizeof(std::uint16_t);
        case GroupWorkValueKind::UInt32:
            return 1 + sizeof(std::uint32_t) + sizeof(std::uint32_t);
        case GroupWorkValueKind::UInt64:
            return 1 + sizeof(std::uint32_t) + sizeof(std::uint64_t);
        case GroupWorkValueKind::Buffer:
            if (value.buffer.size() > 0x5F)
            {
                return std::nullopt;
            }

            return 1 + sizeof(std::uint32_t) + value.buffer.size();
    }

    return std::nullopt;
}

[[nodiscard]] bool WriteGroupWorkValueAt(
    std::vector<std::uint8_t>& payload,
    std::size_t                offset,
    const GroupWorkValue&      value)
{
    std::optional<std::size_t> payloadSize = GroupWorkValuePayloadSize(value);
    if (!payloadSize.has_value() || !CanWriteAt(payload, offset, *payloadSize))
    {
        return false;
    }

    switch (value.kind)
    {
        case GroupWorkValueKind::Byte:
            return WriteUInt8At(payload, offset, 1) && WriteUInt32At(payload, offset + 0x01, value.propertyId) && WriteUInt8At(payload, offset + 0x05, static_cast<std::uint8_t>(value.integerValue));
        case GroupWorkValueKind::UInt16:
            return WriteUInt8At(payload, offset, 2) && WriteUInt32At(payload, offset + 0x01, value.propertyId) && WriteUInt16At(payload, offset + 0x05, static_cast<std::uint16_t>(value.integerValue));
        case GroupWorkValueKind::UInt32:
            return WriteUInt8At(payload, offset, 4) && WriteUInt32At(payload, offset + 0x01, value.propertyId) && WriteUInt32At(payload, offset + 0x05, static_cast<std::uint32_t>(value.integerValue));
        case GroupWorkValueKind::UInt64:
            return WriteUInt8At(payload, offset, 8) && WriteUInt32At(payload, offset + 0x01, value.propertyId) && WriteUInt64At(payload, offset + 0x05, value.integerValue);
        case GroupWorkValueKind::Buffer:
            return WriteUInt8At(
                       payload,
                       offset,
                       static_cast<std::uint8_t>(value.buffer.size())) &&
                   WriteUInt32At(payload, offset + 0x01, value.propertyId) && WriteBytesAt(payload, offset + 0x05, std::span<const std::uint8_t>(value.buffer.data(), value.buffer.size()));
    }

    return false;
}

} // namespace

GroupWorkValue MakeGroupWorkByte(std::uint32_t propertyId, std::uint8_t value)
{
    return GroupWorkValue{ propertyId, GroupWorkValueKind::Byte, value, {} };
}

GroupWorkValue MakeGroupWorkUInt16(std::uint32_t propertyId, std::uint16_t value)
{
    return GroupWorkValue{ propertyId, GroupWorkValueKind::UInt16, value, {} };
}

GroupWorkValue MakeGroupWorkUInt32(std::uint32_t propertyId, std::uint32_t value)
{
    return GroupWorkValue{ propertyId, GroupWorkValueKind::UInt32, value, {} };
}

GroupWorkValue MakeGroupWorkUInt64(std::uint32_t propertyId, std::uint64_t value)
{
    return GroupWorkValue{ propertyId, GroupWorkValueKind::UInt64, value, {} };
}

std::optional<SubPacket> BuildSynchGroupWorkValuesPacket(
    std::uint32_t                   playerActorId,
    std::uint64_t                   groupId,
    std::string_view                targetName,
    std::span<const GroupWorkValue> values,
    bool                            isMore,
    std::uint32_t                   timestamp)
{
    std::vector<std::uint8_t> payload(kSynchGroupWorkValuesPayloadSize, 0);
    if (!WriteUInt64At(payload, support::kSynchGroupWorkValuesGroupIdOffset, groupId))
    {
        return std::nullopt;
    }

    std::size_t cursor = kSynchGroupWorkValuesBodyOffset;
    for (const GroupWorkValue& value : values)
    {
        std::optional<std::size_t> valueSize = GroupWorkValuePayloadSize(value);
        if (!valueSize.has_value() || cursor > payload.size() || *valueSize > payload.size() - cursor || !WriteGroupWorkValueAt(payload, cursor, value))
        {
            return std::nullopt;
        }

        cursor += *valueSize;
    }

    // A stream that ends without a target marker leaves its properties under
    // the client's reserved /__continue key; the next packet's final target
    // collects them. A 0x60-0x81 tag is a buffer of (tag - 0x60) bytes, not a
    // continuation flag.
    if (!isMore)
    {
        const std::uint8_t markerBase = kSynchGroupWorkValuesTargetMarkerBase;
        if (targetName.size() > 0xFF - markerBase || cursor > payload.size() || 1 + targetName.size() > payload.size() - cursor)
        {
            return std::nullopt;
        }

        if (!WriteUInt8At(
                payload,
                cursor,
                static_cast<std::uint8_t>(markerBase + targetName.size())))
        {
            return std::nullopt;
        }
        ++cursor;

        std::vector<std::uint8_t> targetBytes(targetName.begin(), targetName.end());
        if (!WriteBytesAt(
                payload,
                cursor,
                std::span<const std::uint8_t>(targetBytes.data(), targetBytes.size())))
        {
            return std::nullopt;
        }

        cursor += targetBytes.size();
    }

    const std::size_t runningByteTotal = cursor - kSynchGroupWorkValuesBodyOffset;
    if (runningByteTotal > 0xFF || !WriteUInt8At(
                                       payload,
                                       support::kSynchGroupWorkValuesLengthOffset,
                                       static_cast<std::uint8_t>(runningByteTotal)))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::SynchGroupWorkValues,
        playerActorId,
        payload,
        timestamp);
}

std::optional<std::vector<SubPacket>> BuildSynchGroupWorkValuesPackets(
    std::uint32_t                   playerActorId,
    std::uint64_t                   groupId,
    std::string_view                targetName,
    std::span<const GroupWorkValue> values,
    std::uint32_t                   timestamp)
{
    const std::size_t capacity = kSynchGroupWorkValuesStreamCapacity;
    const std::size_t marker   = 1 + targetName.size();
    if (marker > capacity)
    {
        return std::nullopt;
    }

    std::vector<SubPacket> packets;
    std::size_t            first = 0;
    while (true)
    {
        std::size_t used = 0;
        std::size_t last = first;
        while (last < values.size())
        {
            const std::optional<std::size_t> size = GroupWorkValuePayloadSize(values[last]);
            if (!size.has_value() || *size > capacity - marker)
            {
                return std::nullopt;
            }
            if (*size > capacity - used)
            {
                break;
            }
            used += *size;
            ++last;
        }

        // Only the final packet needs marker space. Keep its last property
        // with the marker when the complete property stream fills this packet.
        if (last == values.size() && used > capacity - marker)
        {
            --last;
        }

        const bool               isMore = last < values.size();
        std::optional<SubPacket> packet = BuildSynchGroupWorkValuesPacket(
            playerActorId,
            groupId,
            targetName,
            values.subspan(first, last - first),
            isMore,
            timestamp);
        if (!packet.has_value())
        {
            return std::nullopt;
        }
        packets.push_back(std::move(*packet));
        if (!isMore)
        {
            return packets;
        }
        first = last;
    }
}

} // namespace bahamut::protocol::map
