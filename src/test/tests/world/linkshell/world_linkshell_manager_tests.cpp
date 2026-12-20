#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "harness/require.h"
#include "harness/world_linkshell_harness.h"
#include "hash/murmur2.h"
#include "linkshell/linkshell_manager.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/s2c/0x017a_synch_group_work_values.h"
#include "protocol/opcodes.h"

namespace
{

using bahamut::tests::harness::AddLinkshell;
using bahamut::tests::harness::ScopedLinkshellFakeDatabase;

void CheckLinkshellWorkPackets(
    const bahamut::world::WorldLinkshellCache& cache,
    const std::vector<std::uint8_t>&           expectedStreamSizes)
{
    const auto packets = bahamut::protocol::map::BuildSynchGroupWorkValuesPackets(
        cache.roster.playerActorId,
        cache.roster.group.groupId,
        "/_init",
        cache.initWorkValues,
        77);
    REQUIRE(packets.has_value());
    REQUIRE(packets->size() == expectedStreamSizes.size());

    std::size_t propertyIndex = 0;
    std::size_t targetCount   = 0;
    for (std::size_t packetIndex = 0; packetIndex < packets->size(); ++packetIndex)
    {
        const auto& packet = (*packets)[packetIndex];
        CHECK(packet.GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SynchGroupWorkValues));
        CHECK(packet.header.sourceId == cache.roster.playerActorId);
        REQUIRE(packet.gameMessage.has_value());
        CHECK(packet.gameMessage->timestamp == 77);
        REQUIRE(packet.payload.size() == 0x90);
        bahamut::protocol::ByteReader payload(packet.payload);
        CHECK(payload.ReadUInt64() == cache.roster.group.groupId);
        const auto streamSize = payload.ReadUInt8();
        REQUIRE(streamSize.has_value());
        CHECK(*streamSize == expectedStreamSizes[packetIndex]);
        REQUIRE(*streamSize <= 135);
        const auto bytes = payload.ReadBytes(*streamSize);
        REQUIRE(bytes.has_value());
        bahamut::protocol::ByteReader stream(*bytes);
        while (stream.Remaining() != 0)
        {
            const auto width = stream.ReadUInt8();
            REQUIRE(width.has_value());
            if (*width == 0x88)
            {
                CHECK(packetIndex + 1 == packets->size());
                const auto target = stream.ReadBytes(6);
                REQUIRE(target.has_value());
                CHECK(std::string(target->begin(), target->end()) == "/_init");
                CHECK(stream.Remaining() == 0);
                ++targetCount;
                break;
            }

            REQUIRE((*width == 1 || *width == 2 || *width == 8));
            REQUIRE(stream.CanRead(sizeof(std::uint32_t) + *width));
            REQUIRE(propertyIndex < cache.initWorkValues.size());
            const auto& expected = cache.initWorkValues[propertyIndex++];
            CHECK(stream.ReadUInt32() == expected.propertyId);
            const auto valueBytes = stream.ReadBytes(*width);
            REQUIRE(valueBytes.has_value());
            std::uint64_t value = 0;
            for (std::size_t index = 0; index < valueBytes->size(); ++index)
            {
                value |= static_cast<std::uint64_t>((*valueBytes)[index]) << (8 * index);
            }
            CHECK(value == expected.integerValue);
        }
    }
    CHECK(propertyIndex == cache.initWorkValues.size());
    CHECK(targetCount == 1);
}

TEST_CASE("Linkshell rank constants are preserved", "[world][world-linkshell-manager]")
{
    BAHAMUT_REQUIRE(bahamut::social::kLinkshellRankGuest == 0x01, "linkshell guest rank should equal RANK_GUEST");
    BAHAMUT_REQUIRE(bahamut::social::kLinkshellRankMember == 0x04, "linkshell member rank should equal RANK_MEMBER");
    BAHAMUT_REQUIRE(bahamut::social::kLinkshellRankLeader == 0x07, "linkshell leader rank should equal RANK_LEADER");
    BAHAMUT_REQUIRE(bahamut::social::kLinkshellRankMaster == 0x0A, "linkshell master rank should equal RANK_MASTER");
}

TEST_CASE("Linkshell manager load by name loads members assigns a world group and caches", "[world][world-linkshell-manager]")
{
    ScopedLinkshellFakeDatabase fake;
    AddLinkshell(
        fake.db,
        { 0x200, "Bahamut Shell", 0x1234, 0xAA01 },
        { { 0x102, 0x200, bahamut::social::kLinkshellRankMember },
          { 0x101, 0x200, bahamut::social::kLinkshellRankMaster } });
    bahamut::world::WorldLinkshellManager manager;
    manager.SetCharacterName(0x101, "Aldric");
    manager.SetCharacterName(0x102, "Bahamut");

    bahamut::world::WorldLinkshellLoadResult first =
        manager.LoadLinkshellByName("Bahamut Shell");
    bahamut::world::WorldLinkshellLoadResult second =
        manager.LoadLinkshellByName("Bahamut Shell");

    BAHAMUT_REQUIRE(first.Succeeded(), "linkshell load by name should succeed");
    BAHAMUT_REQUIRE(second.Succeeded(), "cached linkshell load by name should succeed");
    BAHAMUT_REQUIRE(first.linkshell.has_value(), "linkshell load should return snapshot");

    const bahamut::world::WorldLinkshellSnapshot& snapshot = *first.linkshell;

    BAHAMUT_REQUIRE(fake.db.namesLoaded.size() == 1, "linkshell load by name should query repository once");
    BAHAMUT_REQUIRE((fake.db.memberLoads.size() == 1 && fake.db.memberLoads[0] == 0x200), "linkshell load by name should load members");
    BAHAMUT_REQUIRE(snapshot.dbId == 0x200, "linkshell snapshot should preserve db id");
    BAHAMUT_REQUIRE(snapshot.groupId == (bahamut::world::kWorldGroupIdHighBit | 1), "linkshell snapshot should assign the high-bit world group id");
    BAHAMUT_REQUIRE(snapshot.name == "Bahamut Shell", "linkshell snapshot should preserve name");
    BAHAMUT_REQUIRE(snapshot.crestIcon == 0x1234, "linkshell snapshot should preserve crest");
    BAHAMUT_REQUIRE(snapshot.masterCharacterId == 0xAA01, "linkshell snapshot should preserve master");
    BAHAMUT_REQUIRE(snapshot.rank == bahamut::social::kLinkshellRankMaster, "linkshell snapshot should preserve the global rank");
    BAHAMUT_REQUIRE(snapshot.members.size() == 2, "linkshell snapshot should map members");
    BAHAMUT_REQUIRE(snapshot.members[0].name == "Aldric", "linkshell members should sort by known character name");
    BAHAMUT_REQUIRE(manager.GetWorldGroupCount() == 1, "linkshell load should add one current world group");
}

TEST_CASE("Linkshell manager load by id reuses the cached runtime group", "[world][world-linkshell-manager]")
{
    ScopedLinkshellFakeDatabase fake;
    AddLinkshell(
        fake.db,
        { 0x200, "Bahamut Shell", 0x1234, 0xAA01 },
        { { 0x101, 0x200, bahamut::social::kLinkshellRankMaster } });
    bahamut::world::WorldLinkshellManager manager;

    bahamut::world::WorldLinkshellLoadResult byName =
        manager.LoadLinkshellByName("Bahamut Shell");
    bahamut::world::WorldLinkshellLoadResult byId =
        manager.LoadLinkshellById(0x200);

    BAHAMUT_REQUIRE((byName.Succeeded() && byId.Succeeded()), "linkshell cache setup should succeed");
    BAHAMUT_REQUIRE(fake.db.idsLoaded.empty(), "linkshell load by id should reuse cached db id");
    BAHAMUT_REQUIRE(byName.linkshell->groupId == byId.linkshell->groupId, "linkshell cached load should preserve group id");
    BAHAMUT_REQUIRE(manager.GetWorldGroupCount() == 1, "linkshell cached load should not add another world group");
}

TEST_CASE("Linkshell manager loads each linkshell of a player membership", "[world][world-linkshell-manager]")
{
    ScopedLinkshellFakeDatabase fake;
    AddLinkshell(
        fake.db,
        { 0x200, "Bahamut Shell", 0x1111, 0xAA01 },
        { { 0x101, 0x200, bahamut::social::kLinkshellRankMaster } });
    AddLinkshell(
        fake.db,
        { 0x201, "Dalamud Shell", 0x2222, 0xAA02 },
        { { 0x101, 0x201, bahamut::social::kLinkshellRankMember } });
    bahamut::world::WorldLinkshellManager manager;

    bahamut::world::WorldLinkshellMembershipLoadResult result =
        manager.LoadPlayerLinkshellMemberships(0x101);

    BAHAMUT_REQUIRE(result.Succeeded(), "player linkshell memberships should load");
    BAHAMUT_REQUIRE(fake.db.playerMembershipLoads.size() == 1, "player linkshell memberships should query membership rows");
    BAHAMUT_REQUIRE(fake.db.idsLoaded.size() == 2, "player linkshell memberships should load each linkshell id");
    BAHAMUT_REQUIRE(result.linkshells.size() == 2, "player linkshell memberships should return loaded linkshell snapshots");
    BAHAMUT_REQUIRE(result.linkshells[0].groupId == (bahamut::world::kWorldGroupIdHighBit | 1), "first player linkshell should get first high-bit group id");
    BAHAMUT_REQUIRE(result.linkshells[1].groupId == (bahamut::world::kWorldGroupIdHighBit | 2), "second player linkshell should get second high-bit group id");
}

TEST_CASE("Linkshell manager create adds the founder and a runtime group", "[world][world-linkshell-manager]")
{
    ScopedLinkshellFakeDatabase           fake;
    bahamut::world::WorldLinkshellManager manager;
    manager.SetCharacterName(0x101, "Aldric");

    bahamut::world::WorldLinkshellMutationResult result =
        manager.CreateLinkshell("Bahamut Shell", 0x1234, 0x101);

    BAHAMUT_REQUIRE(result.Succeeded(), "create linkshell should succeed");
    BAHAMUT_REQUIRE(result.linkshell.has_value(), "create linkshell should return snapshot");

    const bahamut::world::WorldLinkshellSnapshot& snapshot = *result.linkshell;

    BAHAMUT_REQUIRE(fake.db.createRequests.size() == 1, "create linkshell should call repository create");
    BAHAMUT_REQUIRE(fake.db.addRequests.empty(), "create linkshell manager should leave founder durability to repository create");
    BAHAMUT_REQUIRE(snapshot.members.size() == 1, "create linkshell should keep founder in runtime members");
    BAHAMUT_REQUIRE(snapshot.members[0].characterId == 0x101, "create linkshell should preserve founder character id");
    BAHAMUT_REQUIRE(snapshot.members[0].rank == bahamut::social::kLinkshellRankMaster, "create linkshell should preserve founder master rank");
    BAHAMUT_REQUIRE(manager.GetWorldGroupCount() == 1, "create linkshell should add current world group");
}

TEST_CASE("Linkshell manager failed create adds no runtime group", "[world][world-linkshell-manager]")
{
    ScopedLinkshellFakeDatabase fake;
    fake.db.createBeginError = true;
    bahamut::world::WorldLinkshellManager manager;

    bahamut::world::WorldLinkshellMutationResult result =
        manager.CreateLinkshell("Bahamut Shell", 0x1234, 0x101);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed create linkshell should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::world::WorldLinkshellError::RepositoryFailure, "failed create linkshell should report repository failure");
    BAHAMUT_REQUIRE(result.repositoryError == bahamut::world::LinkshellRepositoryError::TransactionFailed, "failed create linkshell should preserve transaction failure");
    BAHAMUT_REQUIRE(manager.GetWorldGroupCount() == 0, "failed create linkshell should not add runtime group");
    BAHAMUT_REQUIRE(!manager.GetLinkshellByName("Bahamut Shell").has_value(), "failed create linkshell should not cache a runtime snapshot");
}

TEST_CASE("Linkshell manager delete removes saved and runtime state", "[world][world-linkshell-manager]")
{
    ScopedLinkshellFakeDatabase fake;
    AddLinkshell(
        fake.db,
        { 0x200, "Bahamut Shell", 0x1234, 0xAA01 },
        { { 0x101, 0x200, bahamut::social::kLinkshellRankMaster } });
    bahamut::world::WorldLinkshellManager manager;

    bahamut::world::WorldLinkshellLoadResult loaded =
        manager.LoadLinkshellByName("Bahamut Shell");
    BAHAMUT_REQUIRE(loaded.Succeeded(), "delete setup should load linkshell");

    fake.db.deleteError = true;
    bahamut::world::WorldLinkshellMutationResult failed =
        manager.DeleteLinkshell("Bahamut Shell");
    const bool failurePreserved =
        !failed.Succeeded() && failed.error == bahamut::world::WorldLinkshellError::RepositoryFailure &&
        manager.GetWorldGroupCount() == 1 && manager.GetLinkshellByName("Bahamut Shell").has_value() &&
        fake.db.recordsById.contains(0x200) && fake.db.membersByLinkshellId[0x200].size() == 1;

    fake.db.deleteError = false;
    bahamut::world::WorldLinkshellMutationResult deleted =
        manager.DeleteLinkshell("Bahamut Shell");

    BAHAMUT_REQUIRE(failurePreserved, "failed linkshell delete should roll back and preserve runtime state");
    BAHAMUT_REQUIRE((deleted.Succeeded() && deleted.linkshell.has_value() && deleted.linkshell->dbId == 0x200), "linkshell delete should return the removed snapshot");
    BAHAMUT_REQUIRE(manager.GetWorldGroupCount() == 0, "linkshell delete should release the runtime group");
    BAHAMUT_REQUIRE(!manager.GetLinkshellByName("Bahamut Shell").has_value(), "linkshell delete should drop the cached linkshell");
    BAHAMUT_REQUIRE((!fake.db.recordsById.contains(0x200) && !fake.db.membersByLinkshellId.contains(0x200)), "linkshell delete should remove the saved row and memberships");
}

TEST_CASE("Linkshell manager applies member add remove and rank mutations", "[world][world-linkshell-manager]")
{
    ScopedLinkshellFakeDatabase fake;
    AddLinkshell(
        fake.db,
        { 0x200, "Bahamut Shell", 0x1234, 0xAA01 },
        { { 0x101, 0x200, bahamut::social::kLinkshellRankMaster } });
    bahamut::world::WorldLinkshellManager manager;
    manager.SetCharacterName(0x101, "Aldric");
    manager.SetCharacterName(0x102, "Bahamut");

    REQUIRE(manager.LoadLinkshellByName("Bahamut Shell").Succeeded());

    bahamut::world::WorldLinkshellMutationResult added =
        manager.AddMemberToLinkshell(0x102, "Bahamut Shell", bahamut::social::kLinkshellRankMember);
    bahamut::world::WorldLinkshellMutationResult ranked =
        manager.ChangeMemberRank(0x102, "Bahamut Shell", bahamut::social::kLinkshellRankLeader);
    bahamut::world::WorldLinkshellMutationResult removed =
        manager.RemoveMemberFromLinkshell(0x102, "Bahamut Shell");

    BAHAMUT_REQUIRE(added.Succeeded(), "linkshell add member should succeed");
    BAHAMUT_REQUIRE(ranked.Succeeded(), "linkshell rank change should succeed");
    BAHAMUT_REQUIRE(removed.Succeeded(), "linkshell remove member should succeed");

    std::optional<bahamut::world::WorldLinkshellSnapshot> snapshot =
        manager.GetLinkshellByName("Bahamut Shell");

    BAHAMUT_REQUIRE(fake.db.addRequests.size() == 1, "linkshell add member should call repository add");
    BAHAMUT_REQUIRE(fake.db.addRequests[0].rank == bahamut::social::kLinkshellRankMember, "linkshell add member should preserve member rank");
    BAHAMUT_REQUIRE(fake.db.rankRequests.size() == 1, "linkshell rank change should call repository rank update");
    BAHAMUT_REQUIRE(fake.db.rankRequests[0].characterId == 0x102, "linkshell rank change should bind the target character id");
    BAHAMUT_REQUIRE(fake.db.rankRequests[0].linkshellId == 0x200, "linkshell rank change should scope the update to the resolved linkshell");
    BAHAMUT_REQUIRE(fake.db.removeRequests.size() == 1, "linkshell remove member should call repository remove");
    BAHAMUT_REQUIRE((snapshot.has_value() && snapshot->members.size() == 1), "linkshell remove member should update runtime members");
    BAHAMUT_REQUIRE(snapshot->members[0].characterId == 0x101, "linkshell remove member should keep original member");
}

TEST_CASE("Linkshell manager mutation failures leave runtime state unchanged", "[world][world-linkshell-manager]")
{
    ScopedLinkshellFakeDatabase fake;
    AddLinkshell(
        fake.db,
        { 0x200, "Bahamut Shell", 0x1234, 0xAA01 },
        { { 0x101, 0x200, bahamut::social::kLinkshellRankMaster },
          { 0x102, 0x200, bahamut::social::kLinkshellRankMember } });
    bahamut::world::WorldLinkshellManager manager;
    manager.SetCharacterName(0x101, "Aldric");
    manager.SetCharacterName(0x102, "Bahamut");
    REQUIRE(manager.LoadLinkshellByName("Bahamut Shell").Succeeded());

    fake.db.crestError = true;
    bahamut::world::WorldLinkshellMutationResult crest =
        manager.ChangeLinkshellCrest("Bahamut Shell", 0x5678);
    fake.db.crestError = false;

    fake.db.addError = true;
    bahamut::world::WorldLinkshellMutationResult add =
        manager.AddMemberToLinkshell(0x103, "Bahamut Shell", bahamut::social::kLinkshellRankMember);
    fake.db.addError = false;

    fake.db.rankError = true;
    bahamut::world::WorldLinkshellMutationResult rank =
        manager.ChangeMemberRank(0x102, "Bahamut Shell", bahamut::social::kLinkshellRankLeader);
    fake.db.rankError = false;

    fake.db.removeError = true;
    bahamut::world::WorldLinkshellMutationResult remove =
        manager.RemoveMemberFromLinkshell(0x102, "Bahamut Shell");
    fake.db.removeError = false;

    std::optional<bahamut::world::WorldLinkshellSnapshot> snapshot =
        manager.GetLinkshellByName("Bahamut Shell");

    BAHAMUT_REQUIRE(!crest.Succeeded(), "crest repository failure should not succeed");
    BAHAMUT_REQUIRE(!add.Succeeded(), "add repository failure should not succeed");
    BAHAMUT_REQUIRE(!rank.Succeeded(), "rank repository failure should not succeed");
    BAHAMUT_REQUIRE(!remove.Succeeded(), "remove repository failure should not succeed");
    BAHAMUT_REQUIRE(snapshot.has_value(), "failed mutations should keep runtime linkshell");
    BAHAMUT_REQUIRE(snapshot->crestIcon == 0x1234, "failed crest change should not update runtime crest");
    BAHAMUT_REQUIRE(snapshot->members.size() == 2, "failed add/remove should not change runtime member count");
    BAHAMUT_REQUIRE(snapshot->members[1].characterId == 0x102, "failed remove should keep existing member");
    BAHAMUT_REQUIRE(snapshot->members[1].rank == bahamut::social::kLinkshellRankMember, "failed rank change should keep existing rank");
}

TEST_CASE("Linkshell manager active linkshell failure leaves the session cache unchanged", "[world][world-linkshell-manager]")
{
    ScopedLinkshellFakeDatabase fake;
    AddLinkshell(
        fake.db,
        { 0x200, "Bahamut Shell", 0x1234, 0xAA01 },
        { { 0x101, 0x200, bahamut::social::kLinkshellRankMaster } });
    fake.db.activeError = true;
    bahamut::world::WorldLinkshellManager manager;
    REQUIRE(manager.LoadLinkshellByName("Bahamut Shell").Succeeded());

    bahamut::world::WorldLinkshellActiveResult active =
        manager.SetActiveLinkshell(0x101, "Bahamut Shell");
    bahamut::world::WorldLinkshellActiveResult inactive =
        manager.SetActiveLinkshell(0x101, "");

    BAHAMUT_REQUIRE(!active.Succeeded(), "active linkshell save failure should not succeed");
    BAHAMUT_REQUIRE(active.error == bahamut::world::WorldLinkshellError::RepositoryFailure, "active linkshell save failure should report repository failure");
    BAHAMUT_REQUIRE(active.groupId == 0, "active linkshell save failure should not return a cache group");
    BAHAMUT_REQUIRE(!inactive.Succeeded(), "inactive linkshell save failure should not succeed");
    BAHAMUT_REQUIRE(inactive.groupId == 0, "inactive linkshell save failure should not return a cache group");
}

TEST_CASE("Linkshell cache builds roster and rank work values", "[world][world-linkshell-manager]")
{
    ScopedLinkshellFakeDatabase fake;
    AddLinkshell(
        fake.db,
        { 0x200, "Bahamut Shell", 0x1234, 0xAA01 },
        { { 0x102, 0x200, bahamut::social::kLinkshellRankMember },
          { 0x101, 0x200, bahamut::social::kLinkshellRankMaster } });
    bahamut::world::WorldLinkshellManager manager;
    manager.SetCharacterName(0x101, "Aldric");
    manager.SetCharacterName(0x102, "Bahamut");
    bahamut::world::WorldLinkshellLoadResult loaded =
        manager.LoadLinkshellByName("Bahamut Shell");
    BAHAMUT_REQUIRE(loaded.Succeeded(), "cache setup should load linkshell");

    std::optional<bahamut::world::WorldLinkshellCache> cache =
        manager.BuildLinkshellCache(0x101, 23001, loaded.linkshell->groupId);
    BAHAMUT_REQUIRE(cache.has_value(), "linkshell cache should build");

    std::optional<std::vector<bahamut::protocol::SubPacket>> packets =
        bahamut::world::BuildWorldGroupRosterPackets(cache->roster, 77);

    const std::uint32_t masterProperty =
        bahamut::hash::MurmurHash2("work._globalSave.master");
    const std::uint32_t crestProperty =
        bahamut::hash::MurmurHash2("work._globalSave.crestIcon[0]");
    const std::uint32_t rankProperty =
        bahamut::hash::MurmurHash2("work._globalSave.rank");
    const std::uint32_t firstMemberRankProperty =
        bahamut::hash::MurmurHash2("work._memberSave[0].rank");
    const std::uint32_t secondMemberRankProperty =
        bahamut::hash::MurmurHash2("work._memberSave[1].rank");

    BAHAMUT_REQUIRE(cache->roster.group.typeId == bahamut::world::kLinkshellGroupType, "linkshell cache should preserve the group type");
    BAHAMUT_REQUIRE(cache->roster.group.groupName == "Bahamut Shell", "linkshell cache should preserve group name");
    BAHAMUT_REQUIRE(cache->roster.group.memberCount == 2, "linkshell cache should preserve member count");
    BAHAMUT_REQUIRE(cache->roster.members[0].name == "Aldric", "linkshell cache should preserve sorted member names");
    BAHAMUT_REQUIRE(cache->roster.members[1].name == "Bahamut", "linkshell cache should preserve second member name");
    BAHAMUT_REQUIRE((packets.has_value() && packets->size() == 4), "linkshell cache should build group roster packet sequence");
    BAHAMUT_REQUIRE(cache->initWorkValues.size() == 5, "linkshell cache should include global and member rank work values");
    BAHAMUT_REQUIRE(cache->initWorkValues[0].propertyId == masterProperty, "linkshell cache should hash global master property");
    BAHAMUT_REQUIRE(cache->initWorkValues[0].integerValue == 0xAA01, "linkshell cache should preserve global master value");
    BAHAMUT_REQUIRE(cache->initWorkValues[1].propertyId == crestProperty, "linkshell cache should hash crest property");
    BAHAMUT_REQUIRE(cache->initWorkValues[1].integerValue == 0x1234, "linkshell cache should preserve crest value");
    BAHAMUT_REQUIRE(cache->initWorkValues[2].propertyId == rankProperty, "linkshell cache should hash global rank property");
    BAHAMUT_REQUIRE(cache->initWorkValues[2].integerValue == bahamut::social::kLinkshellRankMaster, "linkshell cache should preserve global rank");
    BAHAMUT_REQUIRE(cache->initWorkValues[3].propertyId == firstMemberRankProperty, "linkshell cache should hash first member rank property");
    BAHAMUT_REQUIRE(cache->initWorkValues[3].integerValue == bahamut::social::kLinkshellRankMaster, "linkshell cache should preserve first sorted member rank");
    BAHAMUT_REQUIRE(cache->initWorkValues[4].propertyId == secondMemberRankProperty, "linkshell cache should hash second member rank property");
    BAHAMUT_REQUIRE(cache->initWorkValues[4].integerValue == bahamut::social::kLinkshellRankMember, "linkshell cache should preserve second sorted member rank");
}

TEST_CASE("Linkshell manager propagates repository failures", "[world][world-linkshell-manager]")
{
    ScopedLinkshellFakeDatabase fake;
    fake.db.loadByNameError = true;
    bahamut::world::WorldLinkshellManager manager;

    bahamut::world::WorldLinkshellLoadResult loaded =
        manager.LoadLinkshellByName("Bahamut Shell");

    BAHAMUT_REQUIRE(!loaded.Succeeded(), "linkshell repository failure should not succeed");
    BAHAMUT_REQUIRE(loaded.error == bahamut::world::WorldLinkshellError::RepositoryFailure, "linkshell repository failure should map to repository failure");
    BAHAMUT_REQUIRE(loaded.repositoryError == bahamut::world::LinkshellRepositoryError::QueryFailed, "linkshell repository failure should preserve repository error");
}

} // namespace

TEST_CASE("Linkshell work values index member ranks by member position", "[world][world-linkshell-manager]")
{
    ScopedLinkshellFakeDatabase fake;
    AddLinkshell(
        fake.db,
        { 0x200, "Bahamut Shell", 0x1234, 0x101 },
        { { 0x101, 0x200, bahamut::social::kLinkshellRankMaster },
          { 0x102, 0x200, bahamut::social::kLinkshellRankMember } });
    bahamut::world::WorldLinkshellManager manager;
    manager.SetCharacterName(0x101, "Zeta");
    manager.SetCharacterName(0x102, "Alpha");
    const auto loaded = manager.LoadLinkshellByName("Bahamut Shell");
    REQUIRE(loaded.Succeeded());
    REQUIRE(loaded.linkshell.has_value());

    for (const auto& member : loaded.linkshell->members)
    {
        const auto cache = manager.BuildLinkshellCache(member.characterId, 23001, loaded.linkshell->groupId);
        REQUIRE(cache.has_value());
        REQUIRE(cache->initWorkValues.size() == 5);
        CHECK(cache->initWorkValues[2].propertyId == bahamut::hash::MurmurHash2("work._globalSave.rank"));
        // The shell-wide field has no recipient-rank evidence, so every recipient sees the same value.
        CHECK(cache->initWorkValues[2].integerValue == loaded.linkshell->rank);
        REQUIRE(cache->roster.members.size() == 2);
        CHECK(cache->roster.members[0].actorId == 0x102);
        CHECK(cache->roster.members[1].actorId == 0x101);
        CHECK(cache->initWorkValues[3].propertyId == bahamut::hash::MurmurHash2("work._memberSave[0].rank"));
        CHECK(cache->initWorkValues[3].integerValue == bahamut::social::kLinkshellRankMember);
        CHECK(cache->initWorkValues[4].propertyId == bahamut::hash::MurmurHash2("work._memberSave[1].rank"));
        CHECK(cache->initWorkValues[4].integerValue == bahamut::social::kLinkshellRankMaster);
        CheckLinkshellWorkPackets(*cache, { 45 });
    }
}

TEST_CASE("Linkshell work values split into stream records at the byte budget", "[world][world-linkshell-manager]")
{
    std::uint32_t             memberCount = 0;
    std::vector<std::uint8_t> streamSizes;
    SECTION("small roster stays in one record")
    {
        memberCount = 2;
        streamSizes = { 45 };
    }
    SECTION("final marker fits exactly at the capacity")
    {
        memberCount = 17;
        streamSizes = { 135 };
    }
    SECTION("final property moves with the marker")
    {
        memberCount = 18;
        streamSizes = { 128, 13 };
    }
    SECTION("large roster spans multiple records")
    {
        memberCount = 64;
        streamSizes = { 134, 132, 132, 19 };
    }

    ScopedLinkshellFakeDatabase                        fake;
    bahamut::world::WorldLinkshellManager              manager;
    std::vector<bahamut::world::LinkshellMemberRecord> members;
    for (std::uint32_t index = 0; index < memberCount; ++index)
    {
        const std::uint32_t actorId = 0x100 + index;
        std::uint8_t        rank    = index % 2 == 0 ? bahamut::social::kLinkshellRankMember : bahamut::social::kLinkshellRankLeader;
        if (index == 0)
        {
            rank = bahamut::social::kLinkshellRankMaster;
        }
        members.push_back({ actorId, 0x200, rank });
        manager.SetCharacterName(actorId, "Member " + std::to_string(100 - index));
    }
    AddLinkshell(fake.db, { 0x200, "Bahamut Shell", 0x1234, 0x100 }, members);
    const auto loaded = manager.LoadLinkshellByName("Bahamut Shell");
    REQUIRE(loaded.Succeeded());
    REQUIRE(loaded.linkshell.has_value());
    const auto cache = manager.BuildLinkshellCache(0x100, 23001, loaded.linkshell->groupId);
    REQUIRE(cache.has_value());
    REQUIRE(cache->roster.members.size() == memberCount);
    REQUIRE(cache->initWorkValues.size() == memberCount + 3);
    for (std::size_t index = 0; index < cache->roster.members.size(); ++index)
    {
        const auto original = std::find_if(
            members.begin(),
            members.end(),
            [&](const bahamut::world::LinkshellMemberRecord& member)
            {
                return member.characterId == cache->roster.members[index].actorId;
            });
        REQUIRE(original != members.end());
        const std::string property = "work._memberSave[" + std::to_string(index) + "].rank";
        CHECK(cache->initWorkValues[index + 3].propertyId == bahamut::hash::MurmurHash2(property));
        CHECK(cache->initWorkValues[index + 3].integerValue == original->rank);
    }
    CheckLinkshellWorkPackets(*cache, streamSizes);
}
