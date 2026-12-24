#include "protocol/game/s2c/0x0198_set_chocobo_name.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::PadPayload;
using support::WriteAsciiLimited;

namespace
{

inline constexpr std::size_t kSetChocoboNameUtf16ByteLimit = 0x20;
inline constexpr std::size_t kSetChocoboNamePayloadSize    = 0x20;

} // namespace

std::optional<SubPacket> BuildSetChocoboNamePacket(
    std::uint32_t    sourceActorId,
    std::string_view name,
    std::uint32_t    timestamp)
{
    std::string_view effectiveName = name;
    if (name.size() * 2 >= kSetChocoboNameUtf16ByteLimit)
    {
        effectiveName = kSetChocoboNameTooLong;
    }

    // The client scans the name to its NUL without a bound.
    ByteWriter payload(kSetChocoboNamePayloadSize);
    if (!WriteAsciiLimited(payload, effectiveName, kSetChocoboNamePayloadSize - 1))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::SetChocoboName,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
