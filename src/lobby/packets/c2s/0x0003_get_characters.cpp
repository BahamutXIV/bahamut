#include "packets/c2s/0x0003_get_characters.h"

#include "protocol/opcodes.h"

namespace bahamut::protocol::lobby
{

std::optional<SubPacket> BuildGetCharactersPacket(std::uint32_t timestamp)
{
    return MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(LobbyOpcode::GetCharacters),
        0,
        {},
        timestamp);
}

} // namespace bahamut::protocol::lobby
