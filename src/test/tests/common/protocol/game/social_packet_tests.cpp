#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "harness/packet_opcode.h"
#include "harness/require.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/c2s/0x01c9_add_blacklist.h"
#include "protocol/game/c2s/0x01ca_remove_blacklist.h"
#include "protocol/game/c2s/0x01cb_blacklist_request.h"
#include "protocol/game/c2s/0x01cc_add_friendlist.h"
#include "protocol/game/c2s/0x01cd_remove_friendlist.h"
#include "protocol/game/c2s/0x01ce_friendlist_request.h"
#include "protocol/game/c2s/0x01cf_friend_status_request.h"
#include "protocol/game/s2c/0x01c9_blacklist_added.h"
#include "protocol/game/s2c/0x01ca_blacklist_removed.h"
#include "protocol/game/s2c/0x01cb_send_blacklist.h"
#include "protocol/game/s2c/0x01cc_friendlist_added.h"
#include "protocol/game/s2c/0x01cd_friendlist_removed.h"
#include "protocol/game/s2c/0x01ce_send_friendlist.h"
#include "protocol/game/s2c/0x01cf_friend_status.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"

namespace
{

[[nodiscard]] bool WriteString(
    bahamut::protocol::ByteWriter& writer,
    std::string_view               value)
{
    std::vector<std::uint8_t> bytes(value.begin(), value.end());
    return writer.WriteBytes(bytes);
}

std::optional<bahamut::protocol::SubPacket> BuildAddRemoveSocialPacket(
    std::uint32_t                      sessionId,
    bahamut::protocol::MapClientOpcode opcode,
    std::string_view                   name,
    std::vector<std::uint8_t>          trailingBytes = {})
{
    bahamut::protocol::ByteWriter payload(
        bahamut::protocol::map::kSocialNameSize + trailingBytes.size());
    if (!WriteString(payload, name))
    {
        return std::nullopt;
    }

    while (payload.Size() < bahamut::protocol::map::kSocialNameSize)
    {
        if (!payload.WriteUInt8(0))
        {
            return std::nullopt;
        }
    }

    if (!payload.WriteBytes(trailingBytes))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(opcode),
        sessionId,
        payload.Bytes());
}

std::optional<bahamut::protocol::SubPacket> BuildBlacklistRequestPacket(
    std::uint32_t             sessionId,
    std::vector<std::uint8_t> payloadBytes = {})
{
    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::BlacklistRequest),
        sessionId,
        payloadBytes);
}

std::optional<bahamut::protocol::SubPacket> BuildFriendlistRequestPacket(
    std::uint32_t             sessionId,
    std::uint32_t             num1,
    std::uint32_t             num2,
    std::vector<std::uint8_t> trailingBytes = {})
{
    bahamut::protocol::ByteWriter payload(
        bahamut::protocol::map::kFriendlistRequestPayloadSize + trailingBytes.size());
    if (!payload.WriteUInt32(num1) || !payload.WriteUInt32(num2) || !payload.WriteBytes(trailingBytes))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::FriendlistRequest),
        sessionId,
        payload.Bytes());
}

std::optional<bahamut::protocol::SubPacket> BuildFriendStatusRequestPacket(
    std::uint32_t             sessionId,
    std::vector<std::uint8_t> payloadBytes = {})
{
    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::FriendStatusRequest),
        sessionId,
        payloadBytes);
}

std::uint64_t ReadUInt64At(const std::vector<std::uint8_t>& payload, std::size_t offset)
{
    return static_cast<std::uint64_t>(payload[offset]) | (static_cast<std::uint64_t>(payload[offset + 1]) << 8) | (static_cast<std::uint64_t>(payload[offset + 2]) << 16) | (static_cast<std::uint64_t>(payload[offset + 3]) << 24) | (static_cast<std::uint64_t>(payload[offset + 4]) << 32) | (static_cast<std::uint64_t>(payload[offset + 5]) << 40) | (static_cast<std::uint64_t>(payload[offset + 6]) << 48) | (static_cast<std::uint64_t>(payload[offset + 7]) << 56);
}

TEST_CASE("Add and remove social packets parse names", "[common][social-packet]")
{
    std::optional<bahamut::protocol::SubPacket> add =
        BuildAddRemoveSocialPacket(
            0x100,
            bahamut::protocol::MapClientOpcode::AddBlacklist,
            "Aldric Target",
            { 0xAA });
    std::optional<bahamut::protocol::SubPacket> remove =
        BuildAddRemoveSocialPacket(
            0x100,
            bahamut::protocol::MapClientOpcode::RemoveBlacklist,
            "Aldric Target");

    BAHAMUT_REQUIRE((add.has_value() && remove.has_value()), "add/remove social packets should build");

    bahamut::protocol::map::AddRemoveSocialPacketParseResult addResult =
        bahamut::protocol::map::ParseAddBlacklistPacket(*add);
    bahamut::protocol::map::AddRemoveSocialPacketParseResult removeResult =
        bahamut::protocol::map::ParseRemoveBlacklistPacket(*remove);

    BAHAMUT_REQUIRE(addResult.Succeeded(), "add blacklist should parse");
    BAHAMUT_REQUIRE(addResult.packet->name == "Aldric Target", "add blacklist should preserve name");
    BAHAMUT_REQUIRE(removeResult.Succeeded(), "remove blacklist should parse");
    BAHAMUT_REQUIRE(removeResult.packet->name == "Aldric Target", "remove blacklist should preserve name");
}

TEST_CASE("Add and remove social packets reject an invalid shape", "[common][social-packet]")
{
    std::optional<bahamut::protocol::SubPacket> add =
        BuildAddRemoveSocialPacket(
            0x100,
            bahamut::protocol::MapClientOpcode::AddBlacklist,
            "Aldric Target");
    std::optional<bahamut::protocol::SubPacket> shortPayload =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::AddBlacklist),
            0x100,
            std::vector<std::uint8_t>(bahamut::protocol::map::kSocialNameSize - 1, 0));

    BAHAMUT_REQUIRE((add.has_value() && shortPayload.has_value()), "invalid add/remove social packets should build");

    std::optional<bahamut::protocol::SubPacket> wrongOpcode =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::BlacklistRequest),
            0x100,
            add->payload);

    BAHAMUT_REQUIRE(wrongOpcode.has_value(), "wrong opcode add/remove social packet should build");

    bahamut::protocol::map::AddRemoveSocialPacketParseResult wrongOpcodeResult =
        bahamut::protocol::map::ParseAddBlacklistPacket(*wrongOpcode);
    bahamut::protocol::map::AddRemoveSocialPacketParseResult shortPayloadResult =
        bahamut::protocol::map::ParseAddBlacklistPacket(*shortPayload);

    BAHAMUT_REQUIRE(!wrongOpcodeResult.Succeeded(), "add blacklist should reject wrong opcode");
    BAHAMUT_REQUIRE(wrongOpcodeResult.error == bahamut::protocol::PacketParseError::InvalidOpcode, "add blacklist should report wrong opcode");
    BAHAMUT_REQUIRE(!shortPayloadResult.Succeeded(), "add blacklist should reject short payload");
    BAHAMUT_REQUIRE(shortPayloadResult.error == bahamut::protocol::PacketParseError::Incomplete, "add blacklist should report short payload as incomplete");
}

TEST_CASE("Blacklist request packet parses by opcode", "[common][social-packet]")
{
    std::optional<bahamut::protocol::SubPacket> request =
        BuildBlacklistRequestPacket(0x100, { 0xAA });
    std::optional<bahamut::protocol::SubPacket> wrongOpcode =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::RemoveBlacklist),
            0x100,
            {});

    BAHAMUT_REQUIRE((request.has_value() && wrongOpcode.has_value()), "blacklist request packets should build");

    bahamut::protocol::map::BlacklistRequestPacketParseResult requestResult =
        bahamut::protocol::map::ParseBlacklistRequestPacket(*request);
    bahamut::protocol::map::BlacklistRequestPacketParseResult wrongOpcodeResult =
        bahamut::protocol::map::ParseBlacklistRequestPacket(*wrongOpcode);

    BAHAMUT_REQUIRE(requestResult.Succeeded(), "blacklist request should parse by opcode");
    BAHAMUT_REQUIRE(!wrongOpcodeResult.Succeeded(), "blacklist request should reject wrong opcode");
    BAHAMUT_REQUIRE(wrongOpcodeResult.error == bahamut::protocol::PacketParseError::InvalidOpcode, "blacklist request should report wrong opcode");
}

TEST_CASE("Blacklist result packets build their shapes", "[common][social-packet]")
{
    std::optional<bahamut::protocol::SubPacket> added =
        bahamut::protocol::map::BuildBlacklistAddedPacket(0x100, true, "Aldric Target");
    std::optional<bahamut::protocol::SubPacket> removed =
        bahamut::protocol::map::BuildBlacklistRemovedPacket(0x100, false, "Aldric Target");

    BAHAMUT_REQUIRE((added.has_value() && removed.has_value()), "blacklist result packets should build");

    BAHAMUT_REQUIRE(HasOpcode(*added, bahamut::protocol::MapServerOpcode::BlacklistAdded), "blacklist added should preserve opcode");
    BAHAMUT_REQUIRE(added->payload.size() == bahamut::protocol::map::kBlacklistResultPayloadSize, "blacklist added should use payload size");
    BAHAMUT_REQUIRE(added->payload[0] == 1, "blacklist added should write success byte");
    BAHAMUT_REQUIRE(added->payload[1] == 'A', "blacklist added should write name after success byte");
    BAHAMUT_REQUIRE(HasOpcode(*removed, bahamut::protocol::MapServerOpcode::BlacklistRemoved), "blacklist removed should preserve opcode");
    BAHAMUT_REQUIRE(removed->payload.size() == bahamut::protocol::map::kBlacklistResultPayloadSize, "blacklist removed should use payload size");
    BAHAMUT_REQUIRE(removed->payload[0] == 0, "blacklist removed should write success byte");
    BAHAMUT_REQUIRE(removed->payload[1] == 'A', "blacklist removed should write name after success byte");
}

TEST_CASE("Send blacklist packet builds its shape", "[common][social-packet]")
{
    std::vector<std::string> names;
    for (std::size_t index = 0; index < 52; ++index)
    {
        names.push_back("Name" + std::to_string(index));
    }

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSendBlacklistPacket(0x100, names, 1);

    BAHAMUT_REQUIRE(packet.has_value(), "send blacklist packet should build");

    const std::size_t countOffset = bahamut::protocol::map::kSendBlacklistCountOffset;
    const std::size_t namesOffset = bahamut::protocol::map::kSendBlacklistNamesOffset;

    BAHAMUT_REQUIRE(HasOpcode(*packet, bahamut::protocol::MapServerOpcode::SendBlacklist), "send blacklist should preserve opcode");
    BAHAMUT_REQUIRE(packet->payload.size() == bahamut::protocol::map::kSendBlacklistPayloadSize, "send blacklist should use payload size");
    BAHAMUT_REQUIRE((packet->payload[0] == 51 && packet->payload[1] == 0), "send blacklist should name the next offset");
    BAHAMUT_REQUIRE(packet->payload[countOffset] == bahamut::protocol::map::kSendBlacklistMaxNames, "send blacklist should cap names per packet");
    BAHAMUT_REQUIRE(packet->payload[namesOffset] == 'N', "send blacklist should write first requested name");
    BAHAMUT_REQUIRE(packet->payload[namesOffset + 4] == '1', "send blacklist should honor offset");
    BAHAMUT_REQUIRE(packet->payload[namesOffset + bahamut::protocol::map::kSocialNameSize] == 'N', "send blacklist should write second requested name at fixed stride");
}

TEST_CASE("Friendlist add and remove packets parse names", "[common][social-packet]")
{
    std::optional<bahamut::protocol::SubPacket> add =
        BuildAddRemoveSocialPacket(
            0x100,
            bahamut::protocol::MapClientOpcode::AddFriendlist,
            "Friend Target",
            { 0xAA });
    std::optional<bahamut::protocol::SubPacket> remove =
        BuildAddRemoveSocialPacket(
            0x100,
            bahamut::protocol::MapClientOpcode::RemoveFriendlist,
            "Friend Target");

    BAHAMUT_REQUIRE((add.has_value() && remove.has_value()), "friendlist add/remove packets should build");

    bahamut::protocol::map::AddRemoveSocialPacketParseResult addResult =
        bahamut::protocol::map::ParseAddFriendlistPacket(*add);
    bahamut::protocol::map::AddRemoveSocialPacketParseResult removeResult =
        bahamut::protocol::map::ParseRemoveFriendlistPacket(*remove);

    BAHAMUT_REQUIRE(addResult.Succeeded(), "add friendlist should parse");
    BAHAMUT_REQUIRE(addResult.packet->name == "Friend Target", "add friendlist should preserve name");
    BAHAMUT_REQUIRE(removeResult.Succeeded(), "remove friendlist should parse");
    BAHAMUT_REQUIRE(removeResult.packet->name == "Friend Target", "remove friendlist should preserve name");
}

TEST_CASE("Friendlist request packet parses its bounds", "[common][social-packet]")
{
    std::optional<bahamut::protocol::SubPacket> request =
        BuildFriendlistRequestPacket(0x100, 0x11223344, 0x55667788, { 0xAA });
    std::optional<bahamut::protocol::SubPacket> shortPayload =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::FriendlistRequest),
            0x100,
            std::vector<std::uint8_t>(
                bahamut::protocol::map::kFriendlistRequestPayloadSize - 1,
                0));
    std::optional<bahamut::protocol::SubPacket> wrongOpcode =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::BlacklistRequest),
            0x100,
            std::vector<std::uint8_t>(
                bahamut::protocol::map::kFriendlistRequestPayloadSize,
                0));

    BAHAMUT_REQUIRE((request.has_value() && shortPayload.has_value() && wrongOpcode.has_value()), "friendlist request packets should build");

    bahamut::protocol::map::FriendlistRequestPacketParseResult requestResult =
        bahamut::protocol::map::ParseFriendlistRequestPacket(*request);
    bahamut::protocol::map::FriendlistRequestPacketParseResult shortPayloadResult =
        bahamut::protocol::map::ParseFriendlistRequestPacket(*shortPayload);
    bahamut::protocol::map::FriendlistRequestPacketParseResult wrongOpcodeResult =
        bahamut::protocol::map::ParseFriendlistRequestPacket(*wrongOpcode);

    BAHAMUT_REQUIRE(requestResult.Succeeded(), "friendlist request should parse");
    BAHAMUT_REQUIRE(requestResult.packet->num1 == 0x11223344, "friendlist request should preserve first number");
    BAHAMUT_REQUIRE(requestResult.packet->num2 == 0x55667788, "friendlist request should preserve second number");
    BAHAMUT_REQUIRE(!shortPayloadResult.Succeeded(), "friendlist request should reject short payload");
    BAHAMUT_REQUIRE(shortPayloadResult.error == bahamut::protocol::PacketParseError::Incomplete, "friendlist request should report short payload");
    BAHAMUT_REQUIRE(!wrongOpcodeResult.Succeeded(), "friendlist request should reject wrong opcode");
    BAHAMUT_REQUIRE(wrongOpcodeResult.error == bahamut::protocol::PacketParseError::InvalidOpcode, "friendlist request should report wrong opcode");
}

TEST_CASE("Friendlist result packets build their shapes", "[common][social-packet]")
{
    std::optional<bahamut::protocol::SubPacket> added =
        bahamut::protocol::map::BuildFriendlistAddedPacket(
            0x100,
            true,
            0x0102030405060708ULL,
            true,
            "Friend Target");
    std::optional<bahamut::protocol::SubPacket> removed =
        bahamut::protocol::map::BuildFriendlistRemovedPacket(
            0x100,
            false,
            "Friend Target");

    BAHAMUT_REQUIRE((added.has_value() && removed.has_value()), "friendlist result packets should build");

    BAHAMUT_REQUIRE(HasOpcode(*added, bahamut::protocol::MapServerOpcode::FriendlistAdded), "friendlist added should preserve opcode");
    BAHAMUT_REQUIRE(added->payload.size() == bahamut::protocol::map::kFriendlistAddedPayloadSize, "friendlist added should use payload size");
    BAHAMUT_REQUIRE(ReadUInt64At(added->payload, 0) == 0x0102030405060708ULL, "friendlist added should write friend id");
    BAHAMUT_REQUIRE(added->payload[bahamut::protocol::map::kFriendlistIdSize] == 1, "friendlist added should write online byte");
    BAHAMUT_REQUIRE(added->payload[bahamut::protocol::map::kFriendlistIdSize + 1] == 1, "friendlist added should write success byte");
    BAHAMUT_REQUIRE(added->payload[bahamut::protocol::map::kFriendlistIdSize + 2] == 'F', "friendlist added should write name");
    BAHAMUT_REQUIRE(HasOpcode(*removed, bahamut::protocol::MapServerOpcode::FriendlistRemoved), "friendlist removed should preserve opcode");
    BAHAMUT_REQUIRE(removed->payload.size() == bahamut::protocol::map::kFriendlistRemovedPayloadSize, "friendlist removed should use payload size");
    BAHAMUT_REQUIRE(removed->payload[0] == 0, "friendlist removed should write success byte");
    BAHAMUT_REQUIRE(removed->payload[1] == 'F', "friendlist removed should write name after success byte");
}

TEST_CASE("Send friendlist packet builds its shape", "[common][social-packet]")
{
    std::vector<bahamut::protocol::map::FriendlistEntry> friends;
    for (std::size_t index = 0; index < 52; ++index)
    {
        friends.push_back(
            bahamut::protocol::map::FriendlistEntry{
                static_cast<std::uint64_t>(index + 1),
                "F" + std::to_string(index) });
    }

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSendFriendlistPacket(0x100, friends, 1);

    BAHAMUT_REQUIRE(packet.has_value(), "send friendlist packet should build");

    const std::size_t countOffset      = bahamut::protocol::map::kSendFriendlistCountOffset;
    const std::size_t entriesOffset    = bahamut::protocol::map::kSendFriendlistEntriesOffset;
    const std::size_t entrySize        = bahamut::protocol::map::kSocialNameSize + bahamut::protocol::map::kFriendlistIdSize;
    const std::size_t firstIdOffset    = entriesOffset + bahamut::protocol::map::kSocialNameSize;
    const std::size_t secondNameOffset = entriesOffset + entrySize;

    BAHAMUT_REQUIRE(entrySize == 0x28, "send friendlist entries should be 0x28 bytes");
    BAHAMUT_REQUIRE(HasOpcode(*packet, bahamut::protocol::MapServerOpcode::SendFriendlist), "send friendlist should preserve opcode");
    BAHAMUT_REQUIRE(packet->payload.size() == bahamut::protocol::map::kSendFriendlistPayloadSize, "send friendlist should use payload size");
    BAHAMUT_REQUIRE((packet->payload[0] == 1 + bahamut::protocol::map::kSendFriendlistMaxNames && packet->payload[1] == 0), "send friendlist should name the next offset");

    const auto lastFriends = bahamut::protocol::map::BuildSendFriendlistPacket(0x100, friends, 40);
    BAHAMUT_REQUIRE((lastFriends.has_value() && lastFriends->payload[0] == 0), "the last friendlist page should end the list");
    BAHAMUT_REQUIRE(packet->payload[countOffset] == bahamut::protocol::map::kSendFriendlistMaxNames, "send friendlist should cap names per packet");
    BAHAMUT_REQUIRE(packet->payload[entriesOffset] == 'F', "send friendlist should write first requested name");
    BAHAMUT_REQUIRE(packet->payload[entriesOffset + 1] == '1', "send friendlist should honor offset");
    BAHAMUT_REQUIRE(packet->payload[entriesOffset + friends[1].name.size()] == 0, "send friendlist should NUL terminate a short name");
    BAHAMUT_REQUIRE(ReadUInt64At(packet->payload, firstIdOffset) == 2, "send friendlist should write the id at name offset 0x20");
    BAHAMUT_REQUIRE(packet->payload[secondNameOffset] == 'F', "send friendlist should write second name at the 0x28 stride");
    BAHAMUT_REQUIRE(packet->payload[secondNameOffset + 1] == '2', "send friendlist should write second requested name");
}

TEST_CASE("Send friendlist packet pads a max length name", "[common][social-packet]")
{
    const std::string                                    longName(bahamut::protocol::map::kSocialNameSize, 'Z');
    std::vector<bahamut::protocol::map::FriendlistEntry> friends = {
        bahamut::protocol::map::FriendlistEntry{ 0x1122334455667788ULL, longName },
        bahamut::protocol::map::FriendlistEntry{ 3, "Ab" }
    };

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSendFriendlistPacket(0x100, friends, 0);
    BAHAMUT_REQUIRE(packet.has_value(), "send friendlist packet should build");

    const std::size_t entriesOffset = bahamut::protocol::map::kSendFriendlistEntriesOffset;
    const std::size_t entrySize     = bahamut::protocol::map::kSocialNameSize + bahamut::protocol::map::kFriendlistIdSize;

    BAHAMUT_REQUIRE(packet->payload[entriesOffset + bahamut::protocol::map::kSocialNameSize - 1] == 'Z', "max length name should fill the field");
    BAHAMUT_REQUIRE(ReadUInt64At(packet->payload, entriesOffset + bahamut::protocol::map::kSocialNameSize) == 0x1122334455667788ULL, "max length name should keep the id at +0x20");
    BAHAMUT_REQUIRE(packet->payload[entriesOffset + entrySize] == 'A', "second entry should start at the 0x28 stride");
    for (std::size_t i = 2; i < bahamut::protocol::map::kSocialNameSize; ++i)
    {
        BAHAMUT_REQUIRE(packet->payload[entriesOffset + entrySize + i] == 0, "short name should be zero filled to 0x20");
    }
    BAHAMUT_REQUIRE(ReadUInt64At(packet->payload, entriesOffset + entrySize + bahamut::protocol::map::kSocialNameSize) == 3, "short name entry should keep the id at +0x20");
}

TEST_CASE("Friend status request packet parses by opcode", "[common][social-packet]")
{
    std::optional<bahamut::protocol::SubPacket> request =
        BuildFriendStatusRequestPacket(0x100, { 0xAA });
    std::optional<bahamut::protocol::SubPacket> wrongOpcode =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::FriendlistRequest),
            0x100,
            {});

    BAHAMUT_REQUIRE((request.has_value() && wrongOpcode.has_value()), "friend status request packets should build");

    bahamut::protocol::map::FriendStatusRequestPacketParseResult requestResult =
        bahamut::protocol::map::ParseFriendStatusRequestPacket(*request);
    bahamut::protocol::map::FriendStatusRequestPacketParseResult wrongOpcodeResult =
        bahamut::protocol::map::ParseFriendStatusRequestPacket(*wrongOpcode);

    BAHAMUT_REQUIRE(requestResult.Succeeded(), "friend status request should parse by opcode");
    BAHAMUT_REQUIRE(!wrongOpcodeResult.Succeeded(), "friend status request should reject wrong opcode");
    BAHAMUT_REQUIRE(wrongOpcodeResult.error == bahamut::protocol::PacketParseError::InvalidOpcode, "friend status request should report wrong opcode");
}

TEST_CASE("Friend status packet builds its shape", "[common][social-packet]")
{
    std::vector<bahamut::protocol::map::FriendStatusEntry> statuses = {
        bahamut::protocol::map::FriendStatusEntry{ 0x0102030405060708ULL, true },
        bahamut::protocol::map::FriendStatusEntry{ 0x1112131415161718ULL, false }
    };

    std::optional<bahamut::protocol::SubPacket> empty =
        bahamut::protocol::map::BuildFriendStatusPacket(0x100);
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildFriendStatusPacket(0x100, statuses);

    BAHAMUT_REQUIRE((empty.has_value() && packet.has_value()), "friend status packets should build");

    const std::size_t countOffset   = bahamut::protocol::map::kFriendStatusCountOffset;
    const std::size_t entriesOffset = bahamut::protocol::map::kFriendStatusEntriesOffset;
    const std::size_t secondEntryOffset =
        entriesOffset + bahamut::protocol::map::kFriendStatusEntrySize;

    BAHAMUT_REQUIRE(HasOpcode(*empty, bahamut::protocol::MapServerOpcode::FriendStatus), "empty friend status should preserve opcode");
    BAHAMUT_REQUIRE(empty->payload.size() == bahamut::protocol::map::kFriendStatusPayloadSize, "empty friend status should use payload size");
    BAHAMUT_REQUIRE(empty->payload[countOffset] == 0, "empty friend status should write zero count");
    BAHAMUT_REQUIRE(HasOpcode(*packet, bahamut::protocol::MapServerOpcode::FriendStatus), "friend status should preserve opcode");
    BAHAMUT_REQUIRE(packet->payload.size() == bahamut::protocol::map::kFriendStatusPayloadSize, "friend status should use payload size");
    BAHAMUT_REQUIRE(packet->payload[countOffset] == 2, "friend status should write count");
    BAHAMUT_REQUIRE(ReadUInt64At(packet->payload, entriesOffset) == 0x0102030405060708ULL, "friend status should write first friend id");
    BAHAMUT_REQUIRE(ReadUInt64At(packet->payload, entriesOffset + bahamut::protocol::map::kFriendlistIdSize) == 1, "friend status should write online flag");
    BAHAMUT_REQUIRE(ReadUInt64At(packet->payload, secondEntryOffset) == 0x1112131415161718ULL, "friend status should write second friend id");
    BAHAMUT_REQUIRE(ReadUInt64At(packet->payload, secondEntryOffset + bahamut::protocol::map::kFriendlistIdSize) == 0, "friend status should write offline flag");
}

} // namespace
