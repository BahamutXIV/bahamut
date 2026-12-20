#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "group/world_group_cache.h"
#include "harness/packet_opcode.h"
#include "harness/require.h"
#include "harness/sub_packet_read.h"
#include "hash/murmur2.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/s2c/0x0143_delete_group.h"
#include "protocol/game/s2c/0x017a_synch_group_work_values.h"
#include "protocol/game/s2c/0x017c_group_header.h"
#include "protocol/game/s2c/0x0188_create_named_group.h"
#include "protocol/game/s2c/0x0189_create_named_group_multiple.h"
#include "protocol/game/s2c/group_members.h"
#include "protocol/game/support/group_wire.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"

namespace
{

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
                static_cast<std::uint32_t>(0x2000 + index),
                -1,
                static_cast<std::uint32_t>(index),
                index % 2 == 0,
                true,
                "Member" });
    }

    return members;
}

TEST_CASE("World group roster cache builds the roster packet sequence", "[world][world-group-cache]")
{
    std::vector<bahamut::protocol::map::GroupMember> members = MakeMembers(18);

    bahamut::world::WorldGroupRosterCache cache;
    cache.playerActorId       = 0x4200;
    cache.locationCode        = 23001;
    cache.sequenceId          = 0x1122334455667788;
    cache.group.groupId       = 0xAABBCCDDEEFF0011;
    cache.group.typeId        = bahamut::protocol::game::support::GROUP_TYPE_LINKSHELL;
    cache.group.localizedName = -1;
    cache.group.groupName     = "World Linkshell";
    cache.group.memberCount   = static_cast<std::uint32_t>(members.size());
    cache.members             = members;

    std::optional<std::vector<bahamut::protocol::SubPacket>> packets =
        bahamut::world::BuildWorldGroupRosterPackets(cache, 77);

    BAHAMUT_REQUIRE(packets.has_value(), "world group roster packets should build");
    BAHAMUT_REQUIRE(packets->size() == 5, "world group roster should emit header, begin, X16, X08, and end");

    const bahamut::protocol::SubPacket& header = (*packets)[0];
    const bahamut::protocol::SubPacket& begin  = (*packets)[1];
    const bahamut::protocol::SubPacket& x16    = (*packets)[2];
    const bahamut::protocol::SubPacket& x08    = (*packets)[3];
    const bahamut::protocol::SubPacket& end    = (*packets)[4];

    BAHAMUT_REQUIRE(HasOpcode(header, bahamut::protocol::MapServerOpcode::GroupHeader), "world roster should start with GroupHeaderPacket");
    BAHAMUT_REQUIRE(header.header.sourceId == 0x4200, "world roster header should preserve player actor id");
    BAHAMUT_REQUIRE((header.gameMessage.has_value() && header.gameMessage->timestamp == 77), "world roster header should preserve timestamp");
    BAHAMUT_REQUIRE(ReadUInt64At(header, 0x00) == 23001, "world roster header should write location code");
    BAHAMUT_REQUIRE(ReadUInt64At(header, 0x08) == 0x1122334455667788, "world roster header should write sequence id");
    BAHAMUT_REQUIRE(ReadUInt64At(header, 0x18) == 0xAABBCCDDEEFF0011, "world roster header should write group id");
    BAHAMUT_REQUIRE(ReadUInt32At(header, 0x30) == bahamut::protocol::game::support::GROUP_TYPE_LINKSHELL, "world roster header should write group type");
    BAHAMUT_REQUIRE(PayloadMatchesString(header, 0x44, "World Linkshell"), "world roster header should write group name");
    BAHAMUT_REQUIRE(ReadUInt32At(header, 0x74) == members.size(), "world roster header should write member count");
    BAHAMUT_REQUIRE(HasOpcode(begin, bahamut::protocol::MapServerOpcode::GroupMembersBegin), "world roster should emit GroupMembersBegin after the header");
    BAHAMUT_REQUIRE(ReadUInt64At(begin, 0x10) == 0xAABBCCDDEEFF0011, "world roster begin should write group id");
    BAHAMUT_REQUIRE(ReadUInt32At(begin, 0x18) == members.size(), "world roster begin should write member count");
    BAHAMUT_REQUIRE(HasOpcode(x16, bahamut::protocol::MapServerOpcode::GroupMembersX16), "world roster should use an X16 member packet first");
    BAHAMUT_REQUIRE(ReadUInt32At(x16, 0x10) == 0x2000, "world roster X16 should write first member actor id");
    BAHAMUT_REQUIRE(ReadUInt32At(x16, 0x10 + (15 * 0x30)) == 0x200F, "world roster X16 should write the sixteenth member");
    BAHAMUT_REQUIRE(HasOpcode(x08, bahamut::protocol::MapServerOpcode::GroupMembersX08), "world roster should use an X08 tail member packet");
    BAHAMUT_REQUIRE(ReadUInt32At(x08, 0x10) == 0x2010, "world roster X08 should continue member offset");
    BAHAMUT_REQUIRE(ReadUInt32At(x08, 0x10 + (8 * 0x30)) == 2, "world roster X08 should write tail count");
    BAHAMUT_REQUIRE(HasOpcode(end, bahamut::protocol::MapServerOpcode::GroupMembersEnd), "world roster should end with GroupMembersEndPacket");
    BAHAMUT_REQUIRE(ReadUInt64At(end, 0x10) == 0xAABBCCDDEEFF0011, "world roster end should write group id");
}

TEST_CASE("World party singleton roster snapshot builds a one-member roster", "[world][world-group-cache]")
{
    bahamut::world::WorldGroupRosterCache cache;
    cache.playerActorId       = 4200;
    cache.locationCode        = 166;
    cache.sequenceId          = 0;
    cache.group.groupId       = 1;
    cache.group.typeId        = bahamut::protocol::game::support::GROUP_TYPE_PARTY;
    cache.group.localizedName = -1;
    cache.group.memberCount   = 1;
    cache.members             = {
        bahamut::protocol::map::GroupMember{ 4200, -1, 0, false, true, "Bahamut Solo" }
    };

    std::optional<std::vector<bahamut::protocol::SubPacket>> packets =
        bahamut::world::BuildWorldGroupRosterPackets(cache, 78);
    BAHAMUT_REQUIRE(packets.has_value(), "singleton party roster should build");
    BAHAMUT_REQUIRE(packets->size() == 4, "singleton party roster should emit header, begin, X08, end");

    const bahamut::protocol::SubPacket& header  = (*packets)[0];
    const bahamut::protocol::SubPacket& begin   = (*packets)[1];
    const bahamut::protocol::SubPacket& members = (*packets)[2];
    const bahamut::protocol::SubPacket& end     = (*packets)[3];

    BAHAMUT_REQUIRE(HasOpcode(header, bahamut::protocol::MapServerOpcode::GroupHeader), "singleton party roster should start with GroupHeader");
    BAHAMUT_REQUIRE(ReadUInt64At(header, 0x18) == 1, "singleton party roster should write party group id");
    BAHAMUT_REQUIRE(ReadUInt32At(header, 0x30) == bahamut::protocol::game::support::GROUP_TYPE_PARTY, "singleton party roster should write party type");
    BAHAMUT_REQUIRE(ReadUInt32At(header, 0x74) == 1, "singleton party roster should write one member");
    BAHAMUT_REQUIRE(HasOpcode(begin, bahamut::protocol::MapServerOpcode::GroupMembersBegin), "singleton party roster should emit GroupMembersBegin after the header");
    BAHAMUT_REQUIRE(ReadUInt32At(begin, 0x18) == 1, "singleton party begin should write one member");
    BAHAMUT_REQUIRE(HasOpcode(members, bahamut::protocol::MapServerOpcode::GroupMembersX08), "singleton party roster should use X08 member packet");
    BAHAMUT_REQUIRE(ReadUInt32At(members, 0x10) == 4200, "singleton party member packet should write actor id");
    BAHAMUT_REQUIRE(PayloadMatchesString(members, 0x10 + 0x0E, "Bahamut Solo"), "singleton party member packet should write actor name");
    BAHAMUT_REQUIRE(ReadUInt32At(members, 0x10 + (8 * 0x30)) == 1, "singleton party X08 packet should write row count");
    BAHAMUT_REQUIRE(HasOpcode(end, bahamut::protocol::MapServerOpcode::GroupMembersEnd), "singleton party roster should end with GroupMembersEnd");
}

TEST_CASE("World party owner work writes the packed owner value for init and leader", "[world][world-group-cache]")
{
    const std::uint32_t ownerPropertyId =
        bahamut::hash::MurmurHash2("partyGroupWork._globalTemp.owner");
    const std::uint64_t ownerValue =
        (static_cast<std::uint64_t>(4300) << 32) | 0xB36F92ULL;
    std::vector<bahamut::protocol::map::GroupWorkValue> values = {
        bahamut::protocol::map::MakeGroupWorkUInt64(ownerPropertyId, ownerValue)
    };

    std::optional<bahamut::protocol::SubPacket> init =
        bahamut::protocol::map::BuildSynchGroupWorkValuesPacket(
            4200,
            0x8000000000000001ULL,
            "/_init",
            values,
            false,
            79);
    std::optional<bahamut::protocol::SubPacket> leader =
        bahamut::protocol::map::BuildSynchGroupWorkValuesPacket(
            4200,
            0x8000000000000001ULL,
            "partyGroupWork/leader",
            values,
            false,
            80);

    BAHAMUT_REQUIRE((init.has_value() && leader.has_value()), "party owner work packets should build");

    BAHAMUT_REQUIRE(ReadUInt64At(*init, 0x00) == 0x8000000000000001ULL, "party init work should write group id");
    BAHAMUT_REQUIRE((ReadUInt32At(*init, 0x0A) == ownerPropertyId && ReadUInt64At(*init, 0x0E) == ownerValue), "party init work should write packed owner value");
    BAHAMUT_REQUIRE((ReadUInt8At(*init, 0x16) == 0x88 && PayloadMatchesString(*init, 0x17, "/_init")), "party init work should target /_init");
    BAHAMUT_REQUIRE((ReadUInt32At(*leader, 0x0A) == ownerPropertyId && ReadUInt64At(*leader, 0x0E) == ownerValue), "party leader work should write packed owner value");
    BAHAMUT_REQUIRE((ReadUInt8At(*leader, 0x16) == 0x97 && PayloadMatchesString(*leader, 0x17, "partyGroupWork/leader")), "party leader work should target partyGroupWork/leader");
}

// A large linkshell's member ranks exceed one 135-byte stream.
TEST_CASE("World group work splits across packets at the stream budget", "[world][world-group-cache]")
{
    std::vector<bahamut::protocol::map::GroupWorkValue> values = {
        bahamut::protocol::map::MakeGroupWorkUInt64(0x10000000, 0xAA01),
        bahamut::protocol::map::MakeGroupWorkUInt16(0x10000001, 0x1234)
    };
    for (std::uint32_t index = 0; index < 30; ++index)
    {
        values.push_back(bahamut::protocol::map::MakeGroupWorkByte(0x20000000 + index, 1));
    }

    std::optional<std::vector<bahamut::protocol::SubPacket>> packets =
        bahamut::protocol::map::BuildSynchGroupWorkValuesPackets(0x4200, 0x8000000000000002ULL, "/_init", values, 83);
    BAHAMUT_REQUIRE((packets.has_value() && packets->size() == 2), "32 work values should split into two packets");

    std::vector<std::uint32_t> seen;
    for (std::size_t index = 0; index < packets->size(); ++index)
    {
        const bahamut::protocol::SubPacket& packet = (*packets)[index];
        const std::size_t                   count  = ReadUInt8At(packet, 0x08).value_or(0xFF);
        std::size_t                         cursor = 0x09;
        while (cursor - 0x09 < count && ReadUInt8At(packet, cursor).value_or(0xFF) <= 8)
        {
            const std::uint8_t width = *ReadUInt8At(packet, cursor);
            seen.push_back(ReadUInt32At(packet, cursor + 1).value_or(0));
            cursor += 5 + width;
        }
        const bool isLast = index + 1 == packets->size();
        BAHAMUT_REQUIRE((count <= 135 && ReadUInt64At(packet, 0x00) == 0x8000000000000002ULL), "each work packet should fit the stream and name the group");
        // Earlier packets end bare so the client holds them under /__continue.
        if (!isLast)
        {
            BAHAMUT_REQUIRE(cursor - 0x09 == count, "a continued work packet should end after its values");
            continue;
        }
        BAHAMUT_REQUIRE((ReadUInt8At(packet, cursor) == 0x88 && PayloadMatchesString(packet, cursor + 1, "/_init")), "the last work packet should carry the final target marker");
        BAHAMUT_REQUIRE(cursor + 1 + 6 - 0x09 == count, "the stream byte count should cover values and target");
    }

    std::vector<std::uint32_t> expected;
    for (const auto& value : values)
    {
        expected.push_back(value.propertyId);
    }
    std::optional<std::vector<bahamut::protocol::SubPacket>> empty =
        bahamut::protocol::map::BuildSynchGroupWorkValuesPackets(0x4200, 0x8000000000000002ULL, "/_init", {}, 84);
    BAHAMUT_REQUIRE(seen == expected, "split work packets should keep every value in order");
    BAHAMUT_REQUIRE((empty.has_value() && empty->size() == 1), "an empty work list should still send its target");
}

TEST_CASE("World group cache helpers use the common packet shapes", "[world][world-group-cache]")
{
    bahamut::protocol::map::GroupHeader group;
    group.groupId       = 0xABCDEF0011223344;
    group.typeId        = bahamut::protocol::game::support::GROUP_TYPE_PARTY;
    group.localizedName = -1;
    group.groupName     = "Party";
    group.memberCount   = 2;

    std::vector<bahamut::protocol::map::GroupHeader> groups = { group, group };
    groups[1].groupId                                       = 0xABCDEF0011223345;

    std::vector<bahamut::protocol::map::GroupWorkValue> values = {
        bahamut::protocol::map::MakeGroupWorkUInt32(0x12345678, 0xCAFEBABE)
    };

    std::optional<bahamut::protocol::SubPacket> named =
        bahamut::protocol::map::BuildCreateNamedGroupPacket(0x4200, group, 78);
    std::optional<bahamut::protocol::SubPacket> namedMultiple =
        bahamut::protocol::map::BuildCreateNamedGroupMultiplePacket(0x4200, groups, 79);
    std::optional<bahamut::protocol::SubPacket> work =
        bahamut::protocol::map::BuildSynchGroupWorkValuesPacket(
            0x4200,
            group.groupId,
            "/_init",
            values,
            false,
            80);
    std::optional<bahamut::protocol::SubPacket> deleteGroup =
        bahamut::protocol::map::BuildDeleteGroupPacket(0x4200, group.groupId, 81);
    std::optional<bahamut::protocol::SubPacket> active =
        bahamut::world::BuildWorldActiveLinkshellCache(
            0x4200, group.groupId, 82);

    BAHAMUT_REQUIRE((named.has_value() && namedMultiple.has_value() && work.has_value() && deleteGroup.has_value() && active.has_value()), "world group helper packets should build");

    BAHAMUT_REQUIRE(HasOpcode(*named, bahamut::protocol::MapServerOpcode::CreateNamedGroup), "world create named group should preserve opcode");
    BAHAMUT_REQUIRE(ReadUInt64At(*named, 0x00) == group.groupId, "world create named group should write group id");
    BAHAMUT_REQUIRE(HasOpcode(*namedMultiple, bahamut::protocol::MapServerOpcode::CreateNamedGroupMultiple), "world create named group multiple should preserve opcode");
    BAHAMUT_REQUIRE(ReadUInt8At(*namedMultiple, 0x200) == 2, "world create named group multiple should write count");
    BAHAMUT_REQUIRE(HasOpcode(*work, bahamut::protocol::MapServerOpcode::SynchGroupWorkValues), "world group work values should preserve opcode");
    BAHAMUT_REQUIRE(ReadUInt64At(*work, 0x00) == group.groupId, "world group work values should write group id");
    BAHAMUT_REQUIRE(HasOpcode(*deleteGroup, bahamut::protocol::MapServerOpcode::DeleteGroup), "world delete group should preserve opcode");
    BAHAMUT_REQUIRE(ReadUInt64At(*deleteGroup, 0x08) == group.groupId, "world delete group should write group id");
    BAHAMUT_REQUIRE(HasOpcode(*active, bahamut::protocol::MapServerOpcode::Unknown0x18A), "world unknown 0x18A projection should preserve opcode");
    BAHAMUT_REQUIRE(ReadUInt64At(*active, 0x00) == group.groupId, "world unknown 0x18A projection should preserve group id");
    BAHAMUT_REQUIRE(ReadUInt32At(*active, 0x60) == 1, "world unknown 0x18A projection should preserve active index");
}

TEST_CASE("World group roster clamps the advertised member count to the members sent", "[world][world-group-cache]")
{
    std::vector<bahamut::protocol::map::GroupMember> members = MakeMembers(3);

    bahamut::world::WorldGroupRosterCache cache;
    cache.playerActorId       = 0x4200;
    cache.locationCode        = 23001;
    cache.sequenceId          = 0x1122334455667788;
    cache.group.groupId       = 0xAABBCCDDEEFF0011;
    cache.group.typeId        = bahamut::protocol::game::support::GROUP_TYPE_LINKSHELL;
    cache.group.localizedName = -1;
    cache.group.groupName     = "World Linkshell";
    cache.group.memberCount   = 10;
    cache.members             = members;

    std::optional<std::vector<bahamut::protocol::SubPacket>> packets =
        bahamut::world::BuildWorldGroupRosterPackets(cache, 81);

    BAHAMUT_REQUIRE(packets.has_value(), "clamped roster should build");
    BAHAMUT_REQUIRE(packets->size() == 4, "clamped roster should emit only header, begin, one X08, and end");

    const bahamut::protocol::SubPacket& header = (*packets)[0];
    const bahamut::protocol::SubPacket& begin  = (*packets)[1];
    const bahamut::protocol::SubPacket& body   = (*packets)[2];
    const bahamut::protocol::SubPacket& end    = (*packets)[3];

    BAHAMUT_REQUIRE(ReadUInt32At(header, 0x74) == members.size(), "clamped roster header should advertise only the members sent");
    BAHAMUT_REQUIRE(ReadUInt32At(begin, 0x18) == members.size(), "clamped roster begin should advertise only the members sent");
    BAHAMUT_REQUIRE(HasOpcode(body, bahamut::protocol::MapServerOpcode::GroupMembersX08), "clamped roster should use a single X08 member packet");
    BAHAMUT_REQUIRE(ReadUInt32At(body, 0x10 + (8 * 0x30)) == members.size(), "clamped roster X08 should write the actual member count");
    BAHAMUT_REQUIRE(HasOpcode(end, bahamut::protocol::MapServerOpcode::GroupMembersEnd), "clamped roster should end with GroupMembersEnd");
}

} // namespace
