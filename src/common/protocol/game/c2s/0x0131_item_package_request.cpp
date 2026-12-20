#include "protocol/game/c2s/0x0131_item_package_request.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

#include <cstdint>

namespace bahamut::protocol::map
{

namespace
{

inline constexpr std::size_t kItemPackageRequestPayloadSize = 0x08;

} // namespace

bool ItemPackageRequestPacketParseResult::Succeeded() const
{
    return packet.has_value() && error == PacketParseError::None;
}

ItemPackageRequestPacketParseResult ParseItemPackageRequestPacket(const SubPacket& subPacket)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value() || *opcode != static_cast<std::uint16_t>(MapClientOpcode::ItemPackageRequest))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    if (subPacket.payload.size() != kItemPackageRequestPayloadSize)
    {
        return {
            std::nullopt,
            subPacket.payload.size() < kItemPackageRequestPayloadSize
                ? PacketParseError::Incomplete
                : PacketParseError::InvalidPayload
        };
    }

    // The client writes the actor as a u32 at +0x00 and the package as a u8 at
    // +0x04; +0x05..+0x07 are never written, so they may hold anything.
    // xivl-decomp:docs/net/retainer-item-storage.md, "Package request".
    ByteReader                   reader(subPacket.payload);
    std::optional<std::uint32_t> actorId   = reader.ReadUInt32();
    std::optional<std::uint8_t>  packageId = reader.ReadUInt8();
    if (!actorId.has_value() || !packageId.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    return { ItemPackageRequestPacket{ *actorId, *packageId }, PacketParseError::None };
}

} // namespace bahamut::protocol::map
