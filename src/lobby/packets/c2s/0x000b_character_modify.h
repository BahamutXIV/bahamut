#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace bahamut::protocol::lobby
{

inline constexpr std::size_t kCharacterModifyPacketNameSize = 0x20;
inline constexpr std::size_t kCharacterModifyPacketInfoSize = 0x190;
inline constexpr std::size_t kCharacterModifyPacketPayloadSize =
    sizeof(std::uint64_t) + sizeof(std::uint32_t) + sizeof(std::uint32_t) + sizeof(std::uint8_t) + sizeof(std::uint8_t) + sizeof(std::uint16_t) + kCharacterModifyPacketNameSize + kCharacterModifyPacketInfoSize;

inline constexpr std::uint8_t kCharacterModifyCommandReserve        = 0x01;
inline constexpr std::uint8_t kCharacterModifyCommandMake           = 0x02;
inline constexpr std::uint8_t kCharacterModifyCommandRename         = 0x03;
inline constexpr std::uint8_t kCharacterModifyCommandDelete         = 0x04;
inline constexpr std::uint8_t kCharacterModifyCommandRenameRetainer = 0x06;

struct CharacterModifyPacket
{
    std::uint64_t sequence    = 0;
    std::uint32_t characterId = 0;
    std::uint32_t personType  = 0;
    std::uint8_t  slot        = 0;
    std::uint8_t  command     = 0;
    std::uint16_t worldId     = 0;
    std::string   characterName;
    std::string   characterInfoEncoded;
};

struct CharacterModifyPacketParseResult
{
    std::optional<CharacterModifyPacket> packet;
    PacketParseError                     error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] CharacterModifyPacketParseResult ParseCharacterModifyPacket(
    const SubPacket& subPacket);

} // namespace bahamut::protocol::lobby
