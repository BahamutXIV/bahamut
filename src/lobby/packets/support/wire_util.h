#pragma once

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace bahamut::protocol::lobby
{

inline constexpr std::uint32_t kLobbyActorId = 0xE0006868;

bool IsAscii(std::string_view value);

bool WritePaddedAscii(ByteWriter& writer, std::string_view value, std::size_t size);

bool WriteSevenBitEncodedUInt32(ByteWriter& writer, std::uint32_t value);

bool WriteLengthPrefixedBytes(ByteWriter& writer, std::span<const std::uint8_t> bytes);

// Mirrors WriteSevenBitEncodedUInt32 above for the client-side CharacterList
// appearance-data length prefix.
std::optional<std::uint32_t> ReadSevenBitEncodedUInt32(ByteReader& reader);

bool PadPayload(ByteWriter& writer);

bool WriteListHeader(ByteWriter& writer, std::uint64_t sequence, std::uint8_t listTracker, std::uint32_t count);

// The list tracker is the lobby's one-byte paging cursor for a
// multi-packet list: the high bits carry 2 * (entries emitted in prior
// packets) - maxPerPacket * 2 * packetCount for fixed-size chunks - and
// bit 0 is set on the final page so the client knows the list is
// complete. Because it is a single byte, a list long enough to push the
// cursor past 0xFF (roughly 128+ entries) cannot be encoded; report that
// as a build failure rather than silently wrapping and corrupting the
// client's paging state.
std::optional<std::uint8_t> MakeListTracker(
    std::size_t maxPerPacket,
    std::size_t packetCount,
    std::size_t remainingCount);

std::optional<SubPacket> MakeLobbyGameMessage(
    LobbyOpcode       opcode,
    const ByteWriter& writer,
    std::uint32_t     timestamp);

std::optional<std::string> DecodeNullTrimmedAscii(std::span<const std::uint8_t> bytes);

} // namespace bahamut::protocol::lobby
