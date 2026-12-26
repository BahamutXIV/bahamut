#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace bahamut::protocol::lobby
{

inline constexpr std::uint16_t kCharacterListMaxPerPacket   = 2;
inline constexpr std::size_t   kCharacterListPayloadSize    = 0x3B0;
inline constexpr std::size_t   kLobbyCharacterNameSize      = 0x20;
inline constexpr std::size_t   kLobbyCharacterWorldNameSize = 0x10;
inline constexpr std::size_t   kCharacterListEntrySize      = 0x1D0;
inline constexpr std::size_t   kCharacterListSlotCount      = 8;

// Bits of the per-entry options byte.
inline constexpr std::uint8_t kCharacterRenameRequiredBit = 0x02;
inline constexpr std::uint8_t kCharacterLegacyBit         = 0x08;

// The client applies a 0x000E reply to the list record with the same key.
// xivl-decomp:docs/net/lobby-character-operation.md#callback-effects
[[nodiscard]] constexpr std::uint32_t CharacterSlotKey(std::uint8_t slot)
{
    return static_cast<std::uint32_t>(slot) + 1U;
}

struct CharacterListEntry
{
    std::uint32_t             id            = 0;
    std::uint32_t             currentZoneId = 0;
    std::string               name;
    std::string               worldName;
    bool                      isLegacy       = false;
    bool                      renameRequired = false;
    std::vector<std::uint8_t> appearanceData;
};

[[nodiscard]] std::optional<std::vector<SubPacket>> BuildCharacterListPackets(
    std::uint64_t                       sequence,
    std::span<const CharacterListEntry> characters,
    std::uint32_t                       timestamp = 0);

struct CharacterListPage
{
    std::uint64_t                   sequence    = 0;
    std::uint8_t                    listTracker = 0;
    std::vector<CharacterListEntry> characters;
};

struct CharacterListPageParseResult
{
    std::optional<CharacterListPage> page;
    PacketParseError                 error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

// Parses one CharacterList response subpacket (see BuildCharacterListPackets
// for the layout this mirrors), skipping empty new-character filler slots
// (id == 0, see WriteNewCharacterEntry) so callers see only real characters.
[[nodiscard]] CharacterListPageParseResult ParseCharacterListPacket(const SubPacket& subPacket);

} // namespace bahamut::protocol::lobby
