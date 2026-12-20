#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "common/db/keyed_fake_database.h"
#include "group/retainer_group_manager.h"
#include "group/world_group_cache.h"
#include "harness/packet_opcode.h"
#include "harness/require.h"
#include "harness/sub_packet_read.h"
#include "hash/murmur2.h"
#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

namespace
{

using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedKeyedFakeDatabase;

const std::vector<std::string> kRetainerColumns = {
    "id", "name", "actor_class_id", "cd_id_offset", "place_name", "conditions", "level"
};

Row MakeRetainerRow(
    std::uint32_t id,
    std::string   name,
    std::uint32_t actorClassId,
    std::uint32_t cdIDOffset,
    std::uint32_t placeName,
    std::uint32_t conditions,
    std::uint32_t level)
{
    return Row{
        static_cast<std::int64_t>(id),
        std::move(name),
        static_cast<std::int64_t>(actorClassId),
        static_cast<std::int64_t>(cdIDOffset),
        static_cast<std::int64_t>(placeName),
        static_cast<std::int64_t>(conditions),
        static_cast<std::int64_t>(level)
    };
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

TEST_CASE("Retainer group manager loads caches and projects the retainer group", "[world][world-retainer-group-manager]")
{
    ScopedKeyedFakeDatabase fake;
    fake.db.onSelect(
        std::string(bahamut::world::kLoadWorldRetainersSql),
        kRetainerColumns,
        { MakeRetainerRow(0x101, "Bellkeep", 3001101, 2012, 0x1234, 3, 50),
          MakeRetainerRow(0x102, "Wardhand", 3001101, 4, 0x1235, 5, 51) });

    bahamut::world::WorldRetainerGroupManager manager;
    manager.SetCharacterName(0x4200, "Bahamut Host");

    bahamut::world::WorldRetainerGroupLoadResult first  = manager.LoadRetainerGroup(0x4200);
    bahamut::world::WorldRetainerGroupLoadResult second = manager.LoadRetainerGroup(0x4200);
    BAHAMUT_REQUIRE((first.Succeeded() && second.Succeeded()), "retainer group load should succeed");
    BAHAMUT_REQUIRE(first.group.has_value(), "retainer group load should return a snapshot");

    const bahamut::world::WorldRetainerGroupSnapshot&      snapshot = *first.group;
    std::optional<bahamut::world::WorldRetainerGroupCache> cache =
        manager.BuildRetainerGroupCache(0x4200, 193, snapshot.groupId);
    BAHAMUT_REQUIRE(cache.has_value(), "retainer group cache should build");

    std::optional<std::vector<bahamut::protocol::SubPacket>> packets =
        bahamut::world::BuildWorldGroupRosterPackets(cache->roster, 77);
    BAHAMUT_REQUIRE(packets.has_value(), "retainer group roster packets should build");
    BAHAMUT_REQUIRE(packets->size() == 4, "retainer group should emit header, begin, X08, and end");

    const bahamut::protocol::SubPacket& header  = (*packets)[0];
    const bahamut::protocol::SubPacket& members = (*packets)[2];
    const std::uint32_t                 firstWorkHash =
        bahamut::hash::MurmurHash2("work._memberSave[0].cdIDOffset");
    const std::uint32_t secondLevelHash =
        bahamut::hash::MurmurHash2("work._memberSave[1].level");

    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "retainer group manager should cache loaded groups");
    BAHAMUT_REQUIRE(snapshot.groupId == (bahamut::world::kWorldGroupIdHighBit | 1), "retainer group manager should assign the high-bit world group id");
    BAHAMUT_REQUIRE(snapshot.members.size() == 2, "retainer group should preserve loaded retainers");
    BAHAMUT_REQUIRE(manager.GetWorldGroupCount() == 1, "retainer group manager should track current world group");
    BAHAMUT_REQUIRE(cache->roster.group.typeId == bahamut::world::kRetainerGroupType, "retainer group cache should use the retainer group type");
    BAHAMUT_REQUIRE(cache->roster.group.memberCount == 3, "retainer group cache should count retainers plus owner");
    BAHAMUT_REQUIRE((cache->roster.members.size() == 3 && cache->roster.members[0].actorId == 0xE0000101 && cache->roster.members[1].actorId == 0xE0000102 && cache->roster.members[2].actorId == 0x4200), "retainer group cache should preserve retainer order and append owner");
    BAHAMUT_REQUIRE(cache->roster.members[2].name == "Bahamut Host", "retainer group cache should use world session name for owner");
    BAHAMUT_REQUIRE(cache->initWorkValues.size() == 8, "retainer group cache should expose four member-save values per retainer");
    BAHAMUT_REQUIRE((cache->initWorkValues[0].propertyId == firstWorkHash && cache->initWorkValues[0].integerValue == 2012), "retainer group init work should include cdIDOffset");
    BAHAMUT_REQUIRE((cache->initWorkValues[0].kind == bahamut::protocol::map::GroupWorkValueKind::UInt16 && cache->initWorkValues[4].kind == bahamut::protocol::map::GroupWorkValueKind::UInt16), "cdIDOffset is integer16 even for a small value");
    BAHAMUT_REQUIRE((cache->initWorkValues[7].propertyId == secondLevelHash && cache->initWorkValues[7].integerValue == 51), "retainer group init work should preserve second retainer level");
    BAHAMUT_REQUIRE(HasOpcode(header, bahamut::protocol::MapServerOpcode::GroupHeader), "retainer group roster should start with GroupHeader");
    BAHAMUT_REQUIRE(ReadUInt64At(header, 0x18) == snapshot.groupId, "retainer group header should write group id");
    BAHAMUT_REQUIRE(ReadUInt32At(header, 0x30) == bahamut::world::kRetainerGroupType, "retainer group header should write retainer group type");
    BAHAMUT_REQUIRE(ReadUInt32At(members, 0x10) == 0xE0000101, "retainer group member packet should write first retainer");
    BAHAMUT_REQUIRE(PayloadMatchesString(members, 0x10 + 0x0E, "Bellkeep"), "retainer group member packet should write retainer name");
    BAHAMUT_REQUIRE(ReadUInt32At(members, 0x10 + (2 * 0x30)) == 0x4200, "retainer group member packet should append owner after retainers");
}

TEST_CASE("Retainer group manager builds an owner-only group when no retainer rows exist", "[world][world-retainer-group-manager]")
{
    ScopedKeyedFakeDatabase fake;
    fake.db.onSelect(std::string(bahamut::world::kLoadWorldRetainersSql), kRetainerColumns, {});

    bahamut::world::WorldRetainerGroupManager manager;
    manager.SetCharacterName(0x4200, "Bahamut Host");

    bahamut::world::WorldRetainerGroupLoadResult loaded = manager.LoadRetainerGroup(0x4200);
    BAHAMUT_REQUIRE((loaded.Succeeded() && loaded.group.has_value()), "missing retainer rows should still build owner-only group");

    std::optional<bahamut::world::WorldRetainerGroupCache> cache =
        manager.BuildRetainerGroupCache(0x4200, 193, loaded.group->groupId);
    BAHAMUT_REQUIRE(cache.has_value(), "owner-only retainer cache should build");
    BAHAMUT_REQUIRE(cache->roster.group.memberCount == 1, "owner-only retainer group should contain the owner member");
    BAHAMUT_REQUIRE((cache->roster.members.size() == 1 && cache->roster.members[0].actorId == 0x4200), "owner-only retainer group should project owner member");
    BAHAMUT_REQUIRE(cache->initWorkValues.empty(), "owner-only retainer group should not emit member-save values");
}

TEST_CASE("Retainer group manager rejects a missing character and surfaces repository failure", "[world][world-retainer-group-manager]")
{
    ScopedKeyedFakeDatabase fake;
    fake.db.onFailure(std::string(bahamut::world::kLoadWorldRetainersSql), 0);

    bahamut::world::WorldRetainerGroupManager    manager;
    bahamut::world::WorldRetainerGroupLoadResult invalid = manager.LoadRetainerGroup(0);

    BAHAMUT_REQUIRE((!invalid.Succeeded() && invalid.error == bahamut::world::WorldRetainerGroupError::InvalidCharacter), "retainer group manager should reject a missing active character");
    BAHAMUT_REQUIRE(fake.db.calls.empty(), "retainer group manager should not query for missing active character");

    bahamut::world::WorldRetainerGroupManager    failingManager;
    bahamut::world::WorldRetainerGroupLoadResult failed = failingManager.LoadRetainerGroup(0x4200);

    BAHAMUT_REQUIRE((!failed.Succeeded() && failed.error == bahamut::world::WorldRetainerGroupError::RepositoryFailure && failed.repositoryError == bahamut::world::RetainerGroupRepositoryError::QueryFailed), "retainer group manager should surface repository failure");
}

TEST_CASE("Retainer roster query orders by ascending retainer id", "[world][world-retainer-group-manager]")
{
    BAHAMUT_REQUIRE(std::string(bahamut::world::kLoadWorldRetainersSql).ends_with("ORDER BY retainers.id"), "retainer roster query should order by ascending retainer id");
}

TEST_CASE("Retainer group cache refuses a non-owner", "[world][world-retainer-group-manager]")
{
    ScopedKeyedFakeDatabase fake;
    fake.db.onSelect(
        std::string(bahamut::world::kLoadWorldRetainersSql),
        kRetainerColumns,
        { MakeRetainerRow(0x101, "Bellkeep", 3001101, 2, 0x1234, 3, 50) });

    bahamut::world::WorldRetainerGroupManager    manager;
    bahamut::world::WorldRetainerGroupLoadResult loaded = manager.LoadRetainerGroup(0x4200);
    BAHAMUT_REQUIRE((loaded.Succeeded() && loaded.group.has_value()), "retainer group load should succeed");

    BAHAMUT_REQUIRE(!manager.BuildRetainerGroupCache(0x4201, 193, loaded.group->groupId).has_value(), "a non-owner should not receive another player's retainer group");
    BAHAMUT_REQUIRE(manager.BuildRetainerGroupCache(0x4200, 193, loaded.group->groupId).has_value(), "the owner should still receive the retainer group");
}

TEST_CASE("Retainer group manager evicts a stale group after a failed reload", "[world][world-retainer-group-manager]")
{
    ScopedKeyedFakeDatabase fake;
    fake.db.onSelect(
        std::string(bahamut::world::kLoadWorldRetainersSql),
        kRetainerColumns,
        { MakeRetainerRow(0x101, "Bellkeep", 3001101, 2, 0x1234, 3, 50) });

    bahamut::world::WorldRetainerGroupManager    manager;
    bahamut::world::WorldRetainerGroupLoadResult loaded = manager.LoadRetainerGroup(0x4200);
    BAHAMUT_REQUIRE((loaded.Succeeded() && loaded.group.has_value()), "retainer group load should succeed");
    const std::uint64_t groupId = loaded.group->groupId;

    fake.db.onFailure(std::string(bahamut::world::kLoadWorldRetainersSql), 0);
    bahamut::world::WorldRetainerGroupLoadResult failed = manager.ReloadRetainerGroup(0x4200);
    BAHAMUT_REQUIRE((!failed.Succeeded() && failed.error == bahamut::world::WorldRetainerGroupError::RepositoryFailure), "a failed reload should surface the repository failure");
    BAHAMUT_REQUIRE(manager.GetWorldGroupCount() == 0, "a failed reload should not leave the stale roster cached");
    BAHAMUT_REQUIRE(!manager.BuildRetainerGroupCache(0x4200, 193, groupId).has_value(), "a failed reload should not serve the stale roster by group id");
}

} // namespace
