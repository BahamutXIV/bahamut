#include "protocol/game/s2c/0x0198_set_chocobo_name.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;

namespace
{

inline constexpr std::size_t kSetChocoboNameUtf16ByteLimit = 0x20;

[[nodiscard]] bool WriteAscii(ByteWriter& writer, std::string_view value)
{
    for (char character : value)
    {
        if (!writer.WriteUInt8(static_cast<std::uint8_t>(character)))
        {
            return false;
        }
    }

    return true;
}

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

    ByteWriter payload(effectiveName.size());
    if (!WriteAscii(payload, effectiveName))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::SetChocoboName,
        sourceActorId,
        payload.Bytes(),
        timestamp);
}

} // namespace bahamut::protocol::map
