#include "protocol/game/s2c/0x01a3_set_cutscene_book.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <algorithm>
#include <vector>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;

namespace
{

// xivl-decomp:docs/event/cutscene-replay-state.md, Packed keys: byte 9, LSB first.
inline constexpr std::size_t kSetCutsceneBookFlagsOffset = 0x09;

[[nodiscard]] std::uint16_t AsUInt16(std::int16_t value)
{
    return static_cast<std::uint16_t>(value);
}

void WriteCutsceneFlags(
    std::vector<std::uint8_t>& payload,
    std::span<const bool>      cutsceneFlags)
{
    const std::size_t flagCount = std::min(cutsceneFlags.size(), kSetCutsceneBookFlagCount);
    for (std::size_t index = 0; index < flagCount; ++index)
    {
        if (!cutsceneFlags[index])
        {
            continue;
        }

        const std::size_t  byteOffset = kSetCutsceneBookFlagsOffset + (index / 8);
        const std::uint8_t bitOffset  = static_cast<std::uint8_t>(index % 8);
        payload[byteOffset]           = static_cast<std::uint8_t>(payload[byteOffset] | (1U << bitOffset));
    }
}

} // namespace

std::optional<SubPacket> BuildSetCutsceneBookPacket(
    std::uint32_t         sourceActorId,
    std::span<const bool> cutsceneFlags,
    std::string_view      companionNpcName,
    std::int16_t          companionSkin,
    std::uint8_t          companionPersonality,
    std::uint8_t          companionCoordinate,
    std::uint32_t         timestamp)
{
    std::vector<std::uint8_t> payload(kSetCutsceneBookPayloadSize, 0);
    // Dword +0 and byte +8 unlock special entries; their completion is unestablished.
    ByteWriter header(4);
    if (!header.WriteUInt16(AsUInt16(companionSkin)) || !header.WriteUInt8(companionPersonality) || !header.WriteUInt8(companionCoordinate))
    {
        return std::nullopt;
    }

    std::copy(
        header.Bytes().begin(),
        header.Bytes().end(),
        payload.begin() + 4);
    WriteCutsceneFlags(payload, cutsceneFlags);
    support::WriteAsciiLimitedAtUnchecked(
        payload,
        kSetCutsceneBookNpcNameOffset,
        kSetCutsceneBookNpcNameLimit,
        companionNpcName);

    return MakeMapServerPacket(
        MapServerOpcode::SetCutsceneBook,
        sourceActorId,
        payload,
        timestamp);
}

} // namespace bahamut::protocol::map
