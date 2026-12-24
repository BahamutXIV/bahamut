#include "packets/s2c/0x000c_account_list.h"

#include "packets/support/wire_util.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

#include <algorithm>
#include <utility>

namespace bahamut::protocol::lobby
{

namespace
{

// Records start at +0x10. The count is one byte, unlike the other lobby lists.
bool WriteAccountListHeader(ByteWriter& writer, std::uint64_t sequence, std::uint8_t listTracker, std::uint8_t count)
{
    return writer.WriteUInt64(sequence) && writer.WriteUInt8(listTracker) && writer.WriteUInt8(count) && writer.WriteUInt8(kAccountListRegionByte) && writer.WriteUInt8(kAccountListUnknownByte) && writer.WriteUInt32(0);
}

} // namespace

std::optional<std::vector<SubPacket>> BuildAccountListPackets(
    std::uint64_t                     sequence,
    std::span<const AccountListEntry> accounts,
    std::uint32_t                     timestamp)
{
    std::vector<SubPacket> packets;

    if (accounts.empty())
    {
        ByteWriter writer(kEmptyAccountListPayloadSize);
        if (!WriteAccountListHeader(writer, sequence, 1, 0) || !PadPayload(writer))
        {
            return std::nullopt;
        }

        std::optional<SubPacket> packet = MakeLobbyGameMessage(LobbyOpcode::AccountList, writer, timestamp);
        if (!packet.has_value())
        {
            return std::nullopt;
        }

        packets.push_back(std::move(*packet));
        return packets;
    }

    std::size_t totalCount = 0;

    while (totalCount < accounts.size())
    {
        std::size_t                 remainingCount = accounts.size() - totalCount;
        std::size_t                 chunkCount     = std::min<std::size_t>(remainingCount, kAccountListMaxPerPacket);
        std::optional<std::uint8_t> listTracker    = MakeListTracker(kAccountListMaxPerPacket, packets.size(), remainingCount);
        if (!listTracker.has_value())
        {
            return std::nullopt;
        }

        ByteWriter writer(kAccountListPayloadSize);
        if (!WriteAccountListHeader(writer, sequence, *listTracker, static_cast<std::uint8_t>(chunkCount)))
        {
            return std::nullopt;
        }

        for (std::size_t index = 0; index < chunkCount; ++index)
        {
            const AccountListEntry& account = accounts[totalCount + index];
            if (!writer.WriteUInt32(account.id) || !writer.WriteUInt32(0) || !WritePaddedAscii(writer, account.name, kLobbyAccountNameSize))
            {
                return std::nullopt;
            }
        }

        if (!PadPayload(writer))
        {
            return std::nullopt;
        }

        std::optional<SubPacket> packet = MakeLobbyGameMessage(LobbyOpcode::AccountList, writer, timestamp);
        if (!packet.has_value())
        {
            return std::nullopt;
        }

        packets.push_back(std::move(*packet));
        totalCount += chunkCount;
    }

    return packets;
}

bool AccountListPageParseResult::Succeeded() const
{
    return page.has_value() && error == PacketParseError::None;
}

AccountListPageParseResult ParseAccountListPacket(const SubPacket& subPacket)
{
    if (!subPacket.IsGameMessage() || subPacket.GameOpcode() != static_cast<std::uint16_t>(LobbyOpcode::AccountList))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    ByteReader                   reader(subPacket.payload);
    std::optional<std::uint64_t> sequence    = reader.ReadUInt64();
    std::optional<std::uint8_t>  listTracker = reader.ReadUInt8();
    std::optional<std::uint8_t>  count       = reader.ReadUInt8();
    std::optional<std::uint8_t>  region      = reader.ReadUInt8();
    std::optional<std::uint8_t>  unknown     = reader.ReadUInt8();
    std::optional<std::uint32_t> headerZero  = reader.ReadUInt32();
    if (!sequence.has_value() || !listTracker.has_value() || !count.has_value() || !region.has_value() || !unknown.has_value() || !headerZero.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    AccountListPage page;
    page.sequence    = *sequence;
    page.listTracker = *listTracker;

    for (std::uint32_t index = 0; index < *count; ++index)
    {
        std::optional<std::uint32_t>             id        = reader.ReadUInt32();
        std::optional<std::uint32_t>             reserved  = reader.ReadUInt32();
        std::optional<std::vector<std::uint8_t>> nameBytes = reader.ReadBytes(kLobbyAccountNameSize);
        if (!id.has_value() || !reserved.has_value() || !nameBytes.has_value())
        {
            return { std::nullopt, PacketParseError::Incomplete };
        }

        std::optional<std::string> name = DecodeNullTrimmedAscii(*nameBytes);
        if (!name.has_value())
        {
            return { std::nullopt, PacketParseError::InvalidPayload };
        }

        page.accounts.push_back({ *id, *name });
    }

    return { std::move(page), PacketParseError::None };
}

} // namespace bahamut::protocol::lobby
