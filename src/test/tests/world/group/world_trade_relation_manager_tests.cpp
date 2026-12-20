#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "group/group_relation_manager.h"
#include "group/world_group_cache.h"
#include "harness/packet_opcode.h"
#include "harness/require.h"
#include "harness/sub_packet_read.h"
#include "hash/murmur2.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/s2c/0x0143_delete_group.h"
#include "protocol/game/s2c/0x017a_synch_group_work_values.h"
#include "protocol/opcodes.h"

namespace
{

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

TEST_CASE("Trade relation manager creates a relation with the world group shape", "[world][world-trade-relation-manager]")
{
    bahamut::world::WorldGroupRelationManager manager(bahamut::world::kTradeRelationKind);
    bahamut::world::WorldGroupRelationResult  created =
        manager.Create(4200, 4300);

    BAHAMUT_REQUIRE((created.Succeeded() && created.relation.has_value()), "trade relation should be created");

    std::optional<bahamut::world::WorldGroupRelationSnapshot> hostRelation =
        manager.Get(4200);
    std::optional<bahamut::world::WorldGroupRelationSnapshot> otherRelation =
        manager.Get(4300);
    bahamut::world::WorldGroupRelationResult duplicate =
        manager.Create(4200, 4400);

    BAHAMUT_REQUIRE(created.relation->groupId >= bahamut::world::kWorldGroupIdHighBit, "trade relation group id should keep the high-bit world group shape");
    BAHAMUT_REQUIRE((created.relation->hostActorId == 4200 && created.relation->otherActorId == 4300), "trade relation should store host and other actors");
    BAHAMUT_REQUIRE(created.relation->command == bahamut::world::kTradeRelationCommand, "trade relation should use the trade command");
    BAHAMUT_REQUIRE((hostRelation.has_value() && otherRelation.has_value() && hostRelation->groupId == created.relation->groupId && otherRelation->groupId == created.relation->groupId), "trade relation should be indexed by both participants");
    BAHAMUT_REQUIRE(manager.Count() == 1, "trade relation manager should track one relation");
    BAHAMUT_REQUIRE((!duplicate.Succeeded() && duplicate.error == bahamut::world::WorldGroupRelationError::DuplicateRelation), "trade relation should reject a second pending trade for either participant");
}

TEST_CASE("Trade relation manager rejects a self trade", "[world][world-trade-relation-manager]")
{
    bahamut::world::WorldGroupRelationManager manager(bahamut::world::kTradeRelationKind);
    bahamut::world::WorldGroupRelationResult  created =
        manager.Create(4200, 4200);

    BAHAMUT_REQUIRE(!created.Succeeded(), "trade relation should reject self trade");
    BAHAMUT_REQUIRE(created.error == bahamut::world::WorldGroupRelationError::SelfRelation, "trade relation should return the sourced self-trade failure");
    BAHAMUT_REQUIRE(manager.Count() == 0, "self trade should not insert a relation");
}

TEST_CASE("Trade relation cache builds roster init and delete packets", "[world][world-trade-relation-manager]")
{
    bahamut::world::WorldGroupRelationManager manager(bahamut::world::kTradeRelationKind);
    bahamut::world::WorldGroupRelationResult  created =
        manager.Create(4200, 4300);
    BAHAMUT_REQUIRE((created.Succeeded() && created.relation.has_value()), "cache setup trade relation should be created");

    bahamut::world::WorldGroupRelationCache cache =
        manager.BuildCache(
            4200,
            193,
            *created.relation,
            bahamut::world::WorldGroupRelationMemberState{ 4200, "Bahamut Host", true },
            bahamut::world::WorldGroupRelationMemberState{ 4300, "Bahamut Guest", true });

    std::optional<std::vector<bahamut::protocol::SubPacket>> roster =
        bahamut::world::BuildWorldGroupRosterPackets(cache.roster, 77);
    std::optional<bahamut::protocol::SubPacket> work =
        bahamut::protocol::map::BuildSynchGroupWorkValuesPacket(
            4200,
            created.relation->groupId,
            "/_init",
            cache.initWorkValues,
            false,
            78);
    std::optional<bahamut::protocol::SubPacket> deleteGroup =
        bahamut::protocol::map::BuildDeleteGroupPacket(
            4200,
            created.relation->groupId,
            79);

    BAHAMUT_REQUIRE((roster.has_value() && roster->size() == 4 && work.has_value() && deleteGroup.has_value()), "trade relation cache packets should build");

    const bahamut::protocol::SubPacket& header  = (*roster)[0];
    const bahamut::protocol::SubPacket& members = (*roster)[2];
    const std::uint64_t                 packedHost =
        (static_cast<std::uint64_t>(4200) << 32) | bahamut::world::kGroupRelationHostLowBits;

    BAHAMUT_REQUIRE(HasOpcode(header, bahamut::protocol::MapServerOpcode::GroupHeader), "trade roster should start with group header");
    BAHAMUT_REQUIRE(ReadUInt64At(header, 0x18) == created.relation->groupId, "trade header should write relation group id");
    BAHAMUT_REQUIRE(ReadUInt32At(header, 0x30) == bahamut::world::kTradeRelationGroupType, "trade header should write the trade relation group type");
    BAHAMUT_REQUIRE(ReadUInt32At(header, 0x74) == 2, "trade header should write two members");
    BAHAMUT_REQUIRE((ReadUInt32At(members, 0x10) == 4200 && ReadUInt32At(members, 0x40) == 4300), "trade member packet should write host and other");
    BAHAMUT_REQUIRE((PayloadMatchesString(members, 0x10 + 0x0E, "Bahamut Host") && PayloadMatchesString(members, 0x40 + 0x0E, "Bahamut Guest")), "trade member packet should write participant names");
    BAHAMUT_REQUIRE(HasOpcode(*work, bahamut::protocol::MapServerOpcode::SynchGroupWorkValues), "trade init work should use SynchGroupWorkValues");
    BAHAMUT_REQUIRE(ReadUInt64At(*work, 0x00) == created.relation->groupId, "trade init work should write group id");
    BAHAMUT_REQUIRE(ReadUInt32At(*work, 0x0A) == bahamut::hash::MurmurHash2("work._globalTemp.host"), "trade init work should include host property hash");
    BAHAMUT_REQUIRE(ReadUInt64At(*work, 0x0E) == packedHost, "trade init work should pack host as expected");
    BAHAMUT_REQUIRE(ReadUInt32At(*work, 0x17) == bahamut::hash::MurmurHash2("work._globalTemp.variableCommand"), "trade init work should include command property hash");
    BAHAMUT_REQUIRE(ReadUInt32At(*work, 0x1B) == bahamut::world::kTradeRelationCommand, "trade init work should write trade command");
    BAHAMUT_REQUIRE(HasOpcode(*deleteGroup, bahamut::protocol::MapServerOpcode::DeleteGroup), "trade delete should use DeleteGroup");
    BAHAMUT_REQUIRE(ReadUInt64At(*deleteGroup, 0x08) == created.relation->groupId, "trade delete should write relation group id");
}

TEST_CASE("Trade relation manager delete clears the participant indexes", "[world][world-trade-relation-manager]")
{
    bahamut::world::WorldGroupRelationManager manager(bahamut::world::kTradeRelationKind);
    bahamut::world::WorldGroupRelationResult  created =
        manager.Create(4200, 4300);
    BAHAMUT_REQUIRE((created.Succeeded() && created.relation.has_value()), "delete setup trade relation should be created");

    bool                                     deleted       = manager.Delete(created.relation->groupId);
    bool                                     missingDelete = !manager.Delete(created.relation->groupId);
    bool                                     clearedHost   = manager.Get(4200) == std::nullopt;
    bool                                     clearedOther  = manager.Get(4300) == std::nullopt;
    bahamut::world::WorldGroupRelationResult recreated =
        manager.Create(4200, 4300);

    BAHAMUT_REQUIRE(deleted, "trade relation delete should succeed");
    BAHAMUT_REQUIRE(missingDelete, "trade relation delete should report missing relation");
    BAHAMUT_REQUIRE(clearedHost, "trade relation delete should clear host index");
    BAHAMUT_REQUIRE(clearedOther, "trade relation delete should clear other index");
    BAHAMUT_REQUIRE(recreated.Succeeded(), "trade relation delete should allow the same participants to trade again");
}

} // namespace
