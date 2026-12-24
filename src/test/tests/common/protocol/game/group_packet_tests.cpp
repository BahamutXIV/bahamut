#include <array>
#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "harness/packet_opcode.h"
#include "harness/require.h"
#include "harness/sub_packet_read.h"
#include "hash/murmur2.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/c2s/0x0133_group_work_update.h"
#include "protocol/game/s2c/0x0143_delete_group.h"
#include "protocol/game/s2c/0x017a_synch_group_work_values.h"
#include "protocol/game/s2c/0x017c_group_header.h"
#include "protocol/game/s2c/0x017d_group_members_begin.h"
#include "protocol/game/s2c/0x017e_group_members_end.h"
#include "protocol/game/s2c/0x0188_create_named_group.h"
#include "protocol/game/s2c/0x0189_create_named_group_multiple.h"
#include "protocol/game/s2c/0x018a_unknown_0x18a.h"
#include "protocol/game/s2c/0x018b_set_group_layout_id.h"
#include "protocol/game/s2c/0x018d_party_map_marker_update.h"
#include "protocol/game/s2c/content_members.h"
#include "protocol/game/s2c/group_members.h"
#include "protocol/game/support/group_wire.h"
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

std::optional<bahamut::protocol::SubPacket> BuildGroupWorkUpdatePacket(
    std::uint32_t             sessionId,
    std::uint64_t             groupId,
    std::string_view          workString,
    bool                      includeTerminator = true,
    std::vector<std::uint8_t> trailingBytes     = {})
{
    bahamut::protocol::ByteWriter payload(
        8 + workString.size() + (includeTerminator ? 1 : 0) + trailingBytes.size());
    if (!payload.WriteUInt64(groupId) || !WriteString(payload, workString))
    {
        return std::nullopt;
    }

    if (includeTerminator && !payload.WriteUInt8(0))
    {
        return std::nullopt;
    }

    if (!payload.WriteBytes(trailingBytes))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::GroupWorkUpdate),
        sessionId,
        payload.Bytes());
}

std::optional<std::uint8_t> ReadUInt8At(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset)
{
    if (offset >= packet.payload.size())
    {
        return std::nullopt;
    }

    return packet.payload[offset];
}

std::optional<std::uint64_t> ReadUInt64At(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset)
{
    if (offset > packet.payload.size() || packet.payload.size() - offset < sizeof(std::uint64_t))
    {
        return std::nullopt;
    }

    bahamut::protocol::ByteReader reader(
        std::span<const std::uint8_t>(packet.payload).subspan(offset));
    return reader.ReadUInt64();
}

std::optional<float> ReadFloat32At(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset)
{
    if (offset > packet.payload.size() || packet.payload.size() - offset < sizeof(float))
    {
        return std::nullopt;
    }

    bahamut::protocol::ByteReader reader(
        std::span<const std::uint8_t>(packet.payload).subspan(offset));
    return reader.ReadFloat32();
}

bool PayloadMatchesString(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset,
    std::string_view                    value)
{
    if (packet.payload.size() < offset + value.size())
    {
        return false;
    }

    for (std::size_t index = 0; index < value.size(); ++index)
    {
        if (packet.payload[offset + index] != static_cast<std::uint8_t>(value[index]))
        {
            return false;
        }
    }

    return true;
}

std::vector<bahamut::protocol::map::GroupMember> MakeMembers(std::size_t count)
{
    std::vector<bahamut::protocol::map::GroupMember> members;
    members.reserve(count);
    for (std::size_t index = 0; index < count; ++index)
    {
        members.push_back(
            bahamut::protocol::map::GroupMember{
                static_cast<std::uint32_t>(0x1000 + index),
                -1,
                static_cast<std::uint32_t>(index),
                index % 2 == 1,
                index % 3 != 0,
                "Member" });
    }

    return members;
}

std::vector<bahamut::protocol::map::GroupHeader> MakeGroups(std::size_t count)
{
    std::vector<bahamut::protocol::map::GroupHeader> groups;
    groups.reserve(count);
    for (std::size_t index = 0; index < count; ++index)
    {
        bahamut::protocol::map::GroupHeader group;
        group.groupId       = 0x1122334455660000 + index;
        group.typeId        = bahamut::protocol::game::support::GROUP_TYPE_PARTY + static_cast<std::uint32_t>(index);
        group.localizedName = -1 + static_cast<std::int32_t>(index);
        group.groupName     = "Group";
        group.memberCount   = static_cast<std::uint32_t>(index);
        groups.push_back(group);
    }

    return groups;
}

TEST_CASE("Group work update packet parses its fields", "[common][group-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        BuildGroupWorkUpdatePacket(0x100, 0x1122334455667788, "contentGroupWork");

    BAHAMUT_REQUIRE(packet.has_value(), "group created packet should build");

    bahamut::protocol::map::GroupWorkUpdatePacketParseResult parsed =
        bahamut::protocol::map::ParseGroupWorkUpdatePacket(*packet);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "group created packet should parse");
    BAHAMUT_REQUIRE(parsed.packet->groupId == 0x1122334455667788, "group created should preserve group id");
    BAHAMUT_REQUIRE(parsed.packet->workString == "contentGroupWork", "group created should preserve work string");
}

TEST_CASE("Group work update packet allows trailing bytes", "[common][group-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        BuildGroupWorkUpdatePacket(0x100, 0x200, "partyGroupWork", true, { 0xAA, 0xBB });

    BAHAMUT_REQUIRE(packet.has_value(), "group created trailing packet should build");

    bahamut::protocol::map::GroupWorkUpdatePacketParseResult parsed =
        bahamut::protocol::map::ParseGroupWorkUpdatePacket(*packet);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "group created should allow trailing bytes");
    BAHAMUT_REQUIRE(parsed.packet->groupId == 0x200, "group created trailing bytes should preserve group id");
    BAHAMUT_REQUIRE(parsed.packet->workString == "partyGroupWork", "group created trailing bytes should preserve work string");
}

TEST_CASE("Group work update packet rejects an invalid shape", "[common][group-packet]")
{
    std::optional<bahamut::protocol::SubPacket> good =
        BuildGroupWorkUpdatePacket(0x100, 0x200, "contentGroupWork");
    std::optional<bahamut::protocol::SubPacket> shortPayload =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::GroupWorkUpdate),
            0x100,
            std::vector<std::uint8_t>(8, 0));
    std::optional<bahamut::protocol::SubPacket> missingTerminator =
        BuildGroupWorkUpdatePacket(0x100, 0x200, "contentGroupWork", false);

    BAHAMUT_REQUIRE((good.has_value() && shortPayload.has_value() && missingTerminator.has_value()), "invalid group created packets should build");

    std::optional<bahamut::protocol::SubPacket> wrongOpcode =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::ActorWorkUpdate),
            0x100,
            good->payload);

    BAHAMUT_REQUIRE(wrongOpcode.has_value(), "wrong opcode group created packet should build");

    bahamut::protocol::map::GroupWorkUpdatePacketParseResult wrongOpcodeResult =
        bahamut::protocol::map::ParseGroupWorkUpdatePacket(*wrongOpcode);
    bahamut::protocol::map::GroupWorkUpdatePacketParseResult shortPayloadResult =
        bahamut::protocol::map::ParseGroupWorkUpdatePacket(*shortPayload);
    bahamut::protocol::map::GroupWorkUpdatePacketParseResult missingTerminatorResult =
        bahamut::protocol::map::ParseGroupWorkUpdatePacket(*missingTerminator);

    BAHAMUT_REQUIRE(!wrongOpcodeResult.Succeeded(), "group created should reject wrong opcode");
    BAHAMUT_REQUIRE(wrongOpcodeResult.error == bahamut::protocol::PacketParseError::InvalidOpcode, "group created should report wrong opcode");
    BAHAMUT_REQUIRE(!shortPayloadResult.Succeeded(), "group created should reject missing work string");
    BAHAMUT_REQUIRE(shortPayloadResult.error == bahamut::protocol::PacketParseError::Incomplete, "group created should report missing work string as incomplete");
    BAHAMUT_REQUIRE(!missingTerminatorResult.Succeeded(), "group created should reject missing terminator");
    BAHAMUT_REQUIRE(missingTerminatorResult.error == bahamut::protocol::PacketParseError::Incomplete, "group created should report missing terminator as incomplete");
}

TEST_CASE("Group header packet builds its shape", "[common][group-packet]")
{
    bahamut::protocol::map::GroupHeader group;
    group.groupId       = 0x1122334455667788;
    group.typeId        = bahamut::protocol::game::support::GROUP_TYPE_PARTY;
    group.localizedName = -1;
    group.groupName     = "Party Alpha";
    group.memberCount   = 1;

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildGroupHeaderPacket(0x100, 23001, 0xAABBCCDD, group, 43);

    BAHAMUT_REQUIRE(packet.has_value(), "GroupHeaderPacket should build");

    BAHAMUT_REQUIRE(HasOpcode(*packet, bahamut::protocol::MapServerOpcode::GroupHeader), "GroupHeaderPacket should preserve opcode");
    BAHAMUT_REQUIRE(packet->header.sourceId == 0x100, "GroupHeaderPacket should preserve source actor");
    BAHAMUT_REQUIRE((packet->gameMessage.has_value() && packet->gameMessage->timestamp == 43), "GroupHeaderPacket should preserve timestamp");
    BAHAMUT_REQUIRE(packet->payload.size() == 0x78, "GroupHeaderPacket should use payload size");
    BAHAMUT_REQUIRE(ReadUInt64At(*packet, 0x00) == 23001, "GroupHeaderPacket should write location code");
    BAHAMUT_REQUIRE(ReadUInt64At(*packet, 0x08) == 0xAABBCCDD, "GroupHeaderPacket should write sequence id");
    BAHAMUT_REQUIRE(ReadUInt64At(*packet, 0x10) == 3, "GroupHeaderPacket should write list control");
    BAHAMUT_REQUIRE(ReadUInt64At(*packet, 0x18) == group.groupId, "GroupHeaderPacket should write first group id");
    BAHAMUT_REQUIRE(ReadUInt64At(*packet, 0x20) == 0, "GroupHeaderPacket should preserve zero list id slot");
    BAHAMUT_REQUIRE(ReadUInt64At(*packet, 0x28) == group.groupId, "GroupHeaderPacket should write final group id");
    BAHAMUT_REQUIRE(ReadUInt32At(*packet, 0x30) == bahamut::protocol::game::support::GROUP_TYPE_PARTY, "GroupHeaderPacket should write type id");
    BAHAMUT_REQUIRE(ReadUInt32At(*packet, 0x40) == 0xFFFFFFFF, "GroupHeaderPacket should write localized name");
    BAHAMUT_REQUIRE(PayloadMatchesString(*packet, 0x44, "Party Alpha"), "GroupHeaderPacket should write group name");
    BAHAMUT_REQUIRE((ReadUInt32At(*packet, 0x64) == 0x6D && ReadUInt32At(*packet, 0x68) == 0x6D && ReadUInt32At(*packet, 0x6C) == 0x6D && ReadUInt32At(*packet, 0x70) == 0x6D), "GroupHeaderPacket should write footer values");
    BAHAMUT_REQUIRE(ReadUInt32At(*packet, 0x74) == 1, "GroupHeaderPacket should write member count");
}

TEST_CASE("Group header packet builds the retail multi-member party shape", "[common][group-packet]")
{
    bahamut::protocol::map::GroupHeader group;
    group.groupId       = 0x1122334455667788;
    group.typeId        = bahamut::protocol::game::support::GROUP_TYPE_PARTY;
    group.localizedName = -1;
    group.groupName     = "Party Alpha";
    group.memberCount   = 3;

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildGroupHeaderPacket(0x100, 23001, 0xAABBCCDD, group, 43);

    BAHAMUT_REQUIRE(packet.has_value(), "retail multi-member GroupHeaderPacket should build");

    BAHAMUT_REQUIRE(HasOpcode(*packet, bahamut::protocol::MapServerOpcode::GroupHeader), "retail multi-member GroupHeaderPacket should preserve opcode");
    BAHAMUT_REQUIRE(packet->payload.size() == 0x78, "retail multi-member GroupHeaderPacket should use payload size");
    BAHAMUT_REQUIRE(ReadUInt64At(*packet, 0x00) == 23001, "retail multi-member GroupHeaderPacket should write location code");
    BAHAMUT_REQUIRE(ReadUInt64At(*packet, 0x08) == 0xAABBCCDD, "retail multi-member GroupHeaderPacket should write sequence id");
    BAHAMUT_REQUIRE(ReadUInt64At(*packet, 0x10) == 0, "retail multi-member GroupHeaderPacket should zero the list control field");
    BAHAMUT_REQUIRE(ReadUInt64At(*packet, 0x18) == 0, "retail multi-member GroupHeaderPacket should zero the duplicate group id field");
    BAHAMUT_REQUIRE(ReadUInt64At(*packet, 0x20) == 0, "retail multi-member GroupHeaderPacket should preserve zero list id slot");
    BAHAMUT_REQUIRE(ReadUInt64At(*packet, 0x28) == group.groupId, "retail multi-member GroupHeaderPacket should write group id");
    BAHAMUT_REQUIRE(ReadUInt32At(*packet, 0x30) == bahamut::protocol::game::support::GROUP_TYPE_PARTY, "retail multi-member GroupHeaderPacket should write type id");
    BAHAMUT_REQUIRE(PayloadMatchesString(*packet, 0x44, "Party Alpha"), "retail multi-member GroupHeaderPacket should write group name");
    BAHAMUT_REQUIRE((ReadUInt32At(*packet, 0x64) == 0x3F3E && ReadUInt32At(*packet, 0x68) == 0x3F3E && ReadUInt32At(*packet, 0x6C) == 0x3F3E && ReadUInt32At(*packet, 0x70) == 0x3F3E), "retail multi-member GroupHeaderPacket should write the retail footer");
    BAHAMUT_REQUIRE(ReadUInt32At(*packet, 0x74) == 3, "retail multi-member GroupHeaderPacket should write member count");
}

TEST_CASE("Group header packet keeps the content shape", "[common][group-packet]")
{
    bahamut::protocol::map::GroupHeader group;
    group.groupId       = 0x3000000000000001ULL;
    group.typeId        = bahamut::protocol::game::support::GROUP_TYPE_CONTENT_GROUP_SIMPLE_CONTENT_GROUP_24B;
    group.localizedName = -1;
    group.groupName     = "Content Group";
    group.memberCount   = 4;

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildGroupHeaderPacket(0x100, 166, 0xAABBCCDD, group, 43);

    BAHAMUT_REQUIRE(packet.has_value(), "content GroupHeaderPacket should build");

    BAHAMUT_REQUIRE(ReadUInt64At(*packet, 0x10) == 3, "content GroupHeaderPacket should keep the list control field");
    BAHAMUT_REQUIRE(ReadUInt64At(*packet, 0x18) == group.groupId, "content GroupHeaderPacket should keep the duplicate group id field");
    BAHAMUT_REQUIRE(ReadUInt64At(*packet, 0x28) == group.groupId, "content GroupHeaderPacket should write group id");
    BAHAMUT_REQUIRE((ReadUInt32At(*packet, 0x64) == 0x6D && ReadUInt32At(*packet, 0x68) == 0x6D && ReadUInt32At(*packet, 0x6C) == 0x6D && ReadUInt32At(*packet, 0x70) == 0x6D), "content GroupHeaderPacket should keep the content footer");
}

TEST_CASE("Group header packet gives each linkshell its own chat token", "[common][group-packet]")
{
    const auto tokens = [](std::uint64_t groupId)
    {
        bahamut::protocol::map::GroupHeader group;
        group.groupId     = groupId;
        group.typeId      = bahamut::protocol::game::support::GROUP_TYPE_LINKSHELL;
        group.memberCount = 2;

        std::optional<bahamut::protocol::SubPacket> packet =
            bahamut::protocol::map::BuildGroupHeaderPacket(0x100, 166, 0xAABBCCDD, group, 43);
        BAHAMUT_REQUIRE(packet.has_value(), "linkshell GroupHeaderPacket should build");
        return std::array<std::uint32_t, 4>{ ReadUInt32At(*packet, 0x64).value_or(0), ReadUInt32At(*packet, 0x68).value_or(0), ReadUInt32At(*packet, 0x6C).value_or(0), ReadUInt32At(*packet, 0x70).value_or(0) };
    };

    CHECK(tokens(0x8000000000000001ULL) == std::array<std::uint32_t, 4>{ 0x80000001U, 0x80000001U, 0x80000001U, 0x80000001U });
    CHECK(tokens(0x8000000000000002ULL) == std::array<std::uint32_t, 4>{ 0x80000002U, 0x80000002U, 0x80000002U, 0x80000002U });
    // 0x6D is the token of every non-linkshell header except a multi-member party.
    CHECK(tokens(0x800000000000006DULL)[0] == 0x8000006DU);
}

TEST_CASE("Group member packets build their shape", "[common][group-packet]")
{
    std::vector<bahamut::protocol::map::GroupMember> members = {
        { 0x100, -1, 0, false, true, "Aldric" },
        { 0x200, 321, 7, true, false, "Second" }
    };

    std::optional<bahamut::protocol::SubPacket> begin =
        bahamut::protocol::map::BuildGroupMembersBeginPacket(
            0x100,
            23001,
            0xAABBCCDD,
            0x1122334455667788,
            static_cast<std::uint32_t>(members.size()),
            44);
    std::optional<bahamut::protocol::SubPacket> body =
        bahamut::protocol::map::BuildGroupMembersX08Packet(
            0x100,
            23001,
            0xAABBCCDD,
            members,
            45);
    std::optional<bahamut::protocol::SubPacket> end =
        bahamut::protocol::map::BuildGroupMembersEndPacket(
            0x100,
            23001,
            0xAABBCCDD,
            0x1122334455667788,
            46);

    BAHAMUT_REQUIRE((begin.has_value() && body.has_value() && end.has_value()), "group member packets should build");

    BAHAMUT_REQUIRE(HasOpcode(*begin, bahamut::protocol::MapServerOpcode::GroupMembersBegin), "GroupMembersBeginPacket should preserve opcode");
    BAHAMUT_REQUIRE(begin->payload.size() == 0x20, "GroupMembersBeginPacket should use payload size");
    BAHAMUT_REQUIRE((ReadUInt64At(*begin, 0x00) == 23001 && ReadUInt64At(*begin, 0x08) == 0xAABBCCDD && ReadUInt64At(*begin, 0x10) == 0x1122334455667788), "GroupMembersBeginPacket should write list header");
    BAHAMUT_REQUIRE(ReadUInt32At(*begin, 0x18) == 2, "GroupMembersBeginPacket should write member count");
    BAHAMUT_REQUIRE(HasOpcode(*body, bahamut::protocol::MapServerOpcode::GroupMembersX08), "GroupMembersX08Packet should preserve opcode");
    BAHAMUT_REQUIRE(body->payload.size() == 0x198, "GroupMembersX08Packet should use payload size");
    BAHAMUT_REQUIRE((ReadUInt64At(*body, 0x00) == 23001 && ReadUInt64At(*body, 0x08) == 0xAABBCCDD), "GroupMembersX08Packet should write list header");
    BAHAMUT_REQUIRE((ReadUInt32At(*body, 0x10) == 0x100 && ReadUInt32At(*body, 0x14) == 0xFFFFFFFF && ReadUInt8At(*body, 0x1C) == 0 && ReadUInt8At(*body, 0x1D) == 1 && PayloadMatchesString(*body, 0x1E, "Aldric")), "GroupMembersX08Packet should write first member row");
    BAHAMUT_REQUIRE((ReadUInt32At(*body, 0x40) == 0x200 && ReadUInt32At(*body, 0x44) == 321 && ReadUInt32At(*body, 0x48) == 7 && ReadUInt8At(*body, 0x4C) == 1 && ReadUInt8At(*body, 0x4D) == 0 && PayloadMatchesString(*body, 0x4E, "Second")), "GroupMembersX08Packet should write second member row");
    BAHAMUT_REQUIRE(ReadUInt32At(*body, 0x190) == 2, "GroupMembersX08Packet should write row count");
    BAHAMUT_REQUIRE(HasOpcode(*end, bahamut::protocol::MapServerOpcode::GroupMembersEnd), "GroupMembersEndPacket should preserve opcode");
    BAHAMUT_REQUIRE(end->payload.size() == 0x18, "GroupMembersEndPacket should use payload size");
    BAHAMUT_REQUIRE((ReadUInt64At(*end, 0x00) == 23001 && ReadUInt64At(*end, 0x08) == 0xAABBCCDD && ReadUInt64At(*end, 0x10) == 0x1122334455667788), "GroupMembersEndPacket should write list header");
}

TEST_CASE("Content member packet builds its shape", "[common][group-packet]")
{
    std::vector<bahamut::protocol::map::GroupMember> members = {
        { 0x100, -1, 0, false, true, "" },
        { 0x200, -1, 0, false, true, "" }
    };

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildContentMembersX08Packet(
            0x100,
            23001,
            0xAABBCCDD,
            members,
            47);

    BAHAMUT_REQUIRE(packet.has_value(), "ContentMembersX08Packet should build");

    BAHAMUT_REQUIRE(HasOpcode(*packet, bahamut::protocol::MapServerOpcode::ContentMembersX08), "ContentMembersX08Packet should preserve opcode");
    BAHAMUT_REQUIRE(packet->header.sourceId == 0x100, "ContentMembersX08Packet should preserve source actor");
    BAHAMUT_REQUIRE((packet->gameMessage.has_value() && packet->gameMessage->timestamp == 47), "ContentMembersX08Packet should preserve timestamp");
    BAHAMUT_REQUIRE(packet->payload.size() == 0x198, "ContentMembersX08Packet should use payload size");
    BAHAMUT_REQUIRE((ReadUInt64At(*packet, 0x00) == 23001 && ReadUInt64At(*packet, 0x08) == 0xAABBCCDD), "ContentMembersX08Packet should write list header");
    BAHAMUT_REQUIRE((ReadUInt32At(*packet, 0x10) == 0x100 && ReadUInt32At(*packet, 0x14) == bahamut::protocol::game::support::kContentMemberLayoutId && ReadUInt32At(*packet, 0x18) == 1), "ContentMembersX08Packet should write first content member row");
    BAHAMUT_REQUIRE((ReadUInt32At(*packet, 0x1C) == 0x200 && ReadUInt32At(*packet, 0x20) == bahamut::protocol::game::support::kContentMemberLayoutId && ReadUInt32At(*packet, 0x24) == 1), "ContentMembersX08Packet should write second content member row");
    BAHAMUT_REQUIRE(ReadUInt32At(*packet, 0x70) == 2, "ContentMembersX08Packet should write row count");
}

TEST_CASE("Create named group packets build their shape", "[common][group-packet]")
{
    bahamut::protocol::map::GroupHeader singleGroup;
    singleGroup.groupId       = 0x1122334455667788;
    singleGroup.typeId        = bahamut::protocol::game::support::GROUP_TYPE_LINKSHELL;
    singleGroup.localizedName = 73;
    singleGroup.groupName     = "Named Linkshell";

    std::vector<bahamut::protocol::map::GroupHeader> groups = MakeGroups(10);
    groups[1].groupName                                     = "Second";
    groups[7].groupName                                     = "Eighth";
    groups[8].groupName                                     = "Ignored";

    std::optional<bahamut::protocol::SubPacket> single =
        bahamut::protocol::map::BuildCreateNamedGroupPacket(0x100, singleGroup, 54);
    std::optional<bahamut::protocol::SubPacket> multiple =
        bahamut::protocol::map::BuildCreateNamedGroupMultiplePacket(0x100, groups, 55);

    BAHAMUT_REQUIRE((single.has_value() && multiple.has_value()), "CreateNamedGroup packets should build");

    BAHAMUT_REQUIRE(HasOpcode(*single, bahamut::protocol::MapServerOpcode::CreateNamedGroup), "CreateNamedGroup should preserve opcode");
    BAHAMUT_REQUIRE(single->header.sourceId == 0x100, "CreateNamedGroup should preserve source actor");
    BAHAMUT_REQUIRE((single->gameMessage.has_value() && single->gameMessage->timestamp == 54), "CreateNamedGroup should preserve timestamp");
    BAHAMUT_REQUIRE(single->payload.size() == 0x40, "CreateNamedGroup should use payload size");
    BAHAMUT_REQUIRE(ReadUInt64At(*single, 0x00) == 0x1122334455667788, "CreateNamedGroup should write group id");
    BAHAMUT_REQUIRE(ReadUInt32At(*single, 0x08) == bahamut::protocol::game::support::GROUP_TYPE_LINKSHELL, "CreateNamedGroup should write type id");
    BAHAMUT_REQUIRE(ReadUInt32At(*single, 0x0C) == 73, "CreateNamedGroup should write localized name");
    BAHAMUT_REQUIRE((ReadUInt8At(*single, 0x10) == 0x1C && ReadUInt8At(*single, 0x11) == 0x12), "CreateNamedGroup should write footer");
    BAHAMUT_REQUIRE(PayloadMatchesString(*single, 0x20, "Named Linkshell"), "CreateNamedGroup should write name");
    BAHAMUT_REQUIRE(HasOpcode(*multiple, bahamut::protocol::MapServerOpcode::CreateNamedGroupMultiple), "CreateNamedGroupMultiple should preserve opcode");
    BAHAMUT_REQUIRE(multiple->payload.size() == 0x208, "CreateNamedGroupMultiple should use payload size");
    BAHAMUT_REQUIRE(ReadUInt64At(*multiple, 0x00) == groups[0].groupId, "CreateNamedGroupMultiple should write first group id");
    BAHAMUT_REQUIRE(PayloadMatchesString(*multiple, 0x20, "Group"), "CreateNamedGroupMultiple should write first group name");
    BAHAMUT_REQUIRE(ReadUInt64At(*multiple, 0x40) == groups[1].groupId, "CreateNamedGroupMultiple should write second group id");
    BAHAMUT_REQUIRE(PayloadMatchesString(*multiple, 0x60, "Second"), "CreateNamedGroupMultiple should write second group name");
    BAHAMUT_REQUIRE(ReadUInt64At(*multiple, 0x1C0) == groups[7].groupId, "CreateNamedGroupMultiple should write eighth group id");
    BAHAMUT_REQUIRE(PayloadMatchesString(*multiple, 0x1E0, "Eighth"), "CreateNamedGroupMultiple should write eighth group name");
    BAHAMUT_REQUIRE(ReadUInt8At(*multiple, 0x200) == 8, "CreateNamedGroupMultiple should cap and write count");
}

TEST_CASE("Large group member packets build their shape", "[common][group-packet]")
{
    std::vector<bahamut::protocol::map::GroupMember> members = MakeMembers(70);

    std::optional<bahamut::protocol::SubPacket> x16 =
        bahamut::protocol::map::BuildGroupMembersX16Packet(
            0x100,
            23001,
            0xAABBCCDD,
            members,
            48);
    std::optional<bahamut::protocol::SubPacket> x32 =
        bahamut::protocol::map::BuildGroupMembersX32Packet(
            0x100,
            23001,
            0xAABBCCDD,
            members,
            49);
    std::optional<bahamut::protocol::SubPacket> x64 =
        bahamut::protocol::map::BuildGroupMembersX64Packet(
            0x100,
            23001,
            0xAABBCCDD,
            members,
            50);

    BAHAMUT_REQUIRE((x16.has_value() && x32.has_value() && x64.has_value()), "large group member packets should build");

    BAHAMUT_REQUIRE(HasOpcode(*x16, bahamut::protocol::MapServerOpcode::GroupMembersX16), "GroupMembersX16Packet should preserve opcode");
    BAHAMUT_REQUIRE(x16->payload.size() == 0x310, "GroupMembersX16Packet should use payload size");
    BAHAMUT_REQUIRE((ReadUInt64At(*x16, 0x00) == 23001 && ReadUInt64At(*x16, 0x08) == 0xAABBCCDD), "GroupMembersX16Packet should write list header");
    BAHAMUT_REQUIRE((ReadUInt32At(*x16, 0x10) == 0x1000 && ReadUInt32At(*x16, 0x10 + (15 * 0x30)) == 0x100F && ReadUInt32At(*x16, 0x18 + (15 * 0x30)) == 15), "GroupMembersX16Packet should write sixteen rows");
    BAHAMUT_REQUIRE(HasOpcode(*x32, bahamut::protocol::MapServerOpcode::GroupMembersX32), "GroupMembersX32Packet should preserve opcode");
    BAHAMUT_REQUIRE(x32->payload.size() == 0x610, "GroupMembersX32Packet should use payload size");
    BAHAMUT_REQUIRE((ReadUInt32At(*x32, 0x10 + (31 * 0x30)) == 0x101F && ReadUInt32At(*x32, 0x18 + (31 * 0x30)) == 31), "GroupMembersX32Packet should write thirty-two rows");
    BAHAMUT_REQUIRE(HasOpcode(*x64, bahamut::protocol::MapServerOpcode::GroupMembersX64), "GroupMembersX64Packet should preserve opcode");
    BAHAMUT_REQUIRE(x64->payload.size() == 0xC10, "GroupMembersX64Packet should use payload size");
    BAHAMUT_REQUIRE((ReadUInt32At(*x64, 0x10 + (63 * 0x30)) == 0x103F && ReadUInt32At(*x64, 0x18 + (63 * 0x30)) == 63), "GroupMembersX64Packet should write sixty-four rows");
}

TEST_CASE("Large content member packets build their shape", "[common][group-packet]")
{
    std::vector<bahamut::protocol::map::GroupMember> members = MakeMembers(70);

    std::optional<bahamut::protocol::SubPacket> x16 =
        bahamut::protocol::map::BuildContentMembersX16Packet(
            0x100,
            23001,
            0xAABBCCDD,
            members,
            51);
    std::optional<bahamut::protocol::SubPacket> x32 =
        bahamut::protocol::map::BuildContentMembersX32Packet(
            0x100,
            23001,
            0xAABBCCDD,
            members,
            52);
    std::optional<bahamut::protocol::SubPacket> x64 =
        bahamut::protocol::map::BuildContentMembersX64Packet(
            0x100,
            23001,
            0xAABBCCDD,
            members,
            53);

    BAHAMUT_REQUIRE((x16.has_value() && x32.has_value() && x64.has_value()), "large content member packets should build");

    BAHAMUT_REQUIRE(HasOpcode(*x16, bahamut::protocol::MapServerOpcode::ContentMembersX16), "ContentMembersX16Packet should preserve opcode");
    BAHAMUT_REQUIRE(x16->payload.size() == 0xD0, "ContentMembersX16Packet should use payload size");
    BAHAMUT_REQUIRE((ReadUInt32At(*x16, 0x10) == 0x1000 && ReadUInt32At(*x16, 0x14) == bahamut::protocol::game::support::kContentMemberLayoutId && ReadUInt32At(*x16, 0x10 + (15 * 0x0C)) == 0x100F), "ContentMembersX16Packet should write sixteen content rows");
    BAHAMUT_REQUIRE(HasOpcode(*x32, bahamut::protocol::MapServerOpcode::ContentMembersX32), "ContentMembersX32Packet should preserve opcode");
    BAHAMUT_REQUIRE(x32->payload.size() == 0x190, "ContentMembersX32Packet should use payload size");
    BAHAMUT_REQUIRE(ReadUInt32At(*x32, 0x10 + (31 * 0x0C)) == 0x101F, "ContentMembersX32Packet should write thirty-two content rows");
    BAHAMUT_REQUIRE(HasOpcode(*x64, bahamut::protocol::MapServerOpcode::ContentMembersX64), "ContentMembersX64Packet should preserve opcode");
    BAHAMUT_REQUIRE(x64->payload.size() == 0x310, "ContentMembersX64Packet should use payload size");
    BAHAMUT_REQUIRE(ReadUInt32At(*x64, 0x10 + (63 * 0x0C)) == 0x103F, "ContentMembersX64Packet should write sixty-four content rows");
}

TEST_CASE("Delete group packet builds its shape", "[common][group-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildDeleteGroupPacket(
            0x100,
            0x1122334455667788,
            48);

    BAHAMUT_REQUIRE(packet.has_value(), "DeleteGroupPacket should build");

    BAHAMUT_REQUIRE(HasOpcode(*packet, bahamut::protocol::MapServerOpcode::DeleteGroup), "DeleteGroupPacket should preserve opcode");
    BAHAMUT_REQUIRE(packet->header.sourceId == 0x100, "DeleteGroupPacket should preserve source actor");
    BAHAMUT_REQUIRE((packet->gameMessage.has_value() && packet->gameMessage->timestamp == 48), "DeleteGroupPacket should preserve timestamp");
    BAHAMUT_REQUIRE(packet->payload.size() == 0x20, "DeleteGroupPacket should use payload size");
    BAHAMUT_REQUIRE(ReadUInt64At(*packet, 0x00) == 3, "DeleteGroupPacket should write control value");
    BAHAMUT_REQUIRE(ReadUInt64At(*packet, 0x08) == 0x1122334455667788, "DeleteGroupPacket should write first group id");
    BAHAMUT_REQUIRE(ReadUInt64At(*packet, 0x10) == 0, "DeleteGroupPacket should preserve zero list slot");
    BAHAMUT_REQUIRE(ReadUInt64At(*packet, 0x18) == 0x1122334455667788, "DeleteGroupPacket should write final group id");
}

TEST_CASE("Synch group work values packet builds its shape", "[common][group-packet]")
{
    const std::uint32_t hostPropertyId =
        bahamut::hash::MurmurHash2("work._globalTemp.host");
    const std::uint32_t commandPropertyId =
        bahamut::hash::MurmurHash2("work._globalTemp.variableCommand");
    const std::uint32_t contentPropertyId =
        bahamut::hash::MurmurHash2("contentGroupWork.property[0]");

    std::vector<bahamut::protocol::map::GroupWorkValue> values = {
        bahamut::protocol::map::MakeGroupWorkUInt64(hostPropertyId, 0x1111222233334444),
        bahamut::protocol::map::MakeGroupWorkUInt32(commandPropertyId, 30001),
        bahamut::protocol::map::MakeGroupWorkByte(contentPropertyId, 1)
    };

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSynchGroupWorkValuesPacket(
            0x100,
            0xAABBCCDDEEFF0011,
            "/_init",
            values,
            false,
            49);

    BAHAMUT_REQUIRE(packet.has_value(), "SynchGroupWorkValuesPacket should build");

    BAHAMUT_REQUIRE(HasOpcode(*packet, bahamut::protocol::MapServerOpcode::SynchGroupWorkValues), "SynchGroupWorkValuesPacket should preserve opcode");
    BAHAMUT_REQUIRE(packet->header.sourceId == 0x100, "SynchGroupWorkValuesPacket should preserve source actor");
    BAHAMUT_REQUIRE((packet->gameMessage.has_value() && packet->gameMessage->timestamp == 49), "SynchGroupWorkValuesPacket should preserve timestamp");
    BAHAMUT_REQUIRE(packet->payload.size() == 0x90, "SynchGroupWorkValuesPacket should use payload size");
    BAHAMUT_REQUIRE(ReadUInt64At(*packet, 0x00) == 0xAABBCCDDEEFF0011, "SynchGroupWorkValuesPacket should write group id");
    BAHAMUT_REQUIRE(ReadUInt8At(*packet, 0x08) == 0x23, "SynchGroupWorkValuesPacket should write running byte total");
    BAHAMUT_REQUIRE((ReadUInt8At(*packet, 0x09) == 8 && ReadUInt32At(*packet, 0x0A) == hostPropertyId && ReadUInt64At(*packet, 0x0E) == 0x1111222233334444), "SynchGroupWorkValuesPacket should write UInt64 property");
    BAHAMUT_REQUIRE((ReadUInt8At(*packet, 0x16) == 4 && ReadUInt32At(*packet, 0x17) == commandPropertyId && ReadUInt32At(*packet, 0x1B) == 30001), "SynchGroupWorkValuesPacket should write UInt32 property");
    BAHAMUT_REQUIRE((ReadUInt8At(*packet, 0x1F) == 1 && ReadUInt32At(*packet, 0x20) == contentPropertyId && ReadUInt8At(*packet, 0x24) == 1), "SynchGroupWorkValuesPacket should write byte property");
    BAHAMUT_REQUIRE(ReadUInt8At(*packet, 0x25) == 0x88, "SynchGroupWorkValuesPacket should write final target marker");
    BAHAMUT_REQUIRE(PayloadMatchesString(*packet, 0x26, "/_init"), "SynchGroupWorkValuesPacket should write target");
}

TEST_CASE("Synch group work values packet builds the content group init shape", "[common][group-packet]")
{
    const std::uint32_t directorPropertyId =
        bahamut::hash::MurmurHash2("contentGroupWork._globalTemp.director");
    const std::uint32_t readyPropertyId =
        bahamut::hash::MurmurHash2("contentGroupWork.property[0]");
    const std::uint32_t directorActorId = 0x65300003;
    const std::uint64_t directorValue =
        static_cast<std::uint64_t>(directorActorId) << 32;

    std::vector<bahamut::protocol::map::GroupWorkValue> values = {
        bahamut::protocol::map::MakeGroupWorkUInt64(directorPropertyId, directorValue),
        bahamut::protocol::map::MakeGroupWorkByte(readyPropertyId, 1)
    };

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSynchGroupWorkValuesPacket(
            0x100,
            0x3000000000000001ULL,
            "/_init",
            values,
            false,
            50);

    BAHAMUT_REQUIRE(packet.has_value(), "content group init work values should build");

    BAHAMUT_REQUIRE(HasOpcode(*packet, bahamut::protocol::MapServerOpcode::SynchGroupWorkValues), "content group init should use SynchGroupWorkValues");
    BAHAMUT_REQUIRE(packet->payload.size() == 0x90, "content group init should use payload size");
    BAHAMUT_REQUIRE(ReadUInt64At(*packet, 0x00) == 0x3000000000000001ULL, "content group init should write content group id");
    BAHAMUT_REQUIRE(ReadUInt8At(*packet, 0x08) == 0x1A, "content group init should write running byte total");
    BAHAMUT_REQUIRE((ReadUInt8At(*packet, 0x09) == 8 && ReadUInt32At(*packet, 0x0A) == directorPropertyId && ReadUInt64At(*packet, 0x0E) == directorValue), "content group init should write director as Long");
    BAHAMUT_REQUIRE((ReadUInt8At(*packet, 0x16) == 1 && ReadUInt32At(*packet, 0x17) == readyPropertyId && ReadUInt8At(*packet, 0x1B) == 1), "content group init should write ready property as Byte");
    BAHAMUT_REQUIRE(ReadUInt8At(*packet, 0x1C) == 0x88, "content group init should write target marker");
    BAHAMUT_REQUIRE(PayloadMatchesString(*packet, 0x1D, "/_init"), "content group init should write target");
}

TEST_CASE("Synch group work values packet bounds the chunk payload", "[common][group-packet]")
{
    std::vector<bahamut::protocol::map::GroupWorkValue> fittingValues;
    std::vector<bahamut::protocol::map::GroupWorkValue> oversizedValues;
    for (std::uint32_t index = 0; index < 9; ++index)
    {
        fittingValues.push_back(
            bahamut::protocol::map::MakeGroupWorkUInt64(0x1000 + index, index));
    }
    for (std::uint32_t index = 0; index < 10; ++index)
    {
        oversizedValues.push_back(
            bahamut::protocol::map::MakeGroupWorkUInt64(0x2000 + index, index));
    }

    std::optional<bahamut::protocol::SubPacket> fitting =
        bahamut::protocol::map::BuildSynchGroupWorkValuesPacket(
            0x100,
            0xAABBCCDDEEFF0011,
            "/_init",
            fittingValues,
            true,
            50);
    std::optional<bahamut::protocol::SubPacket> oversized =
        bahamut::protocol::map::BuildSynchGroupWorkValuesPacket(
            0x100,
            0xAABBCCDDEEFF0011,
            "/_init",
            oversizedValues,
            false,
            51);

    BAHAMUT_REQUIRE(fitting.has_value(), "SynchGroupWorkValuesPacket fitting chunk should build");

    BAHAMUT_REQUIRE(!oversized.has_value(), "SynchGroupWorkValuesPacket should reject values that exceed one packet");
    BAHAMUT_REQUIRE((ReadUInt8At(*fitting, 0x08) == 0x75 && ReadUInt8At(*fitting, 0x7E) == 0), "SynchGroupWorkValuesPacket isMore should end after nine UInt64 values without a target");
}

TEST_CASE("Unknown 0x18A packet builds its shape", "[common][group-packet]")
{
    std::optional<bahamut::protocol::SubPacket> active =
        bahamut::protocol::map::BuildUnknown0x18APacket(
            0x100,
            0x1122334455667788,
            54);
    std::optional<bahamut::protocol::SubPacket> inactive =
        bahamut::protocol::map::BuildUnknown0x18APacket(
            0x100,
            0,
            55);

    BAHAMUT_REQUIRE((active.has_value() && inactive.has_value()), "Unknown0x18APacket should build");

    BAHAMUT_REQUIRE(HasOpcode(*active, bahamut::protocol::MapServerOpcode::Unknown0x18A), "Unknown0x18APacket should preserve opcode");
    BAHAMUT_REQUIRE(active->header.subpacketSize == 0x98, "Unknown0x18APacket should preserve wire size");
    BAHAMUT_REQUIRE(active->header.sourceId == 0x100, "Unknown0x18APacket should preserve source actor");
    BAHAMUT_REQUIRE((active->gameMessage.has_value() && active->gameMessage->timestamp == 54), "Unknown0x18APacket should preserve timestamp");
    BAHAMUT_REQUIRE(active->payload.size() == 0x78, "Unknown0x18APacket should use payload size");
    BAHAMUT_REQUIRE(ReadUInt64At(*active, 0x00) == 0x1122334455667788, "Unknown0x18APacket should preserve Bahamut group projection");
    BAHAMUT_REQUIRE(ReadUInt32At(*active, 0x40) == bahamut::protocol::game::support::GROUP_TYPE_LINKSHELL, "Unknown0x18APacket should preserve Bahamut group type projection");
    BAHAMUT_REQUIRE(ReadUInt32At(*active, 0x60) == 1, "Unknown0x18APacket should preserve Bahamut active index projection");
    BAHAMUT_REQUIRE(HasOpcode(*inactive, bahamut::protocol::MapServerOpcode::Unknown0x18A), "inactive Unknown0x18APacket should preserve opcode");
    BAHAMUT_REQUIRE(ReadUInt64At(*inactive, 0x00) == 0, "inactive Unknown0x18APacket should clear Bahamut group projection");
    BAHAMUT_REQUIRE(ReadUInt32At(*inactive, 0x60) == 0, "inactive Unknown0x18APacket should clear Bahamut active index projection");
}

TEST_CASE("Party map marker update packet builds the login shape", "[common][group-packet]")
{
    constexpr std::uint64_t                                   kGroupId = 0x80000000000F41E1ULL;
    const std::vector<bahamut::protocol::map::PartyMapMarker> markers  = {
        bahamut::protocol::map::PartyMapMarker{
            0x100,
            0x55AA,
            1.25F,
            -2.5F,
            3.75F,
            0.5F }
    };

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildPartyMapMarkerUpdatePacket(
            0x100,
            kGroupId,
            bahamut::protocol::game::support::GROUP_TYPE_PARTY,
            markers,
            77);

    BAHAMUT_REQUIRE(packet.has_value(), "PartyMapMarkerUpdatePacket should build");

    BAHAMUT_REQUIRE(HasOpcode(*packet, bahamut::protocol::MapServerOpcode::PartyMapMarkerUpdate), "PartyMapMarkerUpdatePacket should preserve opcode");
    BAHAMUT_REQUIRE(packet->header.subpacketSize == 0x2B8, "PartyMapMarkerUpdatePacket should preserve retail wire size");
    BAHAMUT_REQUIRE(packet->header.sourceId == 0x100, "PartyMapMarkerUpdatePacket should preserve source actor");
    BAHAMUT_REQUIRE((packet->gameMessage.has_value() && packet->gameMessage->timestamp == 77), "PartyMapMarkerUpdatePacket should preserve timestamp");
    BAHAMUT_REQUIRE(packet->payload.size() == 0x298, "PartyMapMarkerUpdatePacket should use retail payload size");
    BAHAMUT_REQUIRE(ReadUInt64At(*packet, 0x00) == kGroupId, "PartyMapMarkerUpdatePacket should write group id");
    BAHAMUT_REQUIRE(ReadUInt32At(*packet, 0x08) == bahamut::protocol::game::support::GROUP_TYPE_PARTY, "PartyMapMarkerUpdatePacket should write party group type");
    BAHAMUT_REQUIRE(ReadUInt32At(*packet, 0x10) == 0x100, "PartyMapMarkerUpdatePacket should write player marker actor");
    BAHAMUT_REQUIRE(ReadUInt32At(*packet, 0x14) == 0, "PartyMapMarkerUpdatePacket should leave marker pad zero");
    BAHAMUT_REQUIRE(ReadUInt32At(*packet, 0x18) == 0x55AA, "PartyMapMarkerUpdatePacket should write marker unknown");
    BAHAMUT_REQUIRE(ReadUInt64At(*packet, 0x1C) == 0, "PartyMapMarkerUpdatePacket should leave marker long pad zero");
    BAHAMUT_REQUIRE(ReadFloat32At(*packet, 0x24) == 1.25F, "PartyMapMarkerUpdatePacket should write marker x");
    BAHAMUT_REQUIRE(ReadFloat32At(*packet, 0x28) == -2.5F, "PartyMapMarkerUpdatePacket should write marker y");
    BAHAMUT_REQUIRE(ReadFloat32At(*packet, 0x2C) == 3.75F, "PartyMapMarkerUpdatePacket should write marker z");
    BAHAMUT_REQUIRE(ReadFloat32At(*packet, 0x30) == 0.5F, "PartyMapMarkerUpdatePacket should write marker orientation");
    BAHAMUT_REQUIRE(ReadUInt32At(*packet, 0x34) == 0, "PartyMapMarkerUpdatePacket should leave marker tail pad zero");
    BAHAMUT_REQUIRE(ReadUInt32At(*packet, 0x290) == 1, "PartyMapMarkerUpdatePacket should write marker count");
}

TEST_CASE("Party map marker update packet caps the markers", "[common][group-packet]")
{
    std::vector<bahamut::protocol::map::PartyMapMarker> markers;
    markers.reserve(20);
    for (std::uint32_t index = 0; index < 20; ++index)
    {
        bahamut::protocol::map::PartyMapMarker marker;
        marker.playerId = 0x2000 + index;
        marker.x        = static_cast<float>(index);
        markers.push_back(marker);
    }

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildPartyMapMarkerUpdatePacket(
            0x100,
            0x1234,
            bahamut::protocol::game::support::GROUP_TYPE_PARTY,
            markers);

    BAHAMUT_REQUIRE(packet.has_value(), "PartyMapMarkerUpdatePacket capped packet should build");

    constexpr std::size_t kLastMarkerOffset = 0x10 + (15 * 0x28);
    BAHAMUT_REQUIRE(ReadUInt32At(*packet, 0x290) == bahamut::protocol::map::kPartyMapMarkerMaxCount, "PartyMapMarkerUpdatePacket should cap marker count at sixteen");
    BAHAMUT_REQUIRE(ReadUInt32At(*packet, kLastMarkerOffset) == 0x200F, "PartyMapMarkerUpdatePacket should keep the sixteenth marker");
    BAHAMUT_REQUIRE(ReadFloat32At(*packet, kLastMarkerOffset + 0x14) == 15.0F, "PartyMapMarkerUpdatePacket should write the sixteenth marker payload");
}

TEST_CASE("Set group layout id packet builds the login shape", "[common][group-packet]")
{
    constexpr std::uint64_t                     kGroupId = 0x80000000000F41E1ULL;
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetGroupLayoutIdPacket(
            0x100,
            kGroupId,
            0x200,
            bahamut::protocol::game::support::kGroupLayoutPlayerDisplayNameId,
            0,
            1,
            "Aldric",
            78);

    BAHAMUT_REQUIRE(packet.has_value(), "SetGroupLayoutIdPacket should build");

    BAHAMUT_REQUIRE(HasOpcode(*packet, bahamut::protocol::MapServerOpcode::SetGroupLayoutId), "SetGroupLayoutIdPacket should preserve opcode");
    BAHAMUT_REQUIRE(packet->header.subpacketSize == 0x58, "SetGroupLayoutIdPacket should preserve retail wire size");
    BAHAMUT_REQUIRE(packet->header.sourceId == 0x100, "SetGroupLayoutIdPacket should preserve source actor");
    BAHAMUT_REQUIRE((packet->gameMessage.has_value() && packet->gameMessage->timestamp == 78), "SetGroupLayoutIdPacket should preserve timestamp");
    BAHAMUT_REQUIRE(packet->payload.size() == 0x38, "SetGroupLayoutIdPacket should use retail payload size");
    BAHAMUT_REQUIRE(ReadUInt64At(*packet, 0x00) == kGroupId, "SetGroupLayoutIdPacket should write group id");
    BAHAMUT_REQUIRE(ReadUInt32At(*packet, 0x08) == 0x200, "SetGroupLayoutIdPacket should write member actor");
    BAHAMUT_REQUIRE(ReadUInt32At(*packet, 0x0C) == bahamut::protocol::game::support::kGroupLayoutPlayerDisplayNameId, "SetGroupLayoutIdPacket should write player display-name id");
    BAHAMUT_REQUIRE(ReadUInt32At(*packet, 0x10) == 0, "SetGroupLayoutIdPacket should write default layout id");
    BAHAMUT_REQUIRE(ReadUInt8At(*packet, 0x14) == 1, "SetGroupLayoutIdPacket should write online state");
    BAHAMUT_REQUIRE(ReadUInt8At(*packet, 0x15) == 1, "SetGroupLayoutIdPacket should write ready flag");
    BAHAMUT_REQUIRE(PayloadMatchesString(*packet, 0x16, "Aldric"), "SetGroupLayoutIdPacket should write player name");

    const auto overlong = bahamut::protocol::map::BuildSetGroupLayoutIdPacket(
        0x100,
        kGroupId,
        0x200,
        bahamut::protocol::game::support::kGroupLayoutPlayerDisplayNameId,
        0,
        1,
        std::string(0x40, 'a'),
        78);
    BAHAMUT_REQUIRE((overlong.has_value() && ReadUInt8At(*overlong, 0x36) == 'a' && ReadUInt8At(*overlong, 0x37) == 0), "SetGroupLayoutIdPacket should keep a NUL after a long name");
}

} // namespace
