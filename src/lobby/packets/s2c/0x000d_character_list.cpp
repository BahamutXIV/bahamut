#include "packets/s2c/0x000d_character_list.h"

#include "packets/support/wire_util.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

#include <algorithm>
#include <string_view>
#include <utility>

namespace bahamut::protocol::lobby
{
namespace
{

bool PadToEntryBoundary(ByteWriter& writer, std::size_t entryStart)
{
    std::size_t entrySize = writer.Size() - entryStart;
    if (entrySize > kCharacterListEntrySize)
    {
        return false;
    }

    std::vector<std::uint8_t> padding(kCharacterListEntrySize - entrySize, 0);
    return writer.WriteBytes(padding);
}

std::uint32_t MakeCharacterOptions(const CharacterListEntry& character)
{
    std::uint32_t options = 0;
    if (character.renameRequired)
    {
        options |= kCharacterRenameRequiredBit;
    }

    if (character.isLegacy)
    {
        options |= kCharacterLegacyBit;
    }

    return options;
}

bool WriteCharacterEntry(
    ByteWriter&               writer,
    const CharacterListEntry& character,
    std::uint8_t              slot)
{
    std::size_t entryStart = writer.Size();

    // The client reads the world name and the appearance string to their NUL.
    // xivl-decomp:docs/net/lobby-character-appearance-string.md#record-bytes-0x19-to-0x4f
    std::string_view worldName = std::string_view(character.worldName).substr(0, kLobbyCharacterWorldNameSize - 1);
    if (!writer.WriteUInt32(CharacterSlotKey(slot)) || !writer.WriteUInt32(character.id) || !writer.WriteUInt8(slot) || !writer.WriteUInt8(static_cast<std::uint8_t>(MakeCharacterOptions(character))) || !writer.WriteUInt16(0) || !writer.WriteUInt32(character.currentZoneId) || !WritePaddedAscii(writer, character.name, kLobbyCharacterNameSize) || !WritePaddedAscii(writer, worldName, kLobbyCharacterWorldNameSize) || !writer.WriteBytes(character.appearanceData))
    {
        return false;
    }

    if (writer.Size() - entryStart >= kCharacterListEntrySize)
    {
        return false;
    }

    return PadToEntryBoundary(writer, entryStart);
}

bool WriteNewCharacterEntry(ByteWriter& writer, std::uint8_t slot)
{
    std::size_t entryStart = writer.Size();
    if (!writer.WriteUInt32(CharacterSlotKey(slot)) || !writer.WriteUInt32(0) || !writer.WriteUInt8(slot) || !writer.WriteUInt8(0) || !writer.WriteUInt16(0) || !writer.WriteUInt32(0))
    {
        return false;
    }

    return PadToEntryBoundary(writer, entryStart);
}

} // namespace

std::optional<std::vector<SubPacket>> BuildCharacterListPackets(
    std::uint64_t                       sequence,
    std::span<const CharacterListEntry> characters,
    std::uint32_t                       timestamp)
{
    std::vector<SubPacket> packets;
    std::size_t            characterCount = std::min<std::size_t>(characters.size(), kCharacterListSlotCount);
    std::size_t            entryCount     = characterCount >= kCharacterListSlotCount ? kCharacterListSlotCount : characterCount + 1;
    std::size_t            totalCount     = 0;

    while (totalCount < entryCount)
    {
        std::size_t                 remainingCount = entryCount - totalCount;
        std::size_t                 chunkCount     = std::min<std::size_t>(remainingCount, kCharacterListMaxPerPacket);
        std::optional<std::uint8_t> listTracker    = MakeListTracker(kCharacterListMaxPerPacket, packets.size(), remainingCount);
        if (!listTracker.has_value())
        {
            return std::nullopt;
        }

        ByteWriter writer(kCharacterListPayloadSize);
        if (!WriteListHeader(writer, sequence, *listTracker, static_cast<std::uint32_t>(chunkCount)))
        {
            return std::nullopt;
        }

        for (std::size_t index = 0; index < chunkCount; ++index)
        {
            std::size_t entryIndex = totalCount + index;
            if (entryIndex < characterCount)
            {
                if (!WriteCharacterEntry(writer, characters[entryIndex], static_cast<std::uint8_t>(entryIndex)))
                {
                    return std::nullopt;
                }
            }
            else if (!WriteNewCharacterEntry(writer, static_cast<std::uint8_t>(entryIndex)))
            {
                return std::nullopt;
            }
        }

        if (!PadPayload(writer))
        {
            return std::nullopt;
        }

        std::optional<SubPacket> packet = MakeLobbyGameMessage(LobbyOpcode::CharacterList, writer, timestamp);
        if (!packet.has_value())
        {
            return std::nullopt;
        }

        packets.push_back(std::move(*packet));
        totalCount += chunkCount;
    }

    return packets;
}

bool CharacterListPageParseResult::Succeeded() const
{
    return page.has_value() && error == PacketParseError::None;
}

CharacterListPageParseResult ParseCharacterListPacket(const SubPacket& subPacket)
{
    if (!subPacket.IsGameMessage() || subPacket.GameOpcode() != static_cast<std::uint16_t>(LobbyOpcode::CharacterList))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    ByteReader                   reader(subPacket.payload);
    std::optional<std::uint64_t> sequence    = reader.ReadUInt64();
    std::optional<std::uint8_t>  listTracker = reader.ReadUInt8();
    std::optional<std::uint32_t> count       = reader.ReadUInt32();
    std::optional<std::uint8_t>  pad8        = reader.ReadUInt8();
    std::optional<std::uint16_t> pad16       = reader.ReadUInt16();
    if (!sequence.has_value() || !listTracker.has_value() || !count.has_value() || !pad8.has_value() || !pad16.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    CharacterListPage page;
    page.sequence    = *sequence;
    page.listTracker = *listTracker;

    for (std::uint32_t index = 0; index < *count; ++index)
    {
        const std::size_t entryStart = reader.Position();

        std::optional<std::uint32_t> key      = reader.ReadUInt32();
        std::optional<std::uint32_t> id       = reader.ReadUInt32();
        std::optional<std::uint8_t>  slot     = reader.ReadUInt8();
        std::optional<std::uint8_t>  options  = reader.ReadUInt8();
        std::optional<std::uint16_t> entryPad = reader.ReadUInt16();
        std::optional<std::uint32_t> zoneId   = reader.ReadUInt32();
        if (!key.has_value() || !id.has_value() || !slot.has_value() || !options.has_value() || !entryPad.has_value() || !zoneId.has_value())
        {
            return { std::nullopt, PacketParseError::Incomplete };
        }

        if (*id != 0)
        {
            std::optional<std::vector<std::uint8_t>> nameBytes      = reader.ReadBytes(kLobbyCharacterNameSize);
            std::optional<std::vector<std::uint8_t>> worldNameBytes = reader.ReadBytes(kLobbyCharacterWorldNameSize);
            if (!nameBytes.has_value() || !worldNameBytes.has_value())
            {
                return { std::nullopt, PacketParseError::Incomplete };
            }

            const std::size_t                        appearanceSize  = kCharacterListEntrySize - (reader.Position() - entryStart);
            std::optional<std::vector<std::uint8_t>> appearanceBytes = reader.ReadBytes(appearanceSize);
            if (!appearanceBytes.has_value())
            {
                return { std::nullopt, PacketParseError::Incomplete };
            }

            const auto appearanceEnd = std::find(appearanceBytes->begin(), appearanceBytes->end(), std::uint8_t{ 0 });
            if (appearanceEnd == appearanceBytes->end())
            {
                return { std::nullopt, PacketParseError::InvalidPayload };
            }
            appearanceBytes->erase(appearanceEnd, appearanceBytes->end());

            std::optional<std::string> name      = DecodeNullTrimmedAscii(*nameBytes);
            std::optional<std::string> worldName = DecodeNullTrimmedAscii(*worldNameBytes);
            if (!name.has_value() || !worldName.has_value())
            {
                return { std::nullopt, PacketParseError::InvalidPayload };
            }

            CharacterListEntry entry;
            entry.id             = *id;
            entry.currentZoneId  = *zoneId;
            entry.name           = *name;
            entry.worldName      = *worldName;
            entry.isLegacy       = (*options & kCharacterLegacyBit) != 0;
            entry.renameRequired = (*options & kCharacterRenameRequiredBit) != 0;
            entry.appearanceData = std::move(*appearanceBytes);
            page.characters.push_back(std::move(entry));
        }

        const std::size_t consumed = reader.Position() - entryStart;
        if (consumed > kCharacterListEntrySize)
        {
            return { std::nullopt, PacketParseError::InvalidSize };
        }

        const std::size_t paddingNeeded = kCharacterListEntrySize - consumed;
        if (paddingNeeded > 0 && !reader.ReadBytes(paddingNeeded).has_value())
        {
            return { std::nullopt, PacketParseError::Incomplete };
        }
    }

    return { std::move(page), PacketParseError::None };
}

} // namespace bahamut::protocol::lobby
