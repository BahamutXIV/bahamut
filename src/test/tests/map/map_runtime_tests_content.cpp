#include "actor/achievement_data.h"
#include "actor/actor_event_conditions_json.h"
#include "ai/helpers/target_find.h"
#include "data/datasets/guildleves/dataset.h"
#include "data/enums/mob_modifier.h"
#include "data/enums/modifier.h"
#include "data/loader.h"
#include "fixtures/map_engine_test_access.h"
#include "gathering/gathering_point.h"
#include "gathering/land_gathering.h"
#include "guildleve_journal.h"
#include "guildleve_publisher_data.h"
#include "guildleve_schedule.h"
#include "harness/level_growth_harness.h"
#include "harness/require.h"
#include "harness/scoped_ipc_fixture.h"
#include "harness/starter_actions.h"
#include "harness/temp_directory.h"
#include "harness/test_application.h"
#include "harness/test_game_messages.h"
#include "harness/test_player.h"
#include "inventory/guildleve_items.h"
#include "inventory/item_persistence.h"
#include "map/map_runtime_inventory.h"
#include "map/map_runtime_movement.h"
#include "map/map_runtime_social.h"
#include "map_runtime_tests_common.h"
#include "map_settings.h"
#include "map_static_data.h"
#include "mob/monster_speeds.h"
#include "quest_journal.h"
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <sol/sol.hpp>

#include "lua/lua_host.h"
#include "lua/lua_host_runtime.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <numeric>
#include <span>
#include <sstream>

// The helpers defined in this file are used by this domain only, so they
// carry internal linkage; anything a second domain needs lives in
// map_runtime_tests_common.h instead of being copied here.

TEST_CASE("Party composition allocates a fresh group id", "[map][map-runtime-content]")
{
    constexpr std::uint64_t kFlag = bahamut::protocol::game::support::kPlayerWorkGroupFlag;

    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.eventHookExecuted = true;

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);

    auto partyAdd = [](std::uint32_t memberActorId)
    {
        bahamut::map::MapLuaRuntimeAction action;
        action.kind          = bahamut::map::MapLuaRuntimeActionKind::CurrentPartyAddMember;
        action.actorId       = 0x100;
        action.memberActorId = memberActorId;
        return action;
    };

    auto driveComposition =
        [&](std::uint32_t memberActorId) -> std::optional<std::uint64_t>
    {
        luaRuntime.eventRuntimeActions = { partyAdd(memberActorId) };
        std::optional<bahamut::protocol::SubPacket> eventStart =
            BuildEventStartPacket(0x100, 0x100, 0x100, 0, 0, 2, "partyEvent", { 0x0F });
        if (!eventStart.has_value())
        {
            return std::nullopt;
        }
        bahamut::map::MapRuntimeResult result = ProcessClientPacket(runtime, *eventStart);
        if (!result.Succeeded())
        {
            return std::nullopt;
        }
        const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
        if (session == nullptr || !session->currentParty.has_value())
        {
            return std::nullopt;
        }
        return session->currentParty->groupId;
    };

    std::optional<std::uint64_t> firstAssemblyStep  = driveComposition(0x201);
    std::optional<std::uint64_t> secondAssemblyStep = driveComposition(0x202);
    bahamut::map::MapSession*    partySession       = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((partySession != nullptr && partySession->currentParty.has_value()), "the assembled party should remain available for projection");

    partySession->currentParty->hasBeenProjected        = true;
    std::optional<std::uint64_t> changedAfterProjection = driveComposition(0x203);

    BAHAMUT_REQUIRE((firstAssemblyStep.has_value() && secondAssemblyStep.has_value() && changedAfterProjection.has_value()), "all party composition changes should apply");
    BAHAMUT_REQUIRE(firstAssemblyStep.value_or(0) == (kFlag | (1ULL << 32) | 0x100ULL), "initial party assembly should allocate ordinal 1, not the reserved solo ordinal 0");
    BAHAMUT_REQUIRE(firstAssemblyStep.value_or(0) != (kFlag | 0x100ULL), "a single-ally roster must project under an id different from the solo login id (ordinal-0 collision regression)");
    BAHAMUT_REQUIRE(secondAssemblyStep == firstAssemblyStep, "additional members before the first projection should keep the same allocated ordinal");
    BAHAMUT_REQUIRE(changedAfterProjection.value_or(0) == (kFlag | (2ULL << 32) | 0x100ULL), "a changed latched composition should advance the ordinal");
    BAHAMUT_REQUIRE(changedAfterProjection != secondAssemblyStep, "a changed projected composition must receive a fresh group id");
}

TEST_CASE("Party sync preserves the content boundary party roster", "[map][map-runtime-content]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.eventHookExecuted = true;

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::MapLuaRuntimeAction createContentArea;
    createContentArea.kind          = bahamut::map::MapLuaRuntimeActionKind::ZoneCreateContentArea;
    createContentArea.actorId       = bahamut::map::MakeDirectorActorId(23001, 0);
    createContentArea.memberActorId = 0x100;
    createContentArea.contentAreaClassPath =
        "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    createContentArea.contentAreaContentScript = "man0l01";
    createContentArea.contentAreaName          = "SimpleContent30002";
    createContentArea.directorPath             = "Quest/QuestDirectorMan0l001";

    auto partyAdd = [](std::uint32_t memberActorId)
    {
        bahamut::map::MapLuaRuntimeAction action;
        action.kind          = bahamut::map::MapLuaRuntimeActionKind::CurrentPartyAddMember;
        action.actorId       = 0x100;
        action.memberActorId = memberActorId;
        return action;
    };

    luaRuntime.eventRuntimeActions = { createContentArea, partyAdd(0x4608000B), partyAdd(0x4608000C) };
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x100, 0x100, 0, 0, 2, "contentEvent", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "party-sync-preserves setup event should build");
    BAHAMUT_REQUIRE(ProcessClientPacket(runtime, *eventStart).Succeeded(), "party-sync-preserves setup event should process");

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->currentParty.has_value() && session->currentParty->isLocalContentBoundary && session->currentParty->memberActorIds.size() == 3), "content-boundary party setup should assemble the 3-member ally roster");
    session->currentParty->hasBeenProjected         = true;
    const std::uint64_t              contentGroupId = session->currentParty->groupId;
    const std::vector<std::uint32_t> contentMembers = session->currentParty->memberActorIds;

    bahamut::map::MapRuntimeResult syncResult = runtime.Social().ProcessPartySync(
        bahamut::ipc::PartySync{ 0x100, 0x9000000000000042ULL, 0x100, { 0x100 } });

    session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(syncResult.Succeeded(), "world party sync mid-content should process");
    BAHAMUT_REQUIRE((session != nullptr && session->currentParty.has_value() && session->currentParty->isLocalContentBoundary), "a world party sync mid-content must not clear the content-boundary flag");
    BAHAMUT_REQUIRE((session != nullptr && session->currentParty->memberActorIds == contentMembers), "a world party sync mid-content must not replace the ally roster with the world's view");
    BAHAMUT_REQUIRE((session != nullptr && session->currentParty->hasBeenProjected), "a world party sync mid-content must not clear the projected latch (regression: wholesale currentParty replace)");
    BAHAMUT_REQUIRE((session != nullptr && session->currentParty->groupId == contentGroupId), "a world party sync mid-content must not re-key the content roster's group id");
}

TEST_CASE("Current party send skips an unresolvable member and ships once it resolves", "[map][map-runtime-content]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "party partial-roster setup should keep character");

    constexpr std::uint32_t kUnresolvableActorId = 0x555;
    constexpr std::uint64_t kAllocatedGroupId    = 0x8000000100000001ULL;
    session->currentParty                        = bahamut::map::MapPartyState{
        kAllocatedGroupId,
        0x100,
        { 0x100, kUnresolvableActorId },
        false,
        false
    };

    bahamut::map::EventRuntimeResult firstAttempt = runtime.Social().SendCurrentParty(0x100, 23001);
    session                                       = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(firstAttempt.Succeeded(), "party emission with an unresolvable member should not surface an error");
    BAHAMUT_REQUIRE(firstAttempt.clientSends.empty(), "party emission with an unresolvable member should ship zero packets");
    BAHAMUT_REQUIRE((session != nullptr && session->currentParty.has_value() && !session->currentParty->hasBeenProjected), "party emission with an unresolvable member should leave hasBeenProjected false");
    BAHAMUT_REQUIRE((session != nullptr && session->currentParty->groupId == kAllocatedGroupId), "party emission with an unresolvable member should keep the allocated group id for a retry");

    bahamut::map::MapContentActorState ally;
    ally.contentAreaId = 1;
    ally.actorNumber   = 1;
    ally.actorId       = kUnresolvableActorId;
    ally.uniqueId      = "PartyAlly";

    bahamut::map::MapContentAreaState area;
    area.contentAreaId  = 1;
    area.ownerSessionId = 0x100;
    area.starterActorId = 0x100;
    area.parentZoneId   = 23001;
    area.spawnedActors  = { ally };
    session->contentAreas.push_back(area);

    bahamut::map::EventRuntimeResult secondAttempt = runtime.Social().SendCurrentParty(0x100, 23001);
    session                                        = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(secondAttempt.Succeeded(), "party emission once resolved should succeed");
    BAHAMUT_REQUIRE(!secondAttempt.clientSends.empty(), "party emission once resolved should ship the full roster");
    BAHAMUT_REQUIRE((session != nullptr && session->currentParty.has_value() && session->currentParty->hasBeenProjected), "party emission once resolved should latch hasBeenProjected");
    BAHAMUT_REQUIRE((session != nullptr && session->currentParty->groupId == kAllocatedGroupId), "party emission once resolved should ship under the same retried group id");
}

// The companion band record carries displayNameId 2, the client's "[en]"
// placeholder row, so a member with a spawn-supplied name has to ship it.
TEST_CASE("Current party send names a content actor by its custom display name", "[map][map-runtime-content]")
{
    constexpr std::uint32_t kStationDisplayNameId = 2450002;
    constexpr std::size_t   kCompanionEntryOffset = 0x10 + 0x30;
    constexpr std::size_t   kStationEntryOffset   = 0x10 + (2 * 0x30);
    constexpr std::size_t   kNameIdOffset         = 0x04;
    constexpr std::size_t   kNameOffset           = 0x0E;
    constexpr std::size_t   kLayoutActorOffset    = 0x08;
    constexpr std::size_t   kLayoutNameIdOffset   = 0x0C;
    constexpr std::size_t   kLayoutNameOffset     = 0x16;

    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "party custom-name setup should keep character");

    const std::uint32_t companionActorId =
        bahamut::map::MakeContentBattleNpcActorId(151, 0, 151008);
    const std::uint32_t stationActorId =
        bahamut::map::MakeContentBattleNpcActorId(151, 0, 151010);

    bahamut::map::MapContentActorState companion;
    companion.contentAreaId     = 0;
    companion.actorNumber       = 151008;
    companion.actorId           = companionActorId;
    companion.actorClassId      = 1070053;
    companion.isBattleNpc       = true;
    companion.uniqueId          = "Path_Companion";
    companion.customDisplayName = "Oof";

    // Almxio's station record names her by displayNameId 2450002.
    bahamut::map::MapContentActorState station;
    station.contentAreaId = 0;
    station.actorNumber   = 151010;
    station.actorId       = stationActorId;
    station.actorClassId  = 1001085;
    station.uniqueId      = "Almxio";

    bahamut::map::MapContentAreaState area;
    area.contentAreaId  = 0;
    area.ownerSessionId = 0x100;
    area.starterActorId = 0x100;
    area.parentZoneId   = 151;
    area.areaName       = "SimpleContentMan20601";
    area.spawnedActors  = { companion, station };
    session->contentAreas.push_back(area);
    session->currentParty = bahamut::map::MapPartyState{
        0x8000000100000001ULL,
        0x100,
        { 0x100, companionActorId, stationActorId },
        false,
        false
    };

    bahamut::map::EventRuntimeResult result = runtime.Social().SendCurrentParty(0x100, 151);
    const std::optional<std::size_t> rosterIndex =
        FindOpcodeIndex(result.clientSends, bahamut::protocol::MapServerOpcode::GroupMembersX08);
    BAHAMUT_REQUIRE(result.Succeeded(), "party custom-name emission should succeed");
    BAHAMUT_REQUIRE(rosterIndex.has_value(), "party custom-name emission should ship GroupMembersX08");

    const bahamut::protocol::SubPacket& roster          = result.clientSends[*rosterIndex];
    const bahamut::protocol::SubPacket* companionLayout = nullptr;
    const bahamut::protocol::SubPacket* stationLayout   = nullptr;
    for (const bahamut::protocol::SubPacket& packet : result.clientSends)
    {
        if (!HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetGroupLayoutId))
        {
            continue;
        }
        const std::uint32_t memberActorId = ReadUInt32At(packet.payload, kLayoutActorOffset);
        if (memberActorId == companionActorId)
        {
            companionLayout = &packet;
        }
        else if (memberActorId == stationActorId)
        {
            stationLayout = &packet;
        }
    }

    BAHAMUT_REQUIRE(ReadUInt32At(roster.payload, kCompanionEntryOffset) == companionActorId, "the companion should hold the second roster row");
    BAHAMUT_REQUIRE(ReadUInt32At(roster.payload, kCompanionEntryOffset + kNameIdOffset) == 0xFFFFFFFFU, "a named content actor should ship no localized name id");
    BAHAMUT_REQUIRE((PayloadMatchesString(roster, kCompanionEntryOffset + kNameOffset, "Oof") && ReadUInt8At(roster.payload, kCompanionEntryOffset + kNameOffset + 3) == 0), "a named content actor should ship its custom display name");
    BAHAMUT_REQUIRE(ReadUInt32At(roster.payload, kStationEntryOffset) == stationActorId, "the station should hold the third roster row");
    BAHAMUT_REQUIRE(ReadUInt32At(roster.payload, kStationEntryOffset + kNameIdOffset) == kStationDisplayNameId, "a content actor without a custom name should keep its metadata display name id");
    BAHAMUT_REQUIRE(ReadUInt8At(roster.payload, kStationEntryOffset + kNameOffset) == 0, "a content actor without a custom name should ship an empty name");
    BAHAMUT_REQUIRE((companionLayout != nullptr && ReadUInt32At(companionLayout->payload, kLayoutNameIdOffset) == bahamut::protocol::game::support::kGroupLayoutPlayerDisplayNameId && PayloadMatchesString(*companionLayout, kLayoutNameOffset, "Oof")), "the companion layout should carry the player display-name id and the custom name");
    BAHAMUT_REQUIRE((stationLayout != nullptr && ReadUInt32At(stationLayout->payload, kLayoutNameIdOffset) == kStationDisplayNameId), "the station layout should carry its metadata display name id");
}

TEST_CASE("Zone transfer purges lose-on-zoning status", "[map][map-runtime-content]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry({ 23001 });
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.eventHookExecuted = true;

    bahamut::map::MapLuaRuntimeAction zoneChange;
    zoneChange.kind                = bahamut::map::MapLuaRuntimeActionKind::WorldManagerDoZoneChange;
    zoneChange.actorId             = 0x100;
    zoneChange.destinationZoneId   = 23001;
    zoneChange.spawnType           = 2;
    zoneChange.destinationPosition = bahamut::map::CharacterPosition{ 9.000, 8.000, 7.000, 1.500 };
    luaRuntime.eventRuntimeActions = { zoneChange };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "zone-transfer purge should have a primed session");

    bahamut::map::StatusEffect lost;
    lost.id    = bahamut::map::ToEffectId(1001);
    lost.flags = bahamut::map::status_effect_flag::kLostOnZone;
    session->statusEffects.Add(lost);
    bahamut::map::StatusEffect keep;
    keep.id = bahamut::map::ToEffectId(1002);
    session->statusEffects.Add(keep);
    session->character->statusEffects.push_back(
        bahamut::map::CharacterStatusEffect{
            bahamut::map::kCharacterStatusEffectIdBase + 1001, 0, 0, 0, 0, 0 });
    session->character->statusEffects.push_back(
        bahamut::map::CharacterStatusEffect{
            bahamut::map::kCharacterStatusEffectIdBase + 1002, 0, 0, 0, 0, 0 });

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x100, 0x100, 0, 0, 2, "warpTrigger", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "zone-transfer purge event-start should build");
    bahamut::map::MapRuntimeResult result = ProcessClientPacket(runtime, *eventStart);

    const bahamut::map::MapSession* after         = runtime.Sessions().GetSession(0x100);
    const bool                      mirrorHasLost = after != nullptr && after->character.has_value() && std::any_of(after->character->statusEffects.begin(), after->character->statusEffects.end(), [](const bahamut::map::CharacterStatusEffect& row)
                                                                                                                    {
                                                                                                   return row.statusId == bahamut::map::kCharacterStatusEffectIdBase + 1001;
                                                                                                                    });
    const bool                      mirrorHasKeep = after != nullptr && after->character.has_value() && std::any_of(after->character->statusEffects.begin(), after->character->statusEffects.end(), [](const bahamut::map::CharacterStatusEffect& row)
                                                                                                                    {
                                                                                                   return row.statusId == bahamut::map::kCharacterStatusEffectIdBase + 1002;
                                                                                                                    });

    BAHAMUT_REQUIRE(result.Succeeded(), "the same-zone transfer should save");
    BAHAMUT_REQUIRE((result.zoneInPlans.size() == 1 && result.zoneInPlans[0].kind == bahamut::map::ZoneInKind::Transfer), "the zone-change should run a transfer zone-in");
    BAHAMUT_REQUIRE((after != nullptr && !after->statusEffects.Has(bahamut::map::ToEffectId(1001))), "the LOSE_ON_ZONING effect should be purged from the live container at the zone boundary");
    BAHAMUT_REQUIRE((after != nullptr && after->statusEffects.Has(bahamut::map::ToEffectId(1002))), "a non-LOSE_ON_ZONING effect should survive the zone transfer");
    BAHAMUT_REQUIRE(!mirrorHasLost, "the LOSE_ON_ZONING effect should be purged from the persistence mirror");
    BAHAMUT_REQUIRE(mirrorHasKeep, "the surviving effect should remain in the persistence mirror");
}

// Player effects carry no native flags, so the catalog LOSE_ON_ZONING flag
// decides what a zone transfer removes.
TEST_CASE("Status loss flags: zone transfer removes player Stealth and keeps an unflagged status", "[map][map-runtime-content][status]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry({ 23001 });
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.eventHookExecuted = true;

    bahamut::map::MapLuaRuntimeAction zoneChange;
    zoneChange.kind                = bahamut::map::MapLuaRuntimeActionKind::WorldManagerDoZoneChange;
    zoneChange.actorId             = 0x100;
    zoneChange.destinationZoneId   = 23001;
    zoneChange.spawnType           = 2;
    zoneChange.destinationPosition = bahamut::map::CharacterPosition{ 9.000, 8.000, 7.000, 1.500 };
    luaRuntime.eventRuntimeActions = { zoneChange };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    PrimeLoggedInRuntime(runtime);

    // Seed words from sql/status_effects.sql: Stealth carries the zoning bit
    // (0x2 in the script layout); Haste does not.
    bahamut::map::StatusEffectCatalog catalog;
    catalog.Add(223201U, { false, 30331 }, bahamut::map::AddPolicy::Replace, 536871323U);
    catalog.Add(223002U, { false, 30331 }, bahamut::map::AddPolicy::Replace, 9U);
    runtime.SetStatusEffectCatalog(std::move(catalog));

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "the test should have a primed session");
    session->character->statusEffects.clear();
    session->statusEffects.RemoveAll();
    BAHAMUT_REQUIRE(runtime.AddActorStatusEffect(0x100, 0x100, 223201U, 1U, 0U, UINT32_MAX, 0U).Succeeded(), "Stealth should apply");
    BAHAMUT_REQUIRE(runtime.AddActorStatusEffect(0x100, 0x100, 223002U, 1U, 0U, UINT32_MAX, 0U).Succeeded(), "Haste should apply");

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x100, 0x100, 0, 0, 2, "warpTrigger", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "the test event-start should build");
    bahamut::map::MapRuntimeResult result = ProcessClientPacket(runtime, *eventStart);
    BAHAMUT_REQUIRE((result.Succeeded() && result.zoneInPlans.size() == 1 && result.zoneInPlans[0].kind == bahamut::map::ZoneInKind::Transfer), "the test should run a transfer zone-in");

    const bahamut::map::MapSession* after = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((after != nullptr && after->character.has_value()), "the test session should survive the transfer");
    const auto mirrorHas = [after](const std::uint32_t id)
    {
        return std::any_of(after->character->statusEffects.begin(), after->character->statusEffects.end(), [id](const bahamut::map::CharacterStatusEffect& row)
                           {
                               return row.statusId == id;
                           });
    };
    BAHAMUT_REQUIRE(mirrorHas(223002U), "the test status without the zoning bit should survive");
    BAHAMUT_REQUIRE(after->statusEffects.Has(bahamut::map::ToEffectId(23002)), "the test live status without the zoning bit should survive");
    CHECK_FALSE(mirrorHas(223201U));
    CHECK_FALSE(after->statusEffects.Has(bahamut::map::ToEffectId(23201)));
}

TEST_CASE("A failed zone transfer preserves lose-on-zoning status", "[map][map-runtime-content]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    RegisterAchievementSummaryFixture(characterInterface.db);
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ 23001, 24002 });
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.eventHookExecuted = true;

    bahamut::map::MapLuaRuntimeAction zoneChange;
    zoneChange.kind                = bahamut::map::MapLuaRuntimeActionKind::WorldManagerDoZoneChange;
    zoneChange.actorId             = 0x100;
    zoneChange.destinationZoneId   = 24002;
    zoneChange.spawnType           = 2;
    zoneChange.destinationPosition = bahamut::map::CharacterPosition{ 9.000, 8.000, 7.000, 1.500 };
    luaRuntime.eventRuntimeActions = { zoneChange };

    bahamut::map::SeededMapRuntime runtime(
        zoneRegistry,
        luaRuntime);

    runtime.EnableAchievementLookup();
    PrimeLoggedInRuntime(runtime);

    characterInterface.db.onFailure(std::string(bahamut::map::kGetLatestAchievementsSql), 0);

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "rejected-transfer preservation should have a primed session");

    bahamut::map::StatusEffect lost;
    lost.id    = bahamut::map::ToEffectId(1001);
    lost.flags = bahamut::map::status_effect_flag::kLostOnZone;
    session->statusEffects.Add(lost);
    session->character->statusEffects.push_back(
        bahamut::map::CharacterStatusEffect{
            bahamut::map::kCharacterStatusEffectIdBase + 1001, 0, 0, 0, 0, 0 });

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x100, 0x100, 0, 0, 2, "badWarpTrigger", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "failed-transfer event-start should build");

    bahamut::map::MapRuntimeResult  result = ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapSession* after  = runtime.Sessions().GetSession(0x100);
    const bool                      mirrorHasLost =
        after != nullptr && after->character.has_value() &&
        std::any_of(
            after->character->statusEffects.begin(),
            after->character->statusEffects.end(),
            [](const bahamut::map::CharacterStatusEffect& row)
            {
                return row.statusId == bahamut::map::kCharacterStatusEffectIdBase + 1001;
            });

    BAHAMUT_REQUIRE(!result.Succeeded(), "an achievement-summary failure should abort the transfer");
    BAHAMUT_REQUIRE((result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed && result.achievementRepositoryError == bahamut::map::AchievementRepositoryError::QueryFailed), "the failed Lua action should preserve the achievement repository cause");
    BAHAMUT_REQUIRE((result.zoneInPlans.size() == 1 && result.zoneInPlans[0].Succeeded()), "the failed transfer should retain its validated zone-in plan");
    BAHAMUT_REQUIRE((after != nullptr && after->statusEffects.Has(bahamut::map::ToEffectId(1001))), "a failed transfer must preserve the live LOSE_ON_ZONING effect");
    BAHAMUT_REQUIRE(mirrorHasLost, "a failed transfer must preserve the persistence mirror row");
}

TEST_CASE("Content finish resets the minimum HP lock", "[map][map-runtime-content]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    const std::uint32_t directorActorId = bahamut::map::MakeDirectorActorId(23001, 0);

    bahamut::map::MapLuaRuntimeAction createContentArea;
    createContentArea.kind          = bahamut::map::MapLuaRuntimeActionKind::ZoneCreateContentArea;
    createContentArea.actorId       = directorActorId;
    createContentArea.memberActorId = 0x100;
    createContentArea.contentAreaClassPath =
        "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    createContentArea.contentAreaContentScript = "man0l01";
    createContentArea.contentAreaName          = "SimpleContent30002";
    createContentArea.directorPath             = "Quest/QuestDirectorMan0l001";

    bahamut::map::MapLuaRuntimeAction hpLock;
    hpLock.kind          = bahamut::map::MapLuaRuntimeActionKind::PlayerSetMod;
    hpLock.actorId       = 0x100;
    hpLock.modifierId    = 114;
    hpLock.modifierValue = 1;

    bahamut::map::MapLuaRuntimeAction contentFinished;
    contentFinished.kind          = bahamut::map::MapLuaRuntimeActionKind::ContentAreaContentFinished;
    contentFinished.contentAreaId = 0;

    luaRuntime.runtimeActions = { createContentArea, hpLock, contentFinished };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "content-finished hp-lock setup packets should build");
    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "content-finished hp-lock stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    const bool hasHpLock = session != nullptr && std::any_of(session->actorModifiers.begin(), session->actorModifiers.end(), [](const bahamut::map::MapActorModifierState& modifier)
                                                             {
                                                                 return modifier.modifierId == 114;
                                                             });

    BAHAMUT_REQUIRE(result.Succeeded(), "content-finished hp-lock stream should process");
    BAHAMUT_REQUIRE((session != nullptr && session->contentAreas.size() == 1 && session->contentAreas[0].isFinished), "content-finished hp-lock content area should be finished");
    BAHAMUT_REQUIRE(!hasHpLock, "contentFinished should reset the MinimumHpLock modifier in C++");
}

// Modifier 114 on a content battle npc. The man0u1 coliseum gladiator carries
// it because the match is an unwinnable scripted loss; a gladiator that could
// die would drop out of the roster and strand the content script's onUpdate.
TEST_CASE("Content actor minimum HP lock pins a mob at one HP", "[map][map-runtime-content]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;

    constexpr std::uint32_t kMobActorId = 0x700;

    bahamut::map::MapLuaRuntimeAction hpLock;
    hpLock.kind                    = bahamut::map::MapLuaRuntimeActionKind::ContentActorSetMod;
    hpLock.actorId                 = kMobActorId;
    hpLock.modifierId              = 114;
    hpLock.modifierValue           = 1;
    luaRuntime.eventRuntimeActions = { hpLock };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::MobState& mob = runtime.Mobs().GetOrCreate(kMobActorId);
    mob.actorId                 = kMobActorId;
    mob.classId                 = 2201407;
    mob.hpMax                   = 50;
    mob.hp                      = 50;

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x200, kEventOwnerActorId, 0x400, 0x500, 2, "talkDefault", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "content actor hp-lock EventStart should build");

    bahamut::map::MapRuntimeResult setMod = ProcessClientPacket(runtime, *eventStart);
    BAHAMUT_REQUIRE(setMod.Succeeded(), "content actor hp-lock setMod batch should process");

    bahamut::map::MapMobDamageResult overkill =
        runtime.DamageMob(kMobActorId, 0x100, 9999);
    const bahamut::map::MobState* pinned = runtime.Mobs().Get(kMobActorId);

    BAHAMUT_REQUIRE(overkill.Succeeded(), "damaging a locked content actor should succeed");
    BAHAMUT_REQUIRE((pinned != nullptr && pinned->minimumHpLock), "ContentActorSetMod 114 should store MinimumHpLock on the mob");
    BAHAMUT_REQUIRE((pinned != nullptr && pinned->hp == 1), "a locked content actor should be pinned at 1 HP");
    BAHAMUT_REQUIRE((pinned != nullptr && pinned->currentAIState != bahamut::map::MobAIState::Dead), "a locked content actor should never enter the Dead state");
}

// An opening ally strikes for half damage: setMod 132 is a percent on a content
// actor, read back as the mob's outgoing damage multiplier.
TEST_CASE("Content actor damage modifier scales outgoing damage by percent", "[map][map-runtime-content]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;

    constexpr std::uint32_t kHalvedActorId = 0x700;
    constexpr std::uint32_t kMutedActorId  = 0x701;

    bahamut::map::MapLuaRuntimeAction halved;
    halved.kind                             = bahamut::map::MapLuaRuntimeActionKind::ContentActorSetMod;
    halved.actorId                          = kHalvedActorId;
    halved.modifierId                       = 132;
    halved.modifierValue                    = -50;
    bahamut::map::MapLuaRuntimeAction muted = halved;
    muted.actorId                           = kMutedActorId;
    muted.modifierValue                     = -250;
    // The mob counter modifier id must not be read as an outgoing percent.
    constexpr std::uint32_t           kCounterActorId = 0x702;
    bahamut::map::MapLuaRuntimeAction counter         = halved;
    counter.actorId                                   = kCounterActorId;
    counter.modifierId                                = 58;
    luaRuntime.eventRuntimeActions                    = { halved, muted, counter };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);

    for (const std::uint32_t actorId : { kHalvedActorId, kMutedActorId, kCounterActorId })
    {
        bahamut::map::MobState& mob = runtime.Mobs().GetOrCreate(actorId);
        mob.actorId                 = actorId;
        mob.classId                 = 2201407;
        mob.hpMax                   = 50;
        mob.hp                      = 50;
    }
    // The percent applies to the spawn row's multiplier, and a repeat replaces it.
    runtime.Mobs().GetOrCreate(kHalvedActorId).combatDamageMultiplier = 2.0;
    luaRuntime.eventRuntimeActions.push_back(halved);

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x200, kEventOwnerActorId, 0x400, 0x500, 2, "talkDefault", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "content actor damage setMod EventStart should build");

    bahamut::map::MapRuntimeResult setMod = ProcessClientPacket(runtime, *eventStart);
    BAHAMUT_REQUIRE(setMod.Succeeded(), "content actor damage setMod batch should process");

    const bahamut::map::MobState* halvedMob = runtime.Mobs().Get(kHalvedActorId);
    const bahamut::map::MobState* mutedMob  = runtime.Mobs().Get(kMutedActorId);
    BAHAMUT_REQUIRE((halvedMob != nullptr && halvedMob->combatDamageMultiplier == 1.0), "ContentActorSetMod 132 of -50 applied twice should halve the spawn multiplier once");
    const bahamut::map::MobState* counterMob = runtime.Mobs().Get(kCounterActorId);
    BAHAMUT_REQUIRE((counterMob != nullptr && counterMob->combatDamageMultiplier == 1.0), "modifier 58 should leave the damage multiplier alone");
    BAHAMUT_REQUIRE((mutedMob != nullptr && mutedMob->combatDamageMultiplier == 0.0), "a percent below -100 should floor the multiplier at zero");
}

// despawnActor on a battle NPC the caller's own duty spawned is a removal, not a
// kill: the man300 fighters leave the field with no kill hook, no mobkill or
// roster-cleared battleComplete signal, no dead state and no corpse.
TEST_CASE("Content mob despawn is non-lethal", "[map][map-runtime-content]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;

    constexpr std::uint32_t kFighterActorId   = 0x700;
    constexpr std::uint32_t kAllyActorId      = 0x701;
    constexpr std::uint64_t kDutyCoroutineId  = 0xB77;
    constexpr std::uint32_t kFighterClassId   = 2206404;
    constexpr std::uint32_t kCompanionClassId = 1070005;

    bahamut::map::MapLuaRuntimeAction despawn;
    despawn.kind                   = bahamut::map::MapLuaRuntimeActionKind::WorldManagerDespawnActor;
    despawn.actorId                = kFighterActorId;
    luaRuntime.eventRuntimeActions = { despawn };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "non-lethal despawn session should log in");
    // An active quest lets the onKillBNpc guard catch a removal that dispatches a kill.
    session->character->scenarioQuests.push_back({ 0, 110015, "{}", 1, 0 });

    // The fighter is the only hostile, so a kill would clear the roster and
    // answer with battleComplete.
    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = 0;
    contentArea.ownerSessionId  = 0x100;
    contentArea.starterActorId  = session->character->id;
    contentArea.parentZoneId    = session->zoneId;
    contentArea.areaName        = "SimpleContentMan30001";
    contentArea.directorActorId = bahamut::map::MakeDirectorActorId(session->zoneId, 0);
    const auto addMember        = [&contentArea](std::uint32_t actorId, std::uint32_t actorClassId, bool isHostile)
    {
        bahamut::map::MapContentActorState member;
        member.actorId      = actorId;
        member.actorClassId = actorClassId;
        member.isBattleNpc  = true;
        member.isHostile    = isHostile;
        contentArea.spawnedActorIds.push_back(actorId);
        contentArea.spawnedActors.push_back(std::move(member));
    };
    addMember(kFighterActorId, kFighterClassId, true);
    addMember(kAllyActorId, kCompanionClassId, false);
    const std::uint32_t directorActorId = contentArea.directorActorId;
    session->contentAreas.push_back(std::move(contentArea));
    session->streamedActorIds.push_back(kFighterActorId);
    session->streamedActorIds.push_back(kAllyActorId);

    // The fighter sits on its MinimumHpLock floor, as a withdrawn fighter does.
    bahamut::map::MobState& fighter = runtime.Mobs().GetOrCreate(kFighterActorId);
    fighter.actorId                 = kFighterActorId;
    fighter.classId                 = kFighterClassId;
    fighter.zoneId                  = session->zoneId;
    fighter.owningSessionId         = 0x100;
    fighter.owningContentAreaId     = 0;
    fighter.isHostile               = true;
    fighter.minimumHpLock           = true;
    fighter.hpMax                   = 2400;
    fighter.hp                      = 1;
    fighter.currentAIState          = bahamut::map::MobAIState::Engaged;
    fighter.enmity.AddEnmity(0x100, 100.0);

    bahamut::map::MobState& ally = runtime.Mobs().GetOrCreate(kAllyActorId);
    ally.actorId                 = kAllyActorId;
    ally.classId                 = kCompanionClassId;
    ally.zoneId                  = session->zoneId;
    ally.owningSessionId         = 0x100;
    ally.owningContentAreaId     = 0;
    ally.hpMax                   = 2400;
    ally.hp                      = 2400;
    ally.currentAIState          = bahamut::map::MobAIState::Engaged;
    ally.enmity.AddEnmity(kFighterActorId, 100.0);

    // The duty's director waiter, parked on the win signal.
    bahamut::map::MapEventCoroutineWait dutyWait;
    dutyWait.coroutineId             = kDutyCoroutineId;
    dutyWait.actorId                 = 0x100;
    dutyWait.eventOwner              = directorActorId;
    dutyWait.waitKind                = bahamut::map::MapCoroutineWaitKind::Signal;
    dutyWait.signalName              = "battleComplete";
    session->backgroundCoroutineWait = dutyWait;

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x200, kEventOwnerActorId, 0x400, 0x500, 2, "talkDefault", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "non-lethal despawn EventStart should build");

    bahamut::map::MapRuntimeResult            despawnResult = ProcessClientPacket(runtime, *eventStart);
    std::vector<bahamut::protocol::SubPacket> sends         = despawnResult.clientSends;
    for (bahamut::protocol::SubPacket& packet : runtime.DrainPendingSessionSends(0x100))
    {
        sends.push_back(std::move(packet));
    }

    bool sentDeadState = false;
    for (const bahamut::protocol::SubPacket& packet : sends)
    {
        if (packet.header.sourceId == kFighterActorId &&
            HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorState) &&
            !packet.payload.empty() &&
            packet.payload[0] == static_cast<std::uint8_t>(bahamut::protocol::map::kSetActorStateDead))
        {
            sentDeadState = true;
        }
    }

    session                            = runtime.Sessions().GetSession(0x100);
    const bahamut::map::MobState* peer = runtime.Mobs().Get(kAllyActorId);
    const bool                    stillParked =
        session != nullptr && session->backgroundCoroutineWait.has_value() &&
        session->backgroundCoroutineWait->coroutineId == kDutyCoroutineId &&
        session->backgroundCoroutineWait->waitKind == bahamut::map::MapCoroutineWaitKind::Signal &&
        session->backgroundCoroutineWait->signalName == "battleComplete";

    BAHAMUT_REQUIRE(despawnResult.Succeeded(), "despawnActor on an owned content monster should succeed");
    BAHAMUT_REQUIRE(ContainsOpcodeFromSource(sends, bahamut::protocol::MapServerOpcode::RemoveActor, kFighterActorId), "the removed fighter should leave the client through RemoveActor");
    BAHAMUT_REQUIRE(!sentDeadState, "a non-lethal removal should never send the fighter's dead state");
    BAHAMUT_REQUIRE(runtime.Mobs().Get(kFighterActorId) == nullptr, "a non-lethal removal should drop the monster row, leaving no corpse");
    BAHAMUT_REQUIRE((session != nullptr && session->contentAreas.size() == 1 && session->contentAreas[0].spawnedActors[0].isDefeated), "the removed fighter's roster member should count as defeated");
    BAHAMUT_REQUIRE((session != nullptr && std::find(session->streamedActorIds.begin(), session->streamedActorIds.end(), kFighterActorId) == session->streamedActorIds.end()), "the removed fighter should leave the session's stream set");
    BAHAMUT_REQUIRE((peer != nullptr && !peer->enmity.EnmityForEntity(kFighterActorId).has_value()), "the ally should drop its enmity on the removed fighter");
    BAHAMUT_REQUIRE(stillParked, "the duty waiter should stay parked on battleComplete");
    BAHAMUT_REQUIRE((session != nullptr && session->pendingLuaSignals.empty()), "a non-lethal removal should raise no battleComplete or mobkill signal");
    BAHAMUT_REQUIRE(luaRuntime.eventResumeCalls.empty(), "a non-lethal removal should resume no parked coroutine");
    BAHAMUT_REQUIRE(luaRuntime.questKillHookCalls.empty(), "a non-lethal removal should dispatch no onKillBNpc");
}

// setAttackable(false) on a fighter the caller's own duty spawned takes it out
// of combat and keeps it on the field: the man300 fighters stay put once
// subdued, and no attack, battle command or damage reaches them.
TEST_CASE("An unattackable content mob takes no damage", "[map][map-runtime-content]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;

    constexpr std::uint32_t kFighterActorId     = 0x700;
    constexpr std::uint32_t kAllyActorId        = 0x701;
    constexpr std::uint32_t kFighterClassId     = 2206404;
    constexpr std::uint32_t kCompanionClassId   = 1070005;
    constexpr std::uint32_t kFighterHp          = 1200;
    constexpr std::uint16_t kWhirlwindCommandId = 11001U;

    bahamut::map::MapLuaRuntimeAction setUnattackable;
    setUnattackable.kind           = bahamut::map::MapLuaRuntimeActionKind::ContentActorSetAttackable;
    setUnattackable.actorId        = kFighterActorId;
    setUnattackable.modifierValue  = 0;
    luaRuntime.eventRuntimeActions = { setUnattackable };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.BattleCommands().Register(
        kWhirlwindCommandId,
        bahamut::map::BattleCommandSpec{
            bahamut::map::BattleCommandType::WeaponSkill,
            "actions/weaponskill/Whirlwind" });

    PrimeLoggedInRuntime(runtime);

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "unattackable session should log in");
    const std::uint32_t playerActorId = session->character->id;

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = 0;
    contentArea.ownerSessionId  = 0x100;
    contentArea.starterActorId  = playerActorId;
    contentArea.parentZoneId    = session->zoneId;
    contentArea.areaName        = "SimpleContentMan30001";
    contentArea.directorActorId = bahamut::map::MakeDirectorActorId(session->zoneId, 0);
    const auto addMember        = [&contentArea](std::uint32_t actorId, std::uint32_t actorClassId, bool isHostile)
    {
        bahamut::map::MapContentActorState member;
        member.actorId      = actorId;
        member.actorClassId = actorClassId;
        member.isBattleNpc  = true;
        member.isHostile    = isHostile;
        contentArea.spawnedActorIds.push_back(actorId);
        contentArea.spawnedActors.push_back(std::move(member));
    };
    addMember(kFighterActorId, kFighterClassId, true);
    addMember(kAllyActorId, kCompanionClassId, false);
    session->character->currentPrivateArea       = contentArea.areaName;
    session->character->currentPrivateAreaType   = contentArea.privateAreaType;
    session->character->currentContentInstanceId = bahamut::map::ContentInstanceIdOf(contentArea);
    session->character->parameters.tp            = 0;
    session->contentAreas.push_back(std::move(contentArea));
    session->streamedActorIds.push_back(kFighterActorId);
    session->streamedActorIds.push_back(kAllyActorId);

    // The fighter carries MinimumHpLock and is mid-fight, as a man300 fighter is.
    bahamut::map::MobState& fighter = runtime.Mobs().GetOrCreate(kFighterActorId);
    fighter.classId                 = kFighterClassId;
    fighter.zoneId                  = session->zoneId;
    fighter.owningSessionId         = 0x100;
    fighter.owningContentAreaId     = 0;
    fighter.isHostile               = true;
    fighter.minimumHpLock           = true;
    fighter.hpMax                   = 2400;
    fighter.hp                      = kFighterHp;
    fighter.position                = session->character->position;
    fighter.currentAIState          = bahamut::map::MobAIState::Engaged;
    fighter.enmity.AddEnmity(playerActorId, 100.0);

    bahamut::map::MobState& ally = runtime.Mobs().GetOrCreate(kAllyActorId);
    ally.classId                 = kCompanionClassId;
    ally.zoneId                  = session->zoneId;
    ally.owningSessionId         = 0x100;
    ally.owningContentAreaId     = 0;
    ally.hpMax                   = 2400;
    ally.hp                      = 2400;
    ally.currentAIState          = bahamut::map::MobAIState::Engaged;
    ally.enmity.AddEnmity(kFighterActorId, 100.0);

    // Before the flag drops, the fighter is a valid target: the engage
    // succeeds and the weaponskill fails only on TP.
    const bahamut::map::EventRuntimeResult         engaged = runtime.EngagePlayer(0x100, kFighterActorId);
    const bahamut::map::MapCastBattleCommandResult tpShort =
        runtime.CastBattleCommand(0x100, kWhirlwindCommandId, kFighterActorId, 0U);
    BAHAMUT_REQUIRE((engaged.Succeeded() && session->attackTarget == kFighterActorId), "the player should engage the fighter before it is subdued");
    BAHAMUT_REQUIRE(tpShort.error == bahamut::map::MapCastBattleCommandError::InsufficientTp, "the fighter should resolve as a hostile target before it is subdued");

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x200, kEventOwnerActorId, 0x400, 0x500, 2, "talkDefault", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "unattackable EventStart should build");

    bahamut::map::MapRuntimeResult            applied = ProcessClientPacket(runtime, *eventStart);
    std::vector<bahamut::protocol::SubPacket> sends   = applied.clientSends;
    for (bahamut::protocol::SubPacket& packet : runtime.DrainPendingSessionSends(0x100))
    {
        sends.push_back(std::move(packet));
    }

    const auto sentStateIn = [](const std::vector<bahamut::protocol::SubPacket>& packets,
                                std::uint32_t                                    sourceId,
                                std::uint32_t                                    mainState)
    {
        return std::any_of(
            packets.begin(),
            packets.end(),
            [sourceId, mainState](const bahamut::protocol::SubPacket& packet)
            {
                return packet.header.sourceId == sourceId &&
                       HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorState) &&
                       !packet.payload.empty() &&
                       packet.payload[0] == static_cast<std::uint8_t>(mainState);
            });
    };
    const auto sentState = [&sends, &sentStateIn](std::uint32_t sourceId, std::uint32_t mainState)
    {
        return sentStateIn(sends, sourceId, mainState);
    };

    session                               = runtime.Sessions().GetSession(0x100);
    const bahamut::map::MobState* subdued = runtime.Mobs().Get(kFighterActorId);
    const bahamut::map::MobState* peer    = runtime.Mobs().Get(kAllyActorId);
    BAHAMUT_REQUIRE(applied.Succeeded(), "setAttackable(false) on an owned content monster should apply");
    BAHAMUT_REQUIRE((subdued != nullptr && !subdued->isAttackable), "ContentActorSetAttackable should clear the monster's attackable flag");
    BAHAMUT_REQUIRE((subdued != nullptr && subdued->currentAIState == bahamut::map::MobAIState::Idle && subdued->enmity.Size() == 0), "the subdued fighter should drop its enmity and go idle");
    BAHAMUT_REQUIRE((peer != nullptr && !peer->enmity.EnmityForEntity(kFighterActorId).has_value()), "the ally should drop its enmity on the subdued fighter");
    BAHAMUT_REQUIRE((session != nullptr && session->attackTarget == bahamut::protocol::map::kSetTargetNoAttackTarget && !session->isAutoAttackEnabled), "the player attacking the fighter should be disengaged");
    BAHAMUT_REQUIRE(sentState(playerActorId, bahamut::protocol::map::kSetActorStatePassive), "the disengage should send the player's passive mode change");
    BAHAMUT_REQUIRE(sentState(kFighterActorId, bahamut::protocol::map::kSetActorStatePassive), "the fighter should leave combat with the passive state trio");

    // Each gate below is checked on its own, so every one that fails reports.

    const bahamut::map::MapMobDamageResult overkill =
        runtime.DamageMob(kFighterActorId, playerActorId, 9999);
    subdued = runtime.Mobs().Get(kFighterActorId);
    BAHAMUT_REQUIRE((overkill.Succeeded() && overkill.clientSends.empty()), "damaging a subdued fighter should send nothing");
    BAHAMUT_REQUIRE((subdued != nullptr && subdued->hp == kFighterHp), "damage should leave a subdued fighter's HP unchanged");
    BAHAMUT_REQUIRE((subdued != nullptr && subdued->enmity.Size() == 0 && subdued->currentAIState == bahamut::map::MobAIState::Idle), "damage should not put a subdued fighter back into combat");

    const bahamut::map::EventRuntimeResult refusedEngage = runtime.EngagePlayer(0x100, kFighterActorId);
    session->character->actorState                       = bahamut::protocol::map::kSetActorStateActive;
    const bahamut::map::MapCastBattleCommandResult refusedCast =
        runtime.CastBattleCommand(0x100, kWhirlwindCommandId, kFighterActorId, 0U);
    BAHAMUT_REQUIRE(refusedEngage.error == bahamut::map::EventRuntimeError::InvalidArgument, "engaging a subdued fighter should be refused");
    BAHAMUT_REQUIRE(refusedCast.error == bahamut::map::MapCastBattleCommandError::MissingTarget, "a battle command on a subdued fighter should find no target");

    // A swing armed by some other path disengages on the next auto-attack tick.
    session->character->actorState = bahamut::protocol::map::kSetActorStateActive;
    session->attackTarget          = kFighterActorId;
    session->isAutoAttackEnabled   = true;
    const bahamut::map::MapBattleCommandTickResult swing =
        runtime.TickBattleCommandsAt(0x100, 100000);
    for (const bahamut::protocol::SubPacket& packet : swing.clientSends)
    {
        sends.push_back(packet);
    }
    BAHAMUT_REQUIRE((session->attackTarget == bahamut::protocol::map::kSetTargetNoAttackTarget && !session->isAutoAttackEnabled), "the auto-attack tick should disengage from a subdued fighter");
    BAHAMUT_REQUIRE(sentStateIn(swing.clientSends, playerActorId, bahamut::protocol::map::kSetActorStatePassive), "the auto-attack disengage should send the passive mode change");

    // Enmity a script seeds afterwards never restarts the fight.
    runtime.Mobs().GetOrCreate(kFighterActorId).enmity.AddEnmity(playerActorId, 30.0);
    const bahamut::map::MapMobTickResult tick =
        runtime.TickMobAt(kFighterActorId, 100000);
    for (const bahamut::protocol::SubPacket& packet : tick.clientSends)
    {
        sends.push_back(packet);
    }
    subdued = runtime.Mobs().Get(kFighterActorId);
    BAHAMUT_REQUIRE((subdued != nullptr && subdued->enmity.Size() == 0 && subdued->currentAIState == bahamut::map::MobAIState::Idle), "the monster tick should keep a subdued fighter idle with no enmity");
    BAHAMUT_REQUIRE(!sentState(kFighterActorId, bahamut::protocol::map::kSetActorStateActive), "a subdued fighter should never re-enter the Active state");

    BAHAMUT_REQUIRE(!sentState(kFighterActorId, bahamut::protocol::map::kSetActorStateDead), "a subdued fighter should never be sent the dead state");
    BAHAMUT_REQUIRE(!ContainsOpcodeFromSource(sends, bahamut::protocol::MapServerOpcode::RemoveActor, kFighterActorId), "a subdued fighter should stay on the field");
    BAHAMUT_REQUIRE(runtime.Mobs().Get(kFighterActorId) != nullptr, "a subdued fighter should keep its monster row");
}

// Which roster, if any, holds the monster the caller asks to despawn.
enum class DespawnRefusalHolder
{
    None,
    OtherSessionArea,
    CallerFinishedArea,
};

static void ExpectContentMonsterDespawnRefused(
    DespawnRefusalHolder holderKind,
    std::string_view     label)
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(MakeCharacter()));
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;

    constexpr std::uint32_t                kMonsterActorId  = 0x700;
    constexpr std::uint32_t                kCallerSessionId = 0x100;
    constexpr std::uint32_t                kOtherSessionId  = 0x300;
    constexpr std::array<std::uint32_t, 2> kSessionIds      = { kCallerSessionId, kOtherSessionId };

    bahamut::map::MapLuaRuntimeAction despawn;
    despawn.kind                   = bahamut::map::MapLuaRuntimeActionKind::WorldManagerDespawnActor;
    despawn.actorId                = kMonsterActorId;
    luaRuntime.eventRuntimeActions = { despawn };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);
    PrimeSecondSession(characterFixtures, runtime, kOtherSessionId);

    bahamut::map::MapSession* caller = runtime.Sessions().GetSession(kCallerSessionId);
    bahamut::map::MapSession* other  = runtime.Sessions().GetSession(kOtherSessionId);
    BAHAMUT_REQUIRE((caller != nullptr && caller->character.has_value() && other != nullptr && other->character.has_value()), std::string(label) + ": despawn refusal sessions should log in");
    caller->streamedActorIds.push_back(kMonsterActorId);
    other->streamedActorIds.push_back(kMonsterActorId);

    bahamut::map::MobState& monster = runtime.Mobs().GetOrCreate(kMonsterActorId);
    monster.actorId                 = kMonsterActorId;
    monster.classId                 = 2206404;
    monster.zoneId                  = caller->zoneId;
    monster.isHostile               = true;
    monster.hpMax                   = 50;
    monster.hp                      = 50;

    bahamut::map::MapSession* holder = holderKind == DespawnRefusalHolder::OtherSessionArea     ? other
                                       : holderKind == DespawnRefusalHolder::CallerFinishedArea ? caller
                                                                                                : nullptr;
    if (holder != nullptr)
    {
        bahamut::map::MapContentAreaState contentArea;
        contentArea.contentAreaId   = 0;
        contentArea.ownerSessionId  = holder->sessionId;
        contentArea.starterActorId  = holder->character->id;
        contentArea.parentZoneId    = holder->zoneId;
        contentArea.areaName        = "SimpleContentMan30001";
        contentArea.directorActorId = bahamut::map::MakeDirectorActorId(holder->zoneId, 0);
        contentArea.isFinished      = holderKind == DespawnRefusalHolder::CallerFinishedArea;

        bahamut::map::MapContentActorState member;
        member.actorId      = kMonsterActorId;
        member.actorClassId = monster.classId;
        member.isBattleNpc  = true;
        member.isHostile    = true;
        contentArea.spawnedActorIds.push_back(kMonsterActorId);
        contentArea.spawnedActors.push_back(std::move(member));
        holder->contentAreas.push_back(std::move(contentArea));

        monster.owningSessionId     = holder->sessionId;
        monster.owningContentAreaId = 0;
    }

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(kCallerSessionId, 0x200, kEventOwnerActorId, 0x400, 0x500, 2, "talkDefault", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), std::string(label) + ": despawn refusal EventStart should build");

    bahamut::map::MapRuntimeResult            refused = ProcessClientPacket(runtime, *eventStart);
    std::vector<bahamut::protocol::SubPacket> sends   = refused.clientSends;
    for (const std::uint32_t sessionId : kSessionIds)
    {
        for (bahamut::protocol::SubPacket& packet : runtime.DrainPendingSessionSends(sessionId))
        {
            sends.push_back(std::move(packet));
        }
    }

    BAHAMUT_REQUIRE((!refused.Succeeded() && refused.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed), std::string(label) + ": despawnActor should fail the Lua action");
    BAHAMUT_REQUIRE(refused.luaRuntimeStatus.message.find("WorldManagerDespawnActor") != std::string::npos, std::string(label) + ": the refusal should name WorldManagerDespawnActor");
    BAHAMUT_REQUIRE(runtime.Mobs().Get(kMonsterActorId) != nullptr, std::string(label) + ": a refused despawn should keep the monster row");
    BAHAMUT_REQUIRE(!ContainsOpcodeFromSource(sends, bahamut::protocol::MapServerOpcode::RemoveActor, kMonsterActorId), std::string(label) + ": a refused despawn should send no RemoveActor");
}

// despawnActor removes only what one of the caller's unfinished content areas
// holds. An ambient monster leaves through its own lifecycle, another session's
// duty keeps its roster, and a finished area's teardown owns its actors.
TEST_CASE("An ambient mob despawn is still refused", "[map][map-runtime-content]")
{
    ExpectContentMonsterDespawnRefused(DespawnRefusalHolder::None, "ambient monster");
    ExpectContentMonsterDespawnRefused(DespawnRefusalHolder::OtherSessionArea, "another session's duty");
    ExpectContentMonsterDespawnRefused(DespawnRefusalHolder::CallerFinishedArea, "caller's finished area");
}

TEST_CASE("Content actor movement speed projects the client bands", "[map][map-runtime-content]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;

    constexpr std::uint32_t           kMobActorId = 0x700;
    bahamut::map::MapLuaRuntimeAction speed;
    speed.kind                     = bahamut::map::MapLuaRuntimeActionKind::ContentActorSetMod;
    speed.actorId                  = kMobActorId;
    speed.modifierId               = 61;
    speed.modifierValue            = 8;
    luaRuntime.eventRuntimeActions = { speed };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);
    runtime.Mobs().GetOrCreate(kMobActorId).actorId = kMobActorId;

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x200, kEventOwnerActorId, 0x400, 0x500, 2, "talkDefault", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "content actor speed EventStart should build");

    bahamut::map::MapRuntimeResult result      = ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MobState*  mob         = runtime.Mobs().Get(kMobActorId);
    const auto                     speedPacket = std::find_if(
        result.clientSends.begin(),
        result.clientSends.end(),
        [](const bahamut::protocol::SubPacket& packet)
        {
            return HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorSpeed);
        });

    BAHAMUT_REQUIRE(result.Succeeded(), "content actor movement setMod should process");
    BAHAMUT_REQUIRE((mob != nullptr && mob->movementSpeed == 8.0), "modifier 61 should set absolute mob run speed 8");
    BAHAMUT_REQUIRE(speedPacket != result.clientSends.end(), "modifier 61 should emit SetActorSpeed");
    BAHAMUT_REQUIRE((speedPacket != result.clientSends.end() && ReadFloat32At(speedPacket->payload, 0x08) == 3.2F), "modifier 61 speed 8 should project walk 3.2");
    BAHAMUT_REQUIRE((speedPacket != result.clientSends.end() && ReadFloat32At(speedPacket->payload, 0x10) == 8.0F), "modifier 61 speed 8 should project run 8");
    BAHAMUT_REQUIRE((speedPacket != result.clientSends.end() && ReadFloat32At(speedPacket->payload, 0x18) == 8.0F), "modifier 61 speed 8 should project active 8");
}

// useSkillAt queues an owned mob's weapon skill at the scripted ground point
// with the scripted windup and readies it. An engaged mob targets its top enmity,
// an idle emitter names itself, and another session's mob is refused.
TEST_CASE("Content actor use-skill-at queues a ground request", "[map][map-runtime-content]")
{
    static constexpr std::uint32_t kMagitekCannonId = 23224;
    static constexpr std::uint32_t kEngagedActorId  = 0x700;
    static constexpr std::uint32_t kIdleActorId     = 0x701;
    static constexpr std::uint32_t kForeignActorId  = 0x702;

    PrimedMapRuntime<FakeMapLuaRuntime> primed(MakeCharacter());
    auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;

    bahamut::map::BattleCommandSpec spec;
    spec.commandType = bahamut::map::BattleCommandType::WeaponSkill;
    spec.scriptName  = "actions/mobskills/magitek_cannon";
    spec.aoeType     = 1U;
    spec.aoeRange    = 12U;
    spec.castType    = 11U;
    spec.aoeRelation = bahamut::map::AoeRelation::AllCombatants;
    runtime.BattleCommands().Register(kMagitekCannonId, std::move(spec));

    const auto seedMob = [&runtime](std::uint32_t actorId, std::uint32_t ownerSessionId, bool engaged)
    {
        bahamut::map::MobState& mob = runtime.Mobs().GetOrCreate(actorId);
        mob.actorId                 = actorId;
        mob.zoneId                  = 23001;
        mob.isHostile               = true;
        mob.owningSessionId         = ownerSessionId;
        if (engaged)
        {
            mob.currentAIState = bahamut::map::MobAIState::Engaged;
            mob.enmity.AddEnmity(0x100, 100.0);
        }
    };
    seedMob(kEngagedActorId, 0x100, true);
    seedMob(kIdleActorId, 0x100, false);
    seedMob(kForeignActorId, 0x200, true);

    std::vector<bahamut::protocol::SubPacket> lastSends;
    const auto                                runUseSkillAt = [&runtime, &luaRuntime, &lastSends](std::uint32_t actorId)
    {
        bahamut::map::MapLuaRuntimeAction useSkillAt;
        useSkillAt.kind                 = bahamut::map::MapLuaRuntimeActionKind::ContentActorUseSkillAt;
        useSkillAt.actorId              = actorId;
        useSkillAt.skillCommandId       = kMagitekCannonId;
        useSkillAt.contentActorPosition = bahamut::map::CharacterPosition{ 5.000, 0.000, 7.000, 0.000 };
        useSkillAt.skillWindupMillis    = 8000;
        luaRuntime.eventRuntimeActions  = { useSkillAt };
        const std::optional<bahamut::protocol::SubPacket> eventStart =
            BuildEventStartPacket(0x100, 0x200, kEventOwnerActorId, 0x400, 0x500, 2, "talkDefault", { 0x0F });
        if (!eventStart.has_value())
        {
            return false;
        }
        const bahamut::map::MapRuntimeResult processed = ProcessClientPacket(runtime, *eventStart);
        lastSends                                      = processed.clientSends;
        return processed.Succeeded();
    };

    const bool                                      queued       = runUseSkillAt(kEngagedActorId);
    const std::vector<bahamut::protocol::SubPacket> engagedSends = lastSends;

    const bool                    idleQueued = runUseSkillAt(kIdleActorId);
    const bool                    refused    = !runUseSkillAt(kForeignActorId);
    const bahamut::map::MobState* engaged    = runtime.Mobs().Get(kEngagedActorId);
    const bahamut::map::MobState* idle       = runtime.Mobs().Get(kIdleActorId);
    const bahamut::map::MobState* foreign    = runtime.Mobs().Get(kForeignActorId);
    const bool                    groundRequest =
        engaged != nullptr && engaged->activeSkillRequest.has_value() &&
        engaged->activeSkillRequest->commandId == kMagitekCannonId &&
        engaged->activeSkillRequest->commandType == bahamut::map::BattleCommandType::WeaponSkill &&
        engaged->activeSkillRequest->targetActorId == 0x100 &&
        engaged->activeSkillRequest->hasAoeOrigin &&
        engaged->activeSkillRequest->aoeOriginX == 5.0 &&
        engaged->activeSkillRequest->aoeOriginY == 0.0 &&
        engaged->activeSkillRequest->aoeOriginZ == 7.0 &&
        engaged->skillResolveMillis - engaged->activeSkillRequest->queuedAt == 8000U;
    const bool idleGroundRequest =
        idle != nullptr && idle->activeSkillRequest.has_value() &&
        idle->activeSkillRequest->commandId == kMagitekCannonId &&
        idle->activeSkillRequest->commandType == bahamut::map::BattleCommandType::WeaponSkill &&
        idle->activeSkillRequest->targetActorId == kIdleActorId &&
        idle->activeSkillRequest->hasAoeOrigin &&
        idle->activeSkillRequest->aoeOriginX == 5.0 &&
        idle->activeSkillRequest->aoeOriginY == 0.0 &&
        idle->activeSkillRequest->aoeOriginZ == 7.0 &&
        idle->skillResolveMillis - idle->activeSkillRequest->queuedAt == 8000U;
    const bool readies = std::any_of(
        engagedSends.begin(),
        engagedSends.end(),
        [](const bahamut::protocol::SubPacket& packet)
        {
            return HasOpcode(packet, bahamut::protocol::MapServerOpcode::CommandResultX01) &&
                   packet.header.sourceId == kEngagedActorId &&
                   ReadUInt32At(packet.payload, bahamut::protocol::map::kCommandResultAnimationOffset) == 0x6F00000BU &&
                   ReadUInt16At(packet.payload, bahamut::protocol::map::kCommandResultX01TextIdOffset) == 30127U;
        });

    BAHAMUT_REQUIRE((queued && groundRequest), "useSkillAt should queue the engaged mob's skill at the ground point with its windup");
    BAHAMUT_REQUIRE((readies && engaged->readyingSkill), "useSkillAt with a windup should send the skill's readies line");
    BAHAMUT_REQUIRE((idleQueued && idleGroundRequest), "useSkillAt on an idle mob should queue a ground skill targeting itself");
    BAHAMUT_REQUIRE((refused && foreign != nullptr && !foreign->activeSkillRequest.has_value()), "useSkillAt on another session's mob should fail the action");
}

// setSubStatMode stores the mode on an owned content actor and sends 0x0144
// with the actor's chant and motion pack intact. A later chant clear keeps the
// mode, and an actor outside the caller's content is refused.
TEST_CASE("Content actor set sub-status mode keeps the other bytes", "[map][map-runtime-content]")
{
    static constexpr std::uint32_t kCasterActorId  = 0x700;
    static constexpr std::uint32_t kHelperActorId  = 0x701;
    static constexpr std::uint32_t kForeignActorId = 0x702;
    static constexpr std::uint32_t kMotionPack     = 0x1234;

    PrimedMapRuntime<FakeMapLuaRuntime> primed(MakeCharacter());
    auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "sub-stat mode session should log in");

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId  = 0;
    contentArea.ownerSessionId = 0x100;
    contentArea.starterActorId = session->character->id;
    contentArea.parentZoneId   = session->zoneId;
    contentArea.areaName       = "SimpleContentMan30001";
    const auto addMember       = [&contentArea](std::uint32_t actorId, bool isBattleNpc)
    {
        bahamut::map::MapContentActorState member;
        member.actorId     = actorId;
        member.isBattleNpc = isBattleNpc;
        member.isHostile   = isBattleNpc;
        member.animationId = kMotionPack;
        contentArea.spawnedActorIds.push_back(actorId);
        contentArea.spawnedActors.push_back(std::move(member));
    };
    addMember(kCasterActorId, true);
    addMember(kHelperActorId, false);
    session->contentAreas.push_back(std::move(contentArea));

    bahamut::map::MobState& caster = runtime.Mobs().GetOrCreate(kCasterActorId);
    caster.actorId                 = kCasterActorId;
    caster.zoneId                  = session->zoneId;
    caster.owningSessionId         = 0x100;
    caster.owningContentAreaId     = 0;
    caster.isHostile               = true;
    caster.casting                 = true;

    const auto run = [&runtime, &luaRuntime](bahamut::map::MapLuaRuntimeAction action)
    {
        luaRuntime.eventRuntimeActions = { action };
        const std::optional<bahamut::protocol::SubPacket> eventStart =
            BuildEventStartPacket(0x100, 0x200, kEventOwnerActorId, 0x400, 0x500, 2, "talkDefault", { 0x0F });
        bahamut::map::MapRuntimeResult result;
        if (eventStart.has_value())
        {
            result = ProcessClientPacket(runtime, *eventStart);
        }
        for (bahamut::protocol::SubPacket& packet : runtime.DrainPendingSessionSends(0x100))
        {
            result.clientSends.push_back(std::move(packet));
        }
        return result;
    };
    const auto setMode = [&run](std::uint32_t actorId, std::uint8_t mode)
    {
        bahamut::map::MapLuaRuntimeAction action;
        action.kind        = bahamut::map::MapLuaRuntimeActionKind::ContentActorSetSubStatMode;
        action.actorId     = actorId;
        action.subStatMode = mode;
        return run(action);
    };
    const auto subStatFrom = [](const bahamut::map::MapRuntimeResult& result, std::uint32_t actorId)
        -> const bahamut::protocol::SubPacket*
    {
        const auto found = std::find_if(
            result.clientSends.begin(),
            result.clientSends.end(),
            [actorId](const bahamut::protocol::SubPacket& packet)
            {
                return packet.header.sourceId == actorId &&
                       HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorSubStat) &&
                       packet.payload.size() >= 8U;
            });
        return found != result.clientSends.end() ? &*found : nullptr;
    };

    const bahamut::map::MapRuntimeResult casterSet  = setMode(kCasterActorId, 0x40);
    const bahamut::map::MapRuntimeResult helperSet  = setMode(kHelperActorId, 0x10);
    const bahamut::map::MapRuntimeResult foreignSet = setMode(kForeignActorId, 0x10);

    // A conjury-motion cast holds retail's 0x60 chant through a mode change.
    caster.castType                                   = 3U;
    const bahamut::map::MapRuntimeResult conjurySet   = setMode(kCasterActorId, 0x40);
    const bahamut::protocol::SubPacket*  conjuryChant = subStatFrom(conjurySet, kCasterActorId);

    // So does a skill readies (Eruption, readies motion 13, chant 0xD0).
    constexpr std::uint16_t         kEruptionId = 23364U;
    bahamut::map::BattleCommandSpec eruptionSpec;
    eruptionSpec.commandType = bahamut::map::BattleCommandType::WeaponSkill;
    eruptionSpec.castTimeMs  = 3000U;
    eruptionSpec.castType    = 13U;
    runtime.BattleCommands().Register(kEruptionId, eruptionSpec);
    bahamut::map::BattleCommandRequest eruption;
    eruption.sourceActorId                            = kCasterActorId;
    eruption.commandType                              = bahamut::map::BattleCommandType::WeaponSkill;
    eruption.commandId                                = kEruptionId;
    caster.casting                                    = false;
    caster.readyingSkill                              = true;
    caster.activeSkillRequest                         = eruption;
    const bahamut::map::MapRuntimeResult readiesSet   = setMode(kCasterActorId, 0x40);
    const bahamut::protocol::SubPacket*  readiesChant = subStatFrom(readiesSet, kCasterActorId);

    bahamut::map::MapLuaRuntimeAction subdue;
    subdue.kind                                     = bahamut::map::MapLuaRuntimeActionKind::ContentActorSetAttackable;
    subdue.actorId                                  = kCasterActorId;
    subdue.modifierValue                            = 0;
    const bahamut::map::MapRuntimeResult chantClear = run(subdue);

    session                                           = runtime.Sessions().GetSession(0x100);
    const bahamut::protocol::SubPacket* casterPacket  = subStatFrom(casterSet, kCasterActorId);
    const bahamut::protocol::SubPacket* helperPacket  = subStatFrom(helperSet, kHelperActorId);
    const bahamut::protocol::SubPacket* clearPacket   = subStatFrom(chantClear, kCasterActorId);
    const bahamut::map::MobState*       casterMob     = runtime.Mobs().Get(kCasterActorId);
    const bool                          storedOnActor = session != nullptr && !session->contentAreas.empty() &&
                                                        session->contentAreas.front().spawnedActors.size() == 2U &&
                                                        session->contentAreas.front().spawnedActors[0].subStatMode == 0x40 &&
                                                        session->contentAreas.front().spawnedActors[1].subStatMode == 0x10;

    BAHAMUT_REQUIRE((casterSet.Succeeded() && casterPacket != nullptr && casterPacket->payload[4] == 0x40), "setSubStatMode should send the mode byte");
    BAHAMUT_REQUIRE((casterPacket != nullptr && casterPacket->payload[1] == 0xF0 && casterPacket->payload[6] == 0x34 && casterPacket->payload[7] == 0x12), "setSubStatMode should keep the cast chant and the idle motion pack");
    BAHAMUT_REQUIRE((conjuryChant != nullptr && conjuryChant->payload[1] == 0x60 && conjuryChant->payload[4] == 0x40), "setSubStatMode during a conjury-motion cast should keep its 0x60 chant");
    BAHAMUT_REQUIRE((readiesChant != nullptr && readiesChant->payload[1] == 0xD0 && readiesChant->payload[4] == 0x40), "setSubStatMode during a skill readies should keep the readies chant");
    BAHAMUT_REQUIRE((helperSet.Succeeded() && helperPacket != nullptr && helperPacket->payload[4] == 0x10 && helperPacket->payload[1] == 0), "setSubStatMode should reach a content actor that is not a mob");
    BAHAMUT_REQUIRE((storedOnActor && casterMob != nullptr && casterMob->subStatMode == 0x40), "setSubStatMode should store the mode for replay and chant packets");
    BAHAMUT_REQUIRE((chantClear.Succeeded() && clearPacket != nullptr && clearPacket->payload[1] == 0 && clearPacket->payload[4] == 0x40), "a chant clear should keep the mode byte");
    BAHAMUT_REQUIRE((!foreignSet.Succeeded() && subStatFrom(foreignSet, kForeignActorId) == nullptr), "setSubStatMode on an actor outside the caller's content should fail");
}

// playAction sends one X01 from an owned content actor whose row targets the
// actor itself and carries the scripted text and effect. An actor outside the
// caller's content is refused.
TEST_CASE("Content actor play action targets itself", "[map][map-runtime-content]")
{
    namespace map_protocol = bahamut::protocol::map;

    static constexpr std::uint32_t kBossActorId    = 0x700;
    static constexpr std::uint32_t kHelperActorId  = 0x701;
    static constexpr std::uint32_t kForeignActorId = 0x702;

    PrimedMapRuntime<FakeMapLuaRuntime> primed(MakeCharacter());
    auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "play action session should log in");

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId  = 0;
    contentArea.ownerSessionId = 0x100;
    contentArea.starterActorId = session->character->id;
    contentArea.parentZoneId   = session->zoneId;
    contentArea.areaName       = "SimpleContentMan30001";
    const auto addMember       = [&contentArea](std::uint32_t actorId, bool isBattleNpc)
    {
        bahamut::map::MapContentActorState member;
        member.actorId     = actorId;
        member.isBattleNpc = isBattleNpc;
        member.isHostile   = isBattleNpc;
        contentArea.spawnedActorIds.push_back(actorId);
        contentArea.spawnedActors.push_back(std::move(member));
    };
    addMember(kBossActorId, true);
    addMember(kHelperActorId, false);
    session->contentAreas.push_back(std::move(contentArea));

    const auto play = [&runtime, &luaRuntime](
                          std::uint32_t actorId,
                          std::uint16_t commandId,
                          std::uint32_t animationId,
                          std::uint16_t textId,
                          std::uint32_t effectId)
    {
        bahamut::map::MapLuaRuntimeAction action;
        action.kind                    = bahamut::map::MapLuaRuntimeActionKind::ContentActorPlayAction;
        action.actorId                 = actorId;
        action.actionCommandId         = commandId;
        action.animationId             = animationId;
        action.textId                  = textId;
        action.actionEffectId          = effectId;
        luaRuntime.eventRuntimeActions = { action };
        const std::optional<bahamut::protocol::SubPacket> eventStart =
            BuildEventStartPacket(0x100, 0x200, kEventOwnerActorId, 0x400, 0x500, 2, "talkDefault", { 0x0F });
        bahamut::map::MapRuntimeResult result;
        if (eventStart.has_value())
        {
            result = ProcessClientPacket(runtime, *eventStart);
        }
        for (bahamut::protocol::SubPacket& packet : runtime.DrainPendingSessionSends(0x100))
        {
            result.clientSends.push_back(std::move(packet));
        }
        return result;
    };
    const auto x01From = [](const bahamut::map::MapRuntimeResult& result, std::uint32_t actorId)
        -> const bahamut::protocol::SubPacket*
    {
        const auto found = std::find_if(
            result.clientSends.begin(),
            result.clientSends.end(),
            [actorId](const bahamut::protocol::SubPacket& packet)
            {
                return packet.header.sourceId == actorId &&
                       HasOpcode(packet, bahamut::protocol::MapServerOpcode::CommandResultX01) &&
                       packet.payload.size() == map_protocol::kCommandResultX01PayloadSize;
            });
        return found != result.clientSends.end() ? &*found : nullptr;
    };

    const bahamut::map::MapRuntimeResult rage    = play(kBossActorId, 23369, 0x2100F000U, 34241, 1);
    const bahamut::map::MapRuntimeResult vanish  = play(kHelperActorId, 23372, 0x21012000U, 0, 1);
    const bahamut::map::MapRuntimeResult foreign = play(kForeignActorId, 23372, 0x21012000U, 0, 1);

    const bahamut::protocol::SubPacket* ragePacket   = x01From(rage, kBossActorId);
    const bahamut::protocol::SubPacket* vanishPacket = x01From(vanish, kHelperActorId);
    const auto                          rowIsSelf    = [](const bahamut::protocol::SubPacket* packet, std::uint32_t actorId)
    {
        return packet != nullptr &&
               ReadUInt32At(packet->payload, map_protocol::kCommandResultSourceActorOffset) == actorId &&
               ReadUInt32At(packet->payload, map_protocol::kCommandResultCountOffset) == 1U &&
               ReadUInt32At(packet->payload, map_protocol::kCommandResultX01TargetIdOffset) == actorId &&
               ReadUInt16At(packet->payload, map_protocol::kCommandResultX01AmountOffset) == 0U &&
               ReadUInt8At(packet->payload, map_protocol::kCommandResultX01HitNumOffset) == 1U;
    };

    BAHAMUT_REQUIRE((rage.Succeeded() && rowIsSelf(ragePacket, kBossActorId)), "playAction should send one X01 row that targets the mob itself");
    BAHAMUT_REQUIRE((ragePacket != nullptr && ReadUInt32At(ragePacket->payload, map_protocol::kCommandResultAnimationOffset) == 0x2100F000U && ReadUInt16At(ragePacket->payload, map_protocol::kCommandResultCommandIdOffset) == 23369U && ReadUInt16At(ragePacket->payload, map_protocol::kCommandResultX01TextIdOffset) == 34241U && ReadUInt32At(ragePacket->payload, map_protocol::kCommandResultX01EffectIdOffset) == 1U), "playAction should carry the command, animation, text and effect ids");
    BAHAMUT_REQUIRE((vanish.Succeeded() && rowIsSelf(vanishPacket, kHelperActorId)), "playAction should reach a content actor that is not a mob");
    BAHAMUT_REQUIRE((!foreign.Succeeded() && x01From(foreign, kForeignActorId) == nullptr), "playAction on an actor outside the caller's content should fail");
}

TEST_CASE("A player movement speed modifier is rejected", "[map][map-runtime-content]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::GmCommand;

    bahamut::map::MapLuaRuntimeAction speed;
    speed.kind                     = bahamut::map::MapLuaRuntimeActionKind::PlayerSetMod;
    speed.actorId                  = 0x100;
    speed.modifierId               = 61;
    speed.modifierValue            = 8;
    luaRuntime.eventRuntimeActions = { speed };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x200, kEventOwnerActorId, 0x400, 0x500, 2, "talkDefault", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "player speed modifier EventStart should build");

    bahamut::map::MapRuntimeResult  result  = ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    const bool                      stored  = session != nullptr && std::any_of(
                                                                        session->actorModifiers.begin(),
                                                                        session->actorModifiers.end(),
                                                                        [](const bahamut::map::MapActorModifierState& modifier)
                                                                        {
                                                      return modifier.modifierId == 61;
                                                                        });

    const bool sentSpeed = std::any_of(
        result.clientSends.begin(),
        result.clientSends.end(),
        [](const bahamut::protocol::SubPacket& packet)
        {
            return HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorSpeed);
        });

    BAHAMUT_REQUIRE(!result.Succeeded(), "player modifier 61 should be rejected");
    BAHAMUT_REQUIRE(!stored, "rejected player modifier 61 should not be stored");
    BAHAMUT_REQUIRE(!sentSpeed, "rejected player modifier 61 should not send a speed packet");
}

// The player half of the same floor: the tutorial and coliseum fights pin the
// player instead of KO-ing them.
TEST_CASE("Player minimum HP lock pins a player at one HP", "[map][map-runtime-content]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "player hp-lock primed session and character should exist");
    session->character->parameters.hp    = 50;
    session->character->parameters.hpMax = 100;
    session->actorModifiers.push_back({ session->character->id, 114, 1 });

    bahamut::map::MapPlayerDamageResult overkill =
        runtime.DamagePlayer(0x100, 0x200, 999, 1000);

    BAHAMUT_REQUIRE(overkill.Succeeded(), "damaging a locked player should succeed");
    BAHAMUT_REQUIRE(session->character->parameters.hp == 1, "a locked player should be pinned at 1 HP");
    BAHAMUT_REQUIRE(session->playerState == bahamut::map::PlayerLifeState::Normal, "a locked player should stay out of the KO state");
    BAHAMUT_REQUIRE(session->deathTimerMs == 0U, "a locked player should never arm the death timer");
}

// Creation rows seed hp above hpMax (the lobby inserts 1900/1000); hp writes
// clamp into [floor, hpMax], so the first hit snaps the surplus away instead
// of hiding 900 hp above the client's bar.
TEST_CASE("Damaging a player snaps over-max creation HP to HP max", "[map][map-runtime-content]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "over-max hp primed session and character should exist");
    session->character->parameters.hp    = 1900;
    session->character->parameters.hpMax = 1000;

    static_cast<void>(runtime.DamagePlayer(0x100, 0x200, 10, 1000));
    const std::uint16_t afterFirstHit = session->character->parameters.hp;
    static_cast<void>(runtime.DamagePlayer(0x100, 0x200, 10, 2000));

    BAHAMUT_REQUIRE(afterFirstHit == 1000, "the first hit should snap over-max creation hp to hpMax");
    BAHAMUT_REQUIRE(session->character->parameters.hp == 990, "later hits should decrement normally from hpMax");
}

// man0u101 finishRound restores the loser through the roster surface
// (owner:setHP(owner:getMaxHP())); the owner's own actor id must route to the
// player sink instead of no-opping against the mob registry.
TEST_CASE("Content actor set HP routes an owner to the player sink", "[map][map-runtime-content]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;

    bahamut::map::MapLuaRuntimeAction restore;
    restore.kind                   = bahamut::map::MapLuaRuntimeActionKind::ContentActorSetHp;
    restore.actorId                = 0x100;
    restore.hpValue                = 1000;
    luaRuntime.eventRuntimeActions = { restore };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "roster restore primed session and character should exist");
    session->character->parameters.hp    = 1;
    session->character->parameters.hpMax = 1000;

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x200, kEventOwnerActorId, 0x400, 0x500, 2, "talkDefault", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "roster restore EventStart should build");

    bahamut::map::MapRuntimeResult restoreResult = ProcessClientPacket(runtime, *eventStart);

    BAHAMUT_REQUIRE(restoreResult.Succeeded(), "roster restore batch should process");
    BAHAMUT_REQUIRE(session->character->parameters.hp == 1000, "owner setHP should restore the player through the player sink");
    BAHAMUT_REQUIRE(ContainsOpcode(restoreResult, bahamut::protocol::MapServerOpcode::SetActorProperty), "owner setHP should push a fresh charaWork state sync");
}

TEST_CASE("Content actor set HP sends another player their own KO", "[map][map-runtime-content]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(MakeCharacter()));
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;

    bahamut::map::MapLuaRuntimeAction drain;
    drain.kind                     = bahamut::map::MapLuaRuntimeActionKind::ContentActorSetHp;
    drain.actorId                  = 0x200;
    drain.hpValue                  = 0;
    luaRuntime.eventRuntimeActions = { drain };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);
    PrimeSecondSession(characterFixtures, runtime, 0x200U);

    bahamut::map::MapSession* target = runtime.Sessions().GetSession(0x200);
    BAHAMUT_REQUIRE((target != nullptr && target->character.has_value()), "roster KO target session and character should exist");
    target->character->parameters.hp    = 50;
    target->character->parameters.hpMax = 100;
    static_cast<void>(runtime.ProcessDrainPendingSends(0x200U));

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x200, kEventOwnerActorId, 0x400, 0x500, 2, "talkDefault", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "roster KO EventStart should build");

    const bahamut::map::MapRuntimeResult caller = ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapRuntimeResult killed = runtime.ProcessDrainPendingSends(0x200U);

    BAHAMUT_REQUIRE(caller.Succeeded(), "roster KO batch should process");
    BAHAMUT_REQUIRE(target->IsKO(), "roster setHP(0) should knock the player out");
    BAHAMUT_REQUIRE(ContainsOpcodeFromSource(killed.clientSends, bahamut::protocol::MapServerOpcode::SetActorState, 0x200U), "the KO'd player should receive their death state");
    BAHAMUT_REQUIRE(!ContainsOpcodeFromSource(caller.clientSends, bahamut::protocol::MapServerOpcode::SetActorState, 0x200U), "the script caller should not receive the other player's state result");
}

// A scripted setHP(0) through the roster surface must land on the same floor
// combat damage does; without it a locked player sits at 0 hp outside the KO
// machinery.
TEST_CASE("Player set HP zero honors the minimum HP lock floor", "[map][map-runtime-content]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;

    bahamut::map::MapLuaRuntimeAction drain;
    drain.kind                     = bahamut::map::MapLuaRuntimeActionKind::ContentActorSetHp;
    drain.actorId                  = 0x100;
    drain.hpValue                  = 0;
    luaRuntime.eventRuntimeActions = { drain };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "hp-lock drain primed session and character should exist");
    session->character->parameters.hp    = 50;
    session->character->parameters.hpMax = 100;
    session->actorModifiers.push_back({ session->character->id, 114, 1 });

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x200, kEventOwnerActorId, 0x400, 0x500, 2, "talkDefault", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "hp-lock drain EventStart should build");

    bahamut::map::MapRuntimeResult drainResult = ProcessClientPacket(runtime, *eventStart);

    BAHAMUT_REQUIRE(drainResult.Succeeded(), "hp-lock drain batch should process");
    BAHAMUT_REQUIRE(session->character->parameters.hp == 1, "a locked player's scripted setHP(0) should pin at the 1 hp floor");
}

namespace
{

// Drives a scripted setHP(0) on a mob with the given modifiers and returns
// whether it died on the first command.
struct ScriptKillOutcome
{
    bool          dead        = false;
    std::uint32_t hp          = 0;
    bool          gmHasEnmity = false;
};

ScriptKillOutcome RunMobScriptKill(const std::map<std::uint32_t, std::int32_t>& modifiers, const std::uint32_t shield = 0U)
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;

    constexpr std::uint32_t kMobId = 0x5A000001U;

    bahamut::map::MapLuaRuntimeAction kill;
    kill.kind                      = bahamut::map::MapLuaRuntimeActionKind::ContentActorSetHp;
    kill.actorId                   = kMobId;
    kill.hpValue                   = 0;
    luaRuntime.eventRuntimeActions = { kill };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    PrimeLoggedInRuntime(runtime);

    bahamut::map::MobState& mob = runtime.Mobs().GetOrCreate(kMobId);
    mob.actorId                 = kMobId;
    mob.classId                 = 2210702;
    mob.zoneId                  = 135;
    mob.level                   = 5;
    mob.hpMax                   = 100;
    mob.hp                      = 100;
    mob.isAttackable            = true;
    for (const auto& [id, value] : modifiers)
    {
        mob.mobModifiers[id] = value;
    }
    if (shield != 0U)
    {
        mob.mobModifiers[129U] = static_cast<std::int32_t>(shield);
    }

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x200, kEventOwnerActorId, 0x400, 0x500, 2, "talkDefault", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "script kill EventStart should build");
    BAHAMUT_REQUIRE(ProcessClientPacket(runtime, *eventStart).Succeeded(), "script kill batch should process");

    const bahamut::map::MobState* after = runtime.Mobs().Get(kMobId);
    BAHAMUT_REQUIRE(after != nullptr, "script kill mob should remain registered");
    ScriptKillOutcome outcome;
    outcome.hp          = after->Hp();
    outcome.dead        = after->IsKO() || after->Hp() == 0U;
    outcome.gmHasEnmity = after->enmity.EnmityForEntity(0x100U).has_value();
    return outcome;
}

} // namespace

// A scripted or GM kill is absolute: mob damage-taken reductions and shields
// apply to real hits only.
TEST_CASE("Mob set HP zero ignores damage-taken reductions and shields", "[map][map-runtime-content][script-kill]")
{
    // Physical damage taken down 50 (modifier 151).
    CHECK(RunMobScriptKill({ { 151U, 50 } }).dead);
    // All damage taken down 100 (modifier 126).
    CHECK(RunMobScriptKill({ { 126U, 100 } }).dead);
    CHECK(RunMobScriptKill({ { 126U, 100 }, { 151U, 50 } }).dead);
    // A shield pool larger than the mob's HP.
    CHECK(RunMobScriptKill({}, 1000U).dead);
    // A scripted kill adds no enmity toward the caller.
    CHECK_FALSE(RunMobScriptKill({ { 151U, 50 } }).gmHasEnmity);
}

TEST_CASE("Spawn 64020001 dies on a scripted set HP zero", "[map][map-runtime-content][script-kill]")
{
    const auto                            population = bahamut::map::data::LoadPopulationFiles();
    std::map<std::uint32_t, std::int32_t> modifiers;
    for (const auto& zone : population.zones)
    {
        for (const auto& spawn : zone.spawns)
        {
            if (spawn.id == 64020001U)
            {
                for (const auto& modifier : spawn.modifiers)
                {
                    modifiers[static_cast<std::uint32_t>(modifier.id)] = modifier.value;
                }
            }
        }
    }
    REQUIRE_FALSE(modifiers.empty());
    CHECK(RunMobScriptKill(modifiers).dead);
}

TEST_CASE("Mob damage-taken reductions still scale real hits", "[map][map-runtime-content][script-kill]")
{
    bahamut::test::TestChar        characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry     zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime              luaRuntime;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    PrimeLoggedInRuntime(runtime);

    constexpr std::uint32_t kMobId = 0x5A000002U;
    bahamut::map::MobState& mob    = runtime.Mobs().GetOrCreate(kMobId);
    mob.actorId                    = kMobId;
    mob.classId                    = 2210702;
    mob.zoneId                     = 135;
    mob.level                      = 5;
    mob.hpMax                      = 100;
    mob.hp                         = 100;
    mob.isAttackable               = true;
    mob.mobModifiers[151U]         = 50;

    const auto hit = runtime.DamageMob(kMobId, 0x100U, 40U, bahamut::map::DamageActionType::AutoAttack, false, 1U);
    CHECK(hit.actualDamageTaken == 20U);
}

// A despawned attack target (content teardown, corpse removal) must
// disengage the player instead of stub-swinging at nothing forever.
TEST_CASE("Auto-attack disengages when the target despawns", "[map][map-runtime-content]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "ghost-target primed session and character should exist");

    constexpr std::uint32_t kGhostTargetId = 0x46880031;
    static_cast<void>(runtime.EngagePlayer(0x100, kGhostTargetId));
    BAHAMUT_REQUIRE((session->attackTarget == kGhostTargetId && session->isAutoAttackEnabled), "ghost-target engage should arm the auto-attack");

    bahamut::map::MapBattleCommandTickResult tick =
        runtime.TickBattleCommandsAt(0x100, 5000);

    // The disengage's weapon flush rides the 0x139 family itself, so absence
    // of a swing is proven by the cleared stance, not by an opcode count.
    BAHAMUT_REQUIRE(session->attackTarget == bahamut::protocol::map::kSetTargetNoAttackTarget, "an unresolvable target should clear attackTarget");
    BAHAMUT_REQUIRE(!session->isAutoAttackEnabled, "an unresolvable target should disable the auto-attack");
    BAHAMUT_REQUIRE(CountOpcode(tick.clientSends, bahamut::protocol::MapServerOpcode::SetActorState) >= 1, "the disengage should push the passive state to the client");
}

// contentFinished despawns the fight's actors; a player still targeting one
// must leave the batch disengaged so combat stance cannot survive into the
// post-duty cutscene and warp.
TEST_CASE("Content finish disengages a player from a despawned actor", "[map][map-runtime-content]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;

    bahamut::map::MapLuaRuntimeAction contentFinished;
    contentFinished.kind           = bahamut::map::MapLuaRuntimeActionKind::ContentAreaContentFinished;
    contentFinished.contentAreaId  = 0;
    luaRuntime.eventRuntimeActions = { contentFinished };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "teardown-disengage primed session and character should exist");

    constexpr std::uint32_t kFightTargetId = 0x46880032;
    bahamut::map::MobState& fightMob       = runtime.Mobs().GetOrCreate(kFightTargetId);
    fightMob.actorId                       = kFightTargetId;
    fightMob.classId                       = 2280157;
    fightMob.hp                            = 100;
    fightMob.hpMax                         = 100;

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId  = 0;
    contentArea.ownerSessionId = 0x100;
    contentArea.parentZoneId   = 23001;
    contentArea.areaName       = "SimpleContent30002";
    bahamut::map::MapContentActorState fightActor;
    fightActor.contentAreaId = 0;
    fightActor.actorId       = kFightTargetId;
    fightActor.isBattleNpc   = true;
    fightActor.isHostile     = true;
    contentArea.spawnedActors.push_back(std::move(fightActor));
    session->contentAreas.push_back(std::move(contentArea));

    static_cast<void>(runtime.EngagePlayer(0x100, kFightTargetId));
    BAHAMUT_REQUIRE((session->attackTarget == kFightTargetId && session->isAutoAttackEnabled), "teardown-disengage engage should arm the auto-attack");

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x200, kEventOwnerActorId, 0x400, 0x500, 2, "talkDefault", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "teardown-disengage EventStart should build");

    bahamut::map::MapRuntimeResult finishResult = ProcessClientPacket(runtime, *eventStart);

    BAHAMUT_REQUIRE(finishResult.Succeeded(), "teardown-disengage batch should process");
    BAHAMUT_REQUIRE(runtime.Mobs().Get(kFightTargetId) == nullptr, "contentFinished should remove the despawned actor's mob entry");
    BAHAMUT_REQUIRE(session->attackTarget == bahamut::protocol::map::kSetTargetNoAttackTarget, "contentFinished should clear the attack target it despawned");
    BAHAMUT_REQUIRE(!session->isAutoAttackEnabled, "contentFinished should disable the auto-attack it orphaned");
}

// A finished area frees its instance slot, so the next run spawns the same actor
// ids. A despawn must take the new actor, not the finished area's row.
TEST_CASE("Content actor ids reused after a finish name the new actor", "[map][map-runtime-content]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;

    constexpr std::uint32_t kReusedActorId = 0x46880031;

    bahamut::map::MapLuaRuntimeAction spawn;
    spawn.kind                 = bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnActor;
    spawn.contentAreaId        = 1;
    spawn.actorId              = kReusedActorId;
    spawn.contentActorClassId  = 1090384;
    spawn.contentActorUniqueId = "Opening_Stoper";
    spawn.contentActorPosition = bahamut::map::CharacterPosition{ 1.0, 2.0, 3.0, 0.0 };

    bahamut::map::MapLuaRuntimeAction despawn;
    despawn.kind    = bahamut::map::MapLuaRuntimeActionKind::WorldManagerDespawnActor;
    despawn.actorId = kReusedActorId;

    luaRuntime.eventRuntimeActions = { spawn, despawn };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "reused-id primed session and character should exist");

    for (std::uint32_t contentAreaId = 0; contentAreaId < 2; ++contentAreaId)
    {
        bahamut::map::MapContentAreaState contentArea;
        contentArea.contentAreaId  = contentAreaId;
        contentArea.ownerSessionId = 0x100;
        contentArea.parentZoneId   = 23001;
        contentArea.areaName       = "SimpleContent30002";
        contentArea.isFinished     = contentAreaId == 0;
        session->contentAreas.push_back(std::move(contentArea));
    }
    bahamut::map::MapContentActorState stale;
    stale.actorId = kReusedActorId;
    session->contentAreas[0].spawnedActors.push_back(std::move(stale));
    session->contentAreas[0].spawnedActorIds.push_back(kReusedActorId);

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x200, kEventOwnerActorId, 0x400, 0x500, 2, "talkDefault", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "reused-id EventStart should build");

    bahamut::map::MapRuntimeResult result = ProcessClientPacket(runtime, *eventStart);

    BAHAMUT_REQUIRE(result.Succeeded(), "reused-id spawn and despawn should process");
    BAHAMUT_REQUIRE(session->contentAreas[0].spawnedActors.empty(), "the finished area should forget the reused id");
    BAHAMUT_REQUIRE(session->contentAreas[1].spawnedActors.empty(), "the despawn should remove the live area's actor");
}

TEST_CASE("Content finish resets the content boundary party", "[map][map-runtime-content]")
{
    constexpr std::uint64_t kFlag = bahamut::protocol::game::support::kPlayerWorkGroupFlag;

    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.eventHookExecuted = true;

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::MapLuaRuntimeAction createContentArea;
    createContentArea.kind          = bahamut::map::MapLuaRuntimeActionKind::ZoneCreateContentArea;
    createContentArea.actorId       = bahamut::map::MakeDirectorActorId(23001, 0);
    createContentArea.memberActorId = 0x100;
    createContentArea.contentAreaClassPath =
        "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    createContentArea.contentAreaContentScript = "man0l01";
    createContentArea.contentAreaName          = "SimpleContent30002";
    createContentArea.directorPath             = "Quest/QuestDirectorMan0l001";

    auto partyAdd = [](std::uint32_t memberActorId)
    {
        bahamut::map::MapLuaRuntimeAction action;
        action.kind          = bahamut::map::MapLuaRuntimeActionKind::CurrentPartyAddMember;
        action.actorId       = 0x100;
        action.memberActorId = memberActorId;
        return action;
    };

    auto driveEvent =
        [&runtime, &luaRuntime](std::vector<bahamut::map::MapLuaRuntimeAction> actions)
    {
        luaRuntime.eventRuntimeActions = std::move(actions);
        std::optional<bahamut::protocol::SubPacket> eventStart =
            BuildEventStartPacket(0x100, 0x100, 0x100, 0, 0, 2, "contentEvent", { 0x0F });
        if (!eventStart.has_value())
        {
            return false;
        }
        return ProcessClientPacket(runtime, *eventStart).Succeeded();
    };

    BAHAMUT_REQUIRE(driveEvent({ createContentArea, partyAdd(0x4608000B), partyAdd(0x4608000C) }), "content-boundary party setup event should process");

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->currentParty.has_value() && session->currentParty->memberActorIds.size() == 3 && session->currentParty->isLocalContentBoundary), "content-boundary party setup should assemble the 3-member roster");
    session->currentParty->hasBeenProjected = true;
    const std::uint64_t contentGroupId      = session->currentParty->groupId;

    bahamut::map::MapLuaRuntimeAction contentFinished;
    contentFinished.kind          = bahamut::map::MapLuaRuntimeActionKind::ContentAreaContentFinished;
    contentFinished.contentAreaId = 0;
    BAHAMUT_REQUIRE(driveEvent({ contentFinished }), "content-finished party event should process");

    session                  = runtime.Sessions().GetSession(0x100);
    const bool hasParty      = session != nullptr && session->currentParty.has_value();
    const bool hasSoloRoster = hasParty && session->currentParty->memberActorIds == std::vector<std::uint32_t>{ 0x100 };

    BAHAMUT_REQUIRE(hasSoloRoster, "contentFinished should reset the content-boundary party to a solo self roster");
    BAHAMUT_REQUIRE((hasParty && !session->currentParty->isLocalContentBoundary), "contentFinished should clear the content-boundary flag");
    BAHAMUT_REQUIRE((hasParty && !session->currentParty->hasBeenProjected), "contentFinished should leave the solo party unlatched for the arrival projection");
    BAHAMUT_REQUIRE((hasParty && session->currentParty->groupId != contentGroupId), "contentFinished should allocate a fresh group id, not reuse the latched one");
    BAHAMUT_REQUIRE((hasParty && (session->currentParty->groupId & 0xF000000000000000ULL) == kFlag && (session->currentParty->groupId & 0xFFFFFFFFULL) == 0x100ULL), "the fresh id should keep the 0x8 player-work nibble and low-32 self id");
}

TEST_CASE("Content teardown clears every parked coroutine wait kind", "[map][map-runtime-content]")
{
    const auto runCase = [](bahamut::map::MapLuaRuntimeActionKind teardownKind,
                            bahamut::map::MapCoroutineWaitKind    waitKind,
                            std::uint64_t                         coroutineId,
                            bool                                  expectFinished)
    {
        bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
        bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
        FakeMapLuaRuntime          luaRuntime;
        luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

        bahamut::map::MapLuaRuntimeAction createContentArea;
        createContentArea.kind          = bahamut::map::MapLuaRuntimeActionKind::ZoneCreateContentArea;
        createContentArea.actorId       = bahamut::map::MakeDirectorActorId(23001, 0);
        createContentArea.memberActorId = 0x100;
        createContentArea.contentAreaClassPath =
            "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
        createContentArea.contentAreaContentScript = "man0l01";
        createContentArea.contentAreaName          = "SimpleContent30002";
        createContentArea.directorPath             = "Quest/QuestDirectorMan0l001";
        luaRuntime.runtimeActions                  = { createContentArea };

        bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

        PrimeLoggedInRuntime(runtime);

        bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
        BAHAMUT_REQUIRE((session != nullptr && session->contentAreas.size() == 1), "content teardown wait setup should create one content area");
        session->contentAreas[0].warpComplete = true;

        // A finish clears parks only while the owner stands in the area.
        const bahamut::map::MapContentAreaState& area = session->contentAreas[0];
        session->character->currentZoneId             = area.parentZoneId;
        session->character->currentPrivateArea        = area.areaName;
        session->character->currentPrivateAreaType    = area.privateAreaType;
        session->character->currentContentInstanceId  = bahamut::map::ContentInstanceIdOf(area);

        bahamut::map::MapEventCoroutineWait wait;
        wait.coroutineId = coroutineId;
        wait.actorId     = 0x100;
        wait.eventOwner  = kEventOwnerActorId;
        wait.eventType   = 2;
        wait.eventName   = "contentTeardown";
        wait.waitKind    = waitKind;
        // The kind decides the slot, so a teardown has to purge both.
        if (waitKind == bahamut::map::MapCoroutineWaitKind::Event)
        {
            session->eventCoroutineWait = std::move(wait);
        }
        else
        {
            session->backgroundCoroutineWait = std::move(wait);
        }
        session->pendingLuaSignals.push_back("stale-content-signal");

        bahamut::map::MapLuaRuntimeAction teardown;
        teardown.kind                                         = teardownKind;
        teardown.contentAreaId                                = 0;
        luaRuntime.contentHookExecuted                        = true;
        luaRuntime.contentRuntimeActions                      = { teardown };
        luaRuntime.contentRuntimeActionsByFunction["onAbort"] = {};

        runtime.TickContentUpdate(12345);

        session = runtime.Sessions().GetSession(0x100);
        const bool clearedWait =
            session != nullptr && !session->eventCoroutineWait.has_value() &&
            !session->backgroundCoroutineWait.has_value() &&
            session->pendingLuaSignals.empty();
        const bool releasedExpected =
            luaRuntime.releasedCoroutines.size() == 1 &&
            luaRuntime.releasedCoroutines[0] == coroutineId;
        const bool noResumeOrPackets =
            luaRuntime.eventResumeCalls.empty() &&
            !runtime.HasPendingSessionSends(0x100);
        const bool contentState =
            session != nullptr && session->contentAreas.size() == 1 &&
            session->contentAreas[0].isFinished == expectFinished;

        BAHAMUT_REQUIRE(clearedWait, "content teardown should clear the parked wait and pending signals");
        BAHAMUT_REQUIRE(releasedExpected, "content teardown should release the parked coroutine exactly once");
        BAHAMUT_REQUIRE(noResumeOrPackets, "content teardown should not resume or emit packets for the parked coroutine");
        BAHAMUT_REQUIRE(contentState, "content teardown should preserve the action's finished state");
    };

    for (const bahamut::map::MapCoroutineWaitKind waitKind : {
             bahamut::map::MapCoroutineWaitKind::Event,
             bahamut::map::MapCoroutineWaitKind::Signal,
             bahamut::map::MapCoroutineWaitKind::Time })
    {
        runCase(
            bahamut::map::MapLuaRuntimeActionKind::ContentAreaContentFinished,
            waitKind,
            0xB000 + static_cast<std::uint64_t>(waitKind),
            true);
    }

    for (const bahamut::map::MapCoroutineWaitKind waitKind : {
             bahamut::map::MapCoroutineWaitKind::Event,
             bahamut::map::MapCoroutineWaitKind::Signal,
             bahamut::map::MapCoroutineWaitKind::Time })
    {
        runCase(
            bahamut::map::MapLuaRuntimeActionKind::ContentAreaContentFailed,
            waitKind,
            0xC000 + static_cast<std::uint64_t>(waitKind),
            false);
    }
}

TEST_CASE("Map registration generations change on same-id re-add", "[map][map-runtime-content]")
{
    bahamut::map::CharacterCore          character = MakeCharacter();
    bahamut::map::CharacterScenarioQuest firstQuest;
    firstQuest.questId = 110001;
    character.RegisterScenarioQuest(firstQuest);
    const std::uint64_t firstQuestGeneration = firstQuest.registrationGeneration;
    character.scenarioQuests.push_back(firstQuest);
    character.scenarioQuests.clear();

    bahamut::map::CharacterScenarioQuest replacementQuest;
    replacementQuest.questId = 110001;
    character.RegisterScenarioQuest(replacementQuest);
    const std::uint64_t replacementQuestGeneration = replacementQuest.registrationGeneration;

    bahamut::map::MapSession          session;
    bahamut::map::MapContentAreaState area;
    area.contentAreaId = 7;
    session.RegisterContentArea(area);
    const std::uint64_t firstAreaGeneration = area.registrationGeneration;
    session.contentAreas.push_back(std::move(area));
    session.RegisterContentArea(session.contentAreas.front());
    const std::uint64_t updatedAreaGeneration =
        session.contentAreas.front().registrationGeneration;
    bahamut::map::MapContentActorState firstActor;
    firstActor.actorId = 0xA0000001;
    session.RegisterContentActor(firstActor);
    const std::uint64_t firstActorGeneration = firstActor.registrationGeneration;
    session.contentAreas.front().spawnedActors.push_back(firstActor);
    session.RegisterContentActor(session.contentAreas.front().spawnedActors.front());
    const std::uint64_t updatedActorGeneration =
        session.contentAreas.front().spawnedActors.front().registrationGeneration;
    session.contentAreas.front().spawnedActors.clear();
    bahamut::map::MapContentActorState replacementActor;
    replacementActor.actorId = 0xA0000001;
    session.RegisterContentActor(replacementActor);

    bahamut::map::MapDirectorState firstDirector;
    firstDirector.actorId = 0xB0000001;
    session.RegisterDirector(firstDirector);
    const std::uint64_t firstDirectorGeneration = firstDirector.registrationGeneration;
    session.directors.push_back(firstDirector);
    session.RegisterDirector(session.directors.front());
    const std::uint64_t updatedDirectorGeneration =
        session.directors.front().registrationGeneration;
    session.directors.clear();
    bahamut::map::MapDirectorState replacementDirector;
    replacementDirector.actorId = 0xB0000001;
    session.RegisterDirector(replacementDirector);

    session.contentAreas.clear();
    bahamut::map::MapContentAreaState replacementArea;
    replacementArea.contentAreaId = 7;
    session.RegisterContentArea(replacementArea);

    BAHAMUT_REQUIRE((firstQuestGeneration != 0 && replacementQuestGeneration != 0 && firstQuestGeneration != replacementQuestGeneration), "same-id quest re-adds must receive fresh registration generations");
    BAHAMUT_REQUIRE((firstActorGeneration != 0 && replacementActor.registrationGeneration != 0 && firstActorGeneration != replacementActor.registrationGeneration), "same-id content actor re-adds must receive fresh registration generations");
    BAHAMUT_REQUIRE(updatedActorGeneration == firstActorGeneration, "content actor updates must preserve their registration generation");
    BAHAMUT_REQUIRE((firstDirectorGeneration != 0 && replacementDirector.registrationGeneration != 0 && firstDirectorGeneration != replacementDirector.registrationGeneration), "same-id director re-adds must receive fresh registration generations");
    BAHAMUT_REQUIRE(updatedDirectorGeneration == firstDirectorGeneration, "director updates must preserve their registration generation");
    BAHAMUT_REQUIRE((firstAreaGeneration != 0 && replacementArea.registrationGeneration != 0 && firstAreaGeneration != replacementArea.registrationGeneration), "same-id content area re-adds must receive fresh registration generations");
    BAHAMUT_REQUIRE(updatedAreaGeneration == firstAreaGeneration, "content area updates must preserve their registration generation");
}

TEST_CASE("Peer visibility spawns both directions on zone-in complete", "[map][map-runtime-content]")
{
    bahamut::map::CharacterCore primary =
        bahamut::test::MakeTestCharacter(2, 0x100, "Aldric");
    bahamut::map::CharacterCore peer =
        bahamut::test::MakeTestCharacter(2, 0x200, "Naoki");

    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(
        bahamut::test::TestChar::Create(std::move(primary)));
    characterFixtures.push_back(
        bahamut::test::TestChar::Create(std::move(peer)));

    const bahamut::map::ZoneRegistry zoneRegistry = bahamut::test::ProductionZoneRegistry();
    bahamut::map::SeededMapRuntime   runtime(zoneRegistry);

    auto login = [&runtime](std::uint32_t sessionId)
    {
        const auto packet = BuildLanguageCodePacket(sessionId, 1);
        if (!packet.has_value())
        {
            return bahamut::map::MapRuntimeResult{};
        }
        const auto bytes = MakeStream({ *packet });
        if (!bytes.has_value())
        {
            return bahamut::map::MapRuntimeResult{};
        }
        auto control = runtime.ProcessSessionBegin(
            bahamut::ipc::SessionBegin{ sessionId, true });
        return RunControlThenClientStream(runtime, std::move(control), *bytes);
    };
    auto sendZoneInComplete = [&runtime](std::uint32_t sessionId, std::uint32_t timestamp)
    {
        const auto packet = BuildZoneInCompletePacket(sessionId, timestamp);
        if (!packet.has_value())
        {
            return bahamut::map::MapRuntimeResult{};
        }
        const auto bytes = MakeStream({ *packet });
        if (!bytes.has_value())
        {
            return bahamut::map::MapRuntimeResult{};
        }
        return runtime.ProcessClientPacketStream(*bytes);
    };

    const bahamut::map::MapRuntimeResult primaryLogin = login(0x100);
    BAHAMUT_REQUIRE(primaryLogin.Succeeded(), "peer visibility primary login should process");
    const bahamut::map::MapRuntimeResult primaryZoneIn = sendZoneInComplete(0x100, 1);
    BAHAMUT_REQUIRE(primaryZoneIn.Succeeded(), "peer visibility primary zone-in-complete should process");

    const bahamut::map::MapRuntimeResult peerLogin = login(0x200);
    BAHAMUT_REQUIRE(peerLogin.Succeeded(), "peer visibility peer login should process");
    const bahamut::map::MapRuntimeResult peerZoneIn = sendZoneInComplete(0x200, 1);
    BAHAMUT_REQUIRE(peerZoneIn.Succeeded(), "peer visibility peer zone-in-complete should process");

    const bahamut::map::MapRuntimeResult peerDrain = runtime.ProcessDrainPendingSends(0x200);

    const std::optional<std::size_t> addIndex =
        FindOpcodeIndex(peerDrain.clientSends, bahamut::protocol::MapServerOpcode::AddActor);
    const std::optional<std::size_t> instantiateIndex = FindOpcodeIndex(
        peerDrain.clientSends,
        bahamut::protocol::MapServerOpcode::ActorInstantiate);

    BAHAMUT_REQUIRE((addIndex.has_value() && peerDrain.clientSends[*addIndex].header.sourceId == 0x100), "peer zone-in-complete should spawn the primary player with AddActor");
    BAHAMUT_REQUIRE((instantiateIndex.has_value() && peerDrain.clientSends[*instantiateIndex].header.sourceId == 0x100), "peer zone-in-complete should instantiate the primary player");
    BAHAMUT_REQUIRE((addIndex.has_value() && instantiateIndex.has_value() && *addIndex < *instantiateIndex), "peer visibility spawn must send AddActor before ActorInstantiate");
    BAHAMUT_REQUIRE(!ContainsOpcodeFromSource(peerDrain.clientSends, bahamut::protocol::MapServerOpcode::AddActor, 0x200), "peer zone-in-complete queue must not spawn the peer itself");

    const bahamut::map::MapRuntimeResult primaryDrain = runtime.ProcessDrainPendingSends(0x100);
    BAHAMUT_REQUIRE(ContainsOpcodeFromSource(primaryDrain.clientSends, bahamut::protocol::MapServerOpcode::AddActor, 0x200), "primary drain should receive AddActor for the newly zoned-in peer");
    BAHAMUT_REQUIRE(ContainsOpcodeFromSource(primaryDrain.clientSends, bahamut::protocol::MapServerOpcode::ActorInstantiate, 0x200), "primary drain should receive ActorInstantiate for the newly zoned-in peer");

    // A repeated zone-in-complete ack must not re-spawn either side.
    const bahamut::map::MapRuntimeResult peerZoneInAgain = sendZoneInComplete(0x200, 2);
    BAHAMUT_REQUIRE(peerZoneInAgain.Succeeded(), "repeated peer zone-in-complete should process");

    const bahamut::map::MapRuntimeResult peerDrainAgain    = runtime.ProcessDrainPendingSends(0x200);
    const bahamut::map::MapRuntimeResult primaryDrainAgain = runtime.ProcessDrainPendingSends(0x100);
    BAHAMUT_REQUIRE(!ContainsOpcodeFromSource(peerDrainAgain.clientSends, bahamut::protocol::MapServerOpcode::AddActor, 0x100), "repeated peer zone-in-complete must not duplicate the primary player's AddActor");
    BAHAMUT_REQUIRE(primaryDrainAgain.clientSends.empty(), "repeated peer zone-in-complete must not enqueue new spawns for the primary session");
}

TEST_CASE("Peer visibility spawn publishes the live status expiry", "[map][map-runtime-content]")
{
    std::vector<bahamut::test::TestChar> fixtures;
    fixtures.push_back(bahamut::test::TestChar::Create(bahamut::test::MakeTestCharacter(2, 0x100, "Aldric")));
    fixtures.push_back(bahamut::test::TestChar::Create(bahamut::test::MakeTestCharacter(2, 0x200, "Naoki")));
    const bahamut::map::ZoneRegistry zoneRegistry = bahamut::test::ProductionZoneRegistry();
    bahamut::map::SeededMapRuntime   runtime(zoneRegistry);
    const auto                       join = [&runtime](std::uint32_t sessionId)
    {
        const auto login    = BuildLanguageCodePacket(sessionId, 1);
        const auto complete = BuildZoneInCompletePacket(sessionId, 1);
        REQUIRE(login.has_value());
        REQUIRE(complete.has_value());
        const auto loginBytes    = MakeStream({ *login });
        const auto completeBytes = MakeStream({ *complete });
        REQUIRE(loginBytes.has_value());
        REQUIRE(completeBytes.has_value());
        REQUIRE(RunControlThenClientStream(runtime, runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ sessionId, true }), *loginBytes).Succeeded());
        REQUIRE(runtime.ProcessClientPacketStream(*completeBytes).Succeeded());
    };

    join(0x100);
    REQUIRE(runtime.AddActorStatusEffect(0x100, 0x100, 223129U, 0, 0, 600, 0).Succeeded());
    auto* session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    const auto  effectId = bahamut::map::ToEffectId(23129U);
    const auto* held     = session->statusEffects.Get(effectId);
    REQUIRE(held != nullptr);
    REQUIRE(session->statusEffects.RefreshTime(effectId, held->appliedAt - 300000U));
    const auto expiry = static_cast<std::uint32_t>(session->statusEffects.Get(effectId)->ExpiresAt() / 1000U);
    REQUIRE(session->character->statusEffects.size() == 1U);

    join(0x200);
    const auto drained = runtime.ProcessDrainPendingSends(0x200);
    CHECK(LastStatusShownTime(drained.clientSends, 0x100, 0).value_or(0U) == expiry);
}

TEST_CASE("Peer visibility waits for both ready sessions", "[map][map-runtime-content]")
{
    std::vector<bahamut::test::TestChar> fixtures;
    fixtures.push_back(bahamut::test::TestChar::Create(
        bahamut::test::MakeTestCharacter(2, 0x100U, "Aldric")));
    fixtures.push_back(bahamut::test::TestChar::Create(
        bahamut::test::MakeTestCharacter(2, 0x200U, "Naoki")));
    const auto                     zoneRegistry = bahamut::test::ProductionZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    const auto login = [&runtime](std::uint32_t id)
    {
        const auto packet = BuildLanguageCodePacket(id, 1);
        const auto bytes  = packet ? MakeStream({ *packet }) : std::nullopt;
        return bytes && RunControlThenClientStream(
                            runtime, runtime.ProcessSessionBegin({ id, true }), *bytes)
                            .Succeeded();
    };
    const auto ready = [&runtime](std::uint32_t id)
    {
        const auto packet = BuildZoneInCompletePacket(id, 1);
        return packet && ProcessClientPacket(runtime, *packet).Succeeded();
    };
    const auto move = [&runtime](std::uint32_t id)
    {
        const auto* session = runtime.Sessions().GetSession(id);
        if (!session || !session->character)
        {
            return false;
        }
        const auto& position = session->character->position;
        const auto  packet   = BuildPositionUpdatePacket(
            id, static_cast<float>(position.x), static_cast<float>(position.y), static_cast<float>(position.z), static_cast<float>(position.rotation), 2);
        return packet && ProcessClientPacket(runtime, *packet).Succeeded();
    };
    BAHAMUT_REQUIRE((login(0x100U) && ready(0x100U) && login(0x200U)), "readiness fixture should leave the peer awaiting zone-in completion");
    static_cast<void>(runtime.ProcessDrainPendingSends(0x100U));
    static_cast<void>(runtime.ProcessDrainPendingSends(0x200U));
    BAHAMUT_REQUIRE((move(0x100U) && move(0x200U)), "loading peer movement should process");
    const auto primaryLoading = runtime.ProcessDrainPendingSends(0x100U);
    const auto peerLoading    = runtime.ProcessDrainPendingSends(0x200U);
    BAHAMUT_REQUIRE((primaryLoading.clientSends.empty() && peerLoading.clientSends.empty()), "neither session should spawn or send movement for a loading peer");
    BAHAMUT_REQUIRE((runtime.Sessions().GetSession(0x100U)->knownPlayerActorIds.empty() && runtime.Sessions().GetSession(0x200U)->knownPlayerActorIds.empty()), "a loading peer must not enter either known actor set");
    BAHAMUT_REQUIRE(ready(0x200U), "the peer should become ready through zone-in completion");
    const auto primaryReady = runtime.ProcessDrainPendingSends(0x100U);
    const auto peerReady    = runtime.ProcessDrainPendingSends(0x200U);
    const auto spawnCount   = [](const auto& sends, std::uint32_t actorId)
    {
        return std::count_if(sends.begin(), sends.end(), [actorId](const auto& packet)
                             {
                                 return HasOpcode(packet, bahamut::protocol::MapServerOpcode::AddActor) &&
                                        packet.header.sourceId == actorId;
                             });
    };
    BAHAMUT_REQUIRE((spawnCount(primaryReady.clientSends, 0x200U) == 1 && spawnCount(peerReady.clientSends, 0x100U) == 1), "readiness should spawn each peer exactly once");
    BAHAMUT_REQUIRE((ready(0x200U) && move(0x200U)), "ready peer movement should process");
    const auto primaryMove = runtime.ProcessDrainPendingSends(0x100U);
    BAHAMUT_REQUIRE((spawnCount(primaryMove.clientSends, 0x200U) == 0 && ContainsOpcodeFromSource(primaryMove.clientSends, bahamut::protocol::MapServerOpcode::MoveActorToPosition, 0x200U)), "ready peer movement should arrive without a duplicate spawn");
    auto* peer           = runtime.Sessions().GetSession(0x200U);
    peer->zoneInComplete = false;
    static_cast<void>(runtime.ProcessDrainPendingSends(0x200U));
    BAHAMUT_REQUIRE(move(0x100U), "movement toward a known loading viewer should process");
    const auto loadingViewer = runtime.ProcessDrainPendingSends(0x200U);
    BAHAMUT_REQUIRE(!ContainsOpcodeFromSource(loadingViewer.clientSends, bahamut::protocol::MapServerOpcode::MoveActorToPosition, 0x100U), "known actor membership must not admit movement to a loading viewer");
}

TEST_CASE("Peer visibility removes a peer that is out of range", "[map][map-runtime-content]")
{
    bahamut::map::CharacterCore primary =
        bahamut::test::MakeTestCharacter(2, 0x100, "Aldric");
    bahamut::map::CharacterCore peer =
        bahamut::test::MakeTestCharacter(2, 0x200, "Naoki");

    const float startX        = static_cast<float>(primary.position.x);
    const float startY        = static_cast<float>(primary.position.y);
    const float startZ        = static_cast<float>(primary.position.z);
    const float startRotation = static_cast<float>(primary.position.rotation);

    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(
        bahamut::test::TestChar::Create(std::move(primary)));
    characterFixtures.push_back(
        bahamut::test::TestChar::Create(std::move(peer)));

    const bahamut::map::ZoneRegistry zoneRegistry = bahamut::test::ProductionZoneRegistry();
    bahamut::map::SeededMapRuntime   runtime(zoneRegistry);

    BAHAMUT_REQUIRE(EstablishPeerVisibilityPair(runtime, 0x100, 0x200), "peer visibility range test setup should establish mutual visibility");

    // 500 units clears the 50-unit area-of-interest radius by a wide margin.
    const std::optional<bahamut::protocol::SubPacket> moveAway =
        BuildPositionUpdatePacket(0x100, startX + 500.0F, startY, startZ, startRotation, 2);
    const std::optional<std::vector<std::uint8_t>> moveAwayBytes =
        moveAway.has_value() ? MakeStream({ *moveAway }) : std::nullopt;
    BAHAMUT_REQUIRE(moveAwayBytes.has_value(), "peer visibility range move-away stream should build");

    const bahamut::map::MapRuntimeResult moveAwayResult =
        runtime.ProcessClientPacketStream(*moveAwayBytes);
    const bahamut::map::MapRuntimeResult moverDrain = runtime.ProcessDrainPendingSends(0x100);
    BAHAMUT_REQUIRE(moveAwayResult.Succeeded(), "peer visibility range move-away should process");
    BAHAMUT_REQUIRE(ContainsOpcodeFromSource(moverDrain.clientSends, bahamut::protocol::MapServerOpcode::RemoveActor, 0x200), "moving out of range should remove the peer from the mover's queued view");

    const bahamut::map::MapRuntimeResult peerDrain = runtime.ProcessDrainPendingSends(0x200);
    BAHAMUT_REQUIRE(ContainsOpcodeFromSource(peerDrain.clientSends, bahamut::protocol::MapServerOpcode::RemoveActor, 0x100), "moving out of range should remove the mover from the peer's drained view");

    const std::optional<bahamut::protocol::SubPacket> moveBack =
        BuildPositionUpdatePacket(0x100, startX, startY, startZ, startRotation, 2);
    const std::optional<std::vector<std::uint8_t>> moveBackBytes =
        moveBack.has_value() ? MakeStream({ *moveBack }) : std::nullopt;
    BAHAMUT_REQUIRE(moveBackBytes.has_value(), "peer visibility range move-back stream should build");

    const bahamut::map::MapRuntimeResult moveBackResult =
        runtime.ProcessClientPacketStream(*moveBackBytes);
    const bahamut::map::MapRuntimeResult moverDrainAfterReturn =
        runtime.ProcessDrainPendingSends(0x100);
    const bahamut::map::MapRuntimeResult peerDrainAfterReturn =
        runtime.ProcessDrainPendingSends(0x200);

    BAHAMUT_REQUIRE(moveBackResult.Succeeded(), "peer visibility range move-back should process");
    BAHAMUT_REQUIRE(ContainsOpcodeFromSource(moverDrainAfterReturn.clientSends, bahamut::protocol::MapServerOpcode::AddActor, 0x200), "moving back into range should respawn the peer for the mover");
    BAHAMUT_REQUIRE(ContainsOpcodeFromSource(peerDrainAfterReturn.clientSends, bahamut::protocol::MapServerOpcode::AddActor, 0x100), "moving back into range should respawn the mover for the peer");
}

// Guards the delivery-order invariant: an AoI flap between drains must leave
// RemoveActor ahead of the respawn AddActor in one session's queue.
TEST_CASE("A peer visibility flap keeps queue order", "[map][map-runtime-content]")
{
    bahamut::map::CharacterCore primary =
        bahamut::test::MakeTestCharacter(2, 0x100, "Aldric");
    bahamut::map::CharacterCore peer =
        bahamut::test::MakeTestCharacter(2, 0x200, "Naoki");

    const float startX        = static_cast<float>(primary.position.x);
    const float startY        = static_cast<float>(primary.position.y);
    const float startZ        = static_cast<float>(primary.position.z);
    const float startRotation = static_cast<float>(primary.position.rotation);

    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(
        bahamut::test::TestChar::Create(std::move(primary)));
    characterFixtures.push_back(
        bahamut::test::TestChar::Create(std::move(peer)));

    const bahamut::map::ZoneRegistry zoneRegistry = bahamut::test::ProductionZoneRegistry();
    bahamut::map::SeededMapRuntime   runtime(zoneRegistry);

    BAHAMUT_REQUIRE(EstablishPeerVisibilityPair(runtime, 0x100, 0x200), "peer visibility flap test setup should establish mutual visibility");

    auto sendMove = [&runtime, startY, startZ, startRotation](float x)
    {
        const std::optional<bahamut::protocol::SubPacket> move =
            BuildPositionUpdatePacket(0x100, x, startY, startZ, startRotation, 2);
        const std::optional<std::vector<std::uint8_t>> bytes =
            move.has_value() ? MakeStream({ *move }) : std::nullopt;
        return bytes.has_value() && runtime.ProcessClientPacketStream(*bytes).Succeeded();
    };

    BAHAMUT_REQUIRE(sendMove(startX + 500.0F), "flap move-away should process");
    BAHAMUT_REQUIRE(sendMove(startX), "flap move-back should process");

    const bahamut::map::MapRuntimeResult moverDrain = runtime.ProcessDrainPendingSends(0x100);
    const bahamut::map::MapRuntimeResult peerDrain  = runtime.ProcessDrainPendingSends(0x200);

    auto removeBeforeAdd = [](const std::vector<bahamut::protocol::SubPacket>& sends,
                              std::uint32_t                                    actorId)
    {
        std::optional<std::size_t> removeIndex;
        std::optional<std::size_t> addIndex;
        for (std::size_t index = 0; index < sends.size(); ++index)
        {
            if (sends[index].header.sourceId != actorId)
            {
                continue;
            }
            if (!removeIndex.has_value() &&
                HasOpcode(sends[index], bahamut::protocol::MapServerOpcode::RemoveActor))
            {
                removeIndex = index;
            }
            if (!addIndex.has_value() &&
                HasOpcode(sends[index], bahamut::protocol::MapServerOpcode::AddActor))
            {
                addIndex = index;
            }
        }
        return removeIndex.has_value() && addIndex.has_value() && *removeIndex < *addIndex;
    };

    BAHAMUT_REQUIRE(removeBeforeAdd(moverDrain.clientSends, 0x200), "flap must queue the peer's RemoveActor before its respawn AddActor");
    BAHAMUT_REQUIRE(removeBeforeAdd(peerDrain.clientSends, 0x100), "flap must queue the mover's RemoveActor before its respawn AddActor");
}

TEST_CASE("Peer visibility removes the actor from peers on session end", "[map][map-runtime-content]")
{
    bahamut::map::CharacterCore primary =
        bahamut::test::MakeTestCharacter(2, 0x100, "Aldric");
    bahamut::map::CharacterCore peer =
        bahamut::test::MakeTestCharacter(2, 0x200, "Naoki");

    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(
        bahamut::test::TestChar::Create(std::move(primary)));
    characterFixtures.push_back(
        bahamut::test::TestChar::Create(std::move(peer)));

    const bahamut::map::ZoneRegistry zoneRegistry = bahamut::test::ProductionZoneRegistry();
    bahamut::map::SeededMapRuntime   runtime(zoneRegistry);

    BAHAMUT_REQUIRE(EstablishPeerVisibilityPair(runtime, 0x100, 0x200), "peer visibility session-end test setup should establish mutual visibility");

    const bahamut::map::MapRuntimeResult endResult =
        runtime.ProcessSessionEnd(bahamut::ipc::SessionEnd{ 0x200, MakeDestination(0) });
    BAHAMUT_REQUIRE(endResult.Succeeded(), "peer visibility session end should process");

    const bahamut::map::MapRuntimeResult primaryDrain = runtime.ProcessDrainPendingSends(0x100);
    BAHAMUT_REQUIRE(ContainsOpcodeFromSource(primaryDrain.clientSends, bahamut::protocol::MapServerOpcode::RemoveActor, 0x200), "session end should remove the departed peer from the remaining session's view");
}

// Indices, in queue order, of packets carrying opcode from sourceId to targetId.
static std::vector<std::size_t> FindOpcodeIndicesFromSourceToTarget(
    std::span<const bahamut::protocol::SubPacket> packets,
    bahamut::protocol::MapServerOpcode            opcode,
    std::uint32_t                                 sourceId,
    std::uint32_t                                 targetId)
{
    std::vector<std::size_t> indices;
    for (std::size_t index = 0; index < packets.size(); ++index)
    {
        if (HasOpcode(packets[index], opcode) &&
            packets[index].header.sourceId == sourceId &&
            packets[index].header.targetId == targetId)
        {
            indices.push_back(index);
        }
    }
    return indices;
}

static bool SendLanguageCode(bahamut::map::MapRuntime& runtime, std::uint32_t sessionId)
{
    const std::optional<bahamut::protocol::SubPacket> packet = BuildLanguageCodePacket(sessionId, 1);
    const std::optional<std::vector<std::uint8_t>>    bytes =
        packet.has_value() ? MakeStream({ *packet }) : std::nullopt;
    return bytes.has_value() && runtime.ProcessClientPacketStream(*bytes).Succeeded();
}

static bool SendZoneInComplete(
    bahamut::map::MapRuntime& runtime,
    std::uint32_t             sessionId,
    std::uint32_t             timestamp)
{
    const std::optional<bahamut::protocol::SubPacket> packet = BuildZoneInCompletePacket(sessionId, timestamp);
    const std::optional<std::vector<std::uint8_t>>    bytes =
        packet.has_value() ? MakeStream({ *packet }) : std::nullopt;
    return bytes.has_value() && runtime.ProcessClientPacketStream(*bytes).Succeeded();
}

// Same primitives as EstablishPeerVisibilityPair, without its final drains, so
// the first session keeps the second session's queued spawn.
static bool EstablishUndrainedPeerPair(
    bahamut::map::MapRuntime& runtime,
    std::uint32_t             firstSessionId,
    std::uint32_t             secondSessionId)
{
    const auto login = [&runtime](std::uint32_t sessionId)
    {
        const std::optional<bahamut::protocol::SubPacket> packet = BuildLanguageCodePacket(sessionId, 1);
        const std::optional<std::vector<std::uint8_t>>    bytes =
            packet.has_value() ? MakeStream({ *packet }) : std::nullopt;
        if (!bytes.has_value())
        {
            return false;
        }
        return RunControlThenClientStream(
                   runtime,
                   runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ sessionId, true }),
                   *bytes)
            .Succeeded();
    };
    return login(firstSessionId) && SendZoneInComplete(runtime, firstSessionId, 1) &&
           login(secondSessionId) && SendZoneInComplete(runtime, secondSessionId, 1);
}

TEST_CASE("Accepted player session replacement revokes peer visibility", "[map][session][visibility][database][map-runtime-content]")
{
    using bahamut::protocol::MapServerOpcode;

    constexpr std::uint32_t kViewerId   = 0x100;
    constexpr std::uint32_t kReplacedId = 0x200;

    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(
        bahamut::test::TestChar::Create(bahamut::test::MakeTestCharacter(2, kViewerId, "Aldric")));
    characterFixtures.push_back(
        bahamut::test::TestChar::Create(bahamut::test::MakeTestCharacter(2, kReplacedId, "Naoki")));

    const bahamut::map::ZoneRegistry zoneRegistry = bahamut::test::ProductionZoneRegistry();
    bahamut::map::SeededMapRuntime   runtime(zoneRegistry);

    struct Observed
    {
        std::vector<std::size_t> add;
        std::vector<std::size_t> instantiate;
        std::vector<std::size_t> remove;
    };

    struct Admitted
    {
        std::uint32_t actorId  = 0;
        std::uint64_t oldLocal = 0;
        std::uint64_t oldWorld = 0;
        std::uint64_t newLocal = 0;
        std::uint64_t newWorld = 0;
    };

    const auto knows = [&runtime](std::uint32_t observerId, std::uint32_t actorId)
    {
        const bahamut::map::MapSession* session = runtime.Sessions().GetSession(observerId);
        return session != nullptr &&
               std::find(session->knownPlayerActorIds.begin(), session->knownPlayerActorIds.end(), actorId) !=
                   session->knownPlayerActorIds.end();
    };
    const auto isReady = [&runtime](std::uint32_t sessionId)
    {
        const bahamut::map::MapSession* session = runtime.Sessions().GetSession(sessionId);
        return session != nullptr &&
               bahamut::map::IsReadyPlayerSession(*session, runtime.Sessions(), runtime.Players());
    };
    // ProcessDrainPendingSends stamps the viewer as the target of what it drains.
    const auto drainViewer = [&runtime]()
    {
        const bahamut::map::MapRuntimeResult drained = runtime.ProcessDrainPendingSends(kViewerId);
        Observed                             observed;
        observed.add         = FindOpcodeIndicesFromSourceToTarget(drained.clientSends, MapServerOpcode::AddActor, kReplacedId, kViewerId);
        observed.instantiate = FindOpcodeIndicesFromSourceToTarget(drained.clientSends, MapServerOpcode::ActorInstantiate, kReplacedId, kViewerId);
        observed.remove      = FindOpcodeIndicesFromSourceToTarget(drained.clientSends, MapServerOpcode::RemoveActor, kReplacedId, kViewerId);
        return observed;
    };
    const auto requireSilent = [](const Observed& observed)
    {
        BAHAMUT_REQUIRE(observed.add.empty(), "no old-actor AddActor should be queued");
        BAHAMUT_REQUIRE(observed.instantiate.empty(), "no old-actor ActorInstantiate should be queued");
        BAHAMUT_REQUIRE(observed.remove.empty(), "no old-actor RemoveActor should be queued");
    };
    const auto establish = [&](bool drained)
    {
        BAHAMUT_REQUIRE((drained ? EstablishPeerVisibilityPair(runtime, kViewerId, kReplacedId) : EstablishUndrainedPeerPair(runtime, kViewerId, kReplacedId)), "peer pair setup should process");
        BAHAMUT_REQUIRE((isReady(kViewerId) && isReady(kReplacedId)), "both sessions should be ready before replacement");
        BAHAMUT_REQUIRE((knows(kViewerId, kReplacedId) && knows(kReplacedId, kViewerId)), "both sessions should know each other before replacement");
    };
    const auto acceptReplacement = [&]()
    {
        const bahamut::map::MapSession* before = runtime.Sessions().GetSession(kReplacedId);
        BAHAMUT_REQUIRE((before != nullptr && before->character.has_value()), "the replaced session should exist");
        Admitted admitted;
        admitted.actorId  = before->ActorId();
        admitted.oldLocal = before->registrationGeneration;
        admitted.oldWorld = before->worldRegistrationGeneration;
        admitted.newWorld = admitted.oldWorld + 1;
        BAHAMUT_REQUIRE(admitted.actorId == kReplacedId, "the replaced actor should be the session's character");

        const bahamut::map::MapRuntimeResult begin = runtime.ProcessSessionBegin(
            bahamut::ipc::SessionBegin{ kReplacedId, true, 0, admitted.newWorld });
        BAHAMUT_REQUIRE(begin.Succeeded(), "same-id replacement Begin should be accepted");

        const bahamut::map::MapSession* after = runtime.Sessions().GetSession(kReplacedId);
        BAHAMUT_REQUIRE(after != nullptr, "the replacement session should exist");
        admitted.newLocal = after->registrationGeneration;
        BAHAMUT_REQUIRE((admitted.newLocal != 0 && admitted.newLocal != admitted.oldLocal), "the replacement should take a fresh local registration");
        BAHAMUT_REQUIRE(after->worldRegistrationGeneration == admitted.newWorld, "the replacement should take the supplied World registration");
        BAHAMUT_REQUIRE((!after->zoneInComplete && !isReady(kReplacedId)), "the replacement should stay unready before LanguageCode");
        return admitted;
    };

    SECTION("stationary viewer is told before LanguageCode")
    {
        establish(true);
        const Admitted admitted = acceptReplacement();

        BAHAMUT_REQUIRE(!knows(kViewerId, admitted.actorId), "the viewer should drop the old actor at accepted Begin");
        const Observed first = drainViewer();
        BAHAMUT_REQUIRE((first.remove.size() == 1 && first.add.empty() && first.instantiate.empty()), "the viewer should receive exactly one old-actor removal and no spawn");
        requireSilent(drainViewer());
    }

    SECTION("queued old spawn stays ordered before its removal")
    {
        establish(false);
        BAHAMUT_REQUIRE(runtime.HasPendingSessionSends(kViewerId), "the viewer should hold the queued old spawn");
        const Admitted admitted = acceptReplacement();

        BAHAMUT_REQUIRE(!knows(kViewerId, admitted.actorId), "the viewer should drop the old actor at accepted Begin");
        const Observed observed = drainViewer();
        BAHAMUT_REQUIRE((observed.add.size() == 1 && observed.instantiate.size() == 1 && observed.remove.size() == 1), "the queued old spawn and one removal should both reach the viewer");
        BAHAMUT_REQUIRE((observed.add[0] < observed.instantiate[0] && observed.instantiate[0] < observed.remove[0]), "the removal should follow the queued old spawn");
    }

    SECTION("replacement arrival follows the queued closure")
    {
        establish(true);
        const Admitted admitted = acceptReplacement();
        BAHAMUT_REQUIRE(!knows(kViewerId, admitted.actorId), "the viewer should drop the old actor at accepted Begin");

        BAHAMUT_REQUIRE(SendLanguageCode(runtime, kReplacedId), "replacement LanguageCode should process");
        BAHAMUT_REQUIRE(SendZoneInComplete(runtime, kReplacedId, 1), "replacement ZoneInComplete should process");
        const bahamut::map::MapSession* arrived = runtime.Sessions().GetSession(kReplacedId);
        BAHAMUT_REQUIRE((arrived != nullptr && arrived->registrationGeneration == admitted.newLocal), "arrival should keep the replacement's local registration");
        BAHAMUT_REQUIRE(isReady(kReplacedId), "the replacement should be ready after arrival");
        BAHAMUT_REQUIRE((knows(kViewerId, kReplacedId) && knows(kReplacedId, kViewerId)), "arrival should restore reciprocal membership");

        const Observed arrival = drainViewer();
        BAHAMUT_REQUIRE((arrival.remove.size() == 1 && arrival.add.size() == 1 && arrival.instantiate.size() == 1), "the viewer should see one removal then one fresh spawn");
        BAHAMUT_REQUIRE((arrival.remove[0] < arrival.add[0] && arrival.add[0] < arrival.instantiate[0]), "the removal should precede the replacement spawn");

        // Post-arrival duplicates are controls; they must add no visibility traffic.
        BAHAMUT_REQUIRE(SendZoneInComplete(runtime, kReplacedId, 2), "the repeated ZoneInComplete should process");
        const bahamut::map::CharacterPosition             position = arrived->character->position;
        const std::optional<bahamut::protocol::SubPacket> move     = BuildPositionUpdatePacket(
            kReplacedId, static_cast<float>(position.x), static_cast<float>(position.y), static_cast<float>(position.z), static_cast<float>(position.rotation), 2);
        BAHAMUT_REQUIRE(move.has_value(), "the observer position update should build");
        BAHAMUT_REQUIRE(ProcessClientPacket(runtime, *move).Succeeded(), "the observer position update should process");
        requireSilent(drainViewer());
        BAHAMUT_REQUIRE((isReady(kReplacedId) && knows(kViewerId, kReplacedId)), "duplicates should preserve readiness and membership");

        // A stale End for the old World generation must not touch the replacement.
        static_cast<void>(runtime.ProcessSessionEnd(
            bahamut::ipc::SessionEnd{ kReplacedId, MakeDestination(0), admitted.oldWorld }));
        const bahamut::map::MapSession* held = runtime.Sessions().GetSession(kReplacedId);
        BAHAMUT_REQUIRE((held != nullptr && held->registrationGeneration == admitted.newLocal && held->worldRegistrationGeneration == admitted.newWorld), "the stale End should keep the replacement's identity");
        BAHAMUT_REQUIRE((isReady(kReplacedId) && knows(kViewerId, kReplacedId)), "the stale End should keep readiness and membership");
        requireSilent(drainViewer());
    }

    SECTION("held admission preserves the visible owner")
    {
        establish(true);
        bahamut::map::MapSession* current = runtime.Sessions().GetSession(kReplacedId);
        BAHAMUT_REQUIRE(current != nullptr, "the replaced session should exist");
        const std::uint64_t local   = current->registrationGeneration;
        const std::uint64_t world   = current->worldRegistrationGeneration;
        current->questOutcomeSaving = true;

        const bahamut::map::MapRuntimeResult held = runtime.ProcessSessionBegin(
            bahamut::ipc::SessionBegin{ kReplacedId, true, 0, world + 1 });
        BAHAMUT_REQUIRE((!held.Succeeded() && held.error == bahamut::map::MapRuntimeError::CharacterSaveFailed), "a saving session should hold replacement admission");
        current = runtime.Sessions().GetSession(kReplacedId);
        BAHAMUT_REQUIRE((current != nullptr && current->registrationGeneration == local && current->worldRegistrationGeneration == world), "the held Begin should keep the current identity");
        BAHAMUT_REQUIRE(isReady(kReplacedId), "the held Begin should keep the session ready");
        BAHAMUT_REQUIRE((knows(kViewerId, kReplacedId) && knows(kReplacedId, kViewerId)), "the held Begin should keep reciprocal membership");
        requireSilent(drainViewer());

        current->questOutcomeSaving = false;
        const Admitted admitted     = acceptReplacement();
        BAHAMUT_REQUIRE(!knows(kViewerId, admitted.actorId), "the accepted Begin should despawn the old actor");
        const Observed observed = drainViewer();
        BAHAMUT_REQUIRE((observed.remove.size() == 1 && observed.add.empty() && observed.instantiate.empty()), "the accepted Begin should queue exactly one removal");
    }
}

static void ConfigureContentCreateOnLogin(FakeMapLuaRuntime& luaRuntime)
{
    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);

    bahamut::map::MapLuaRuntimeAction createContentArea;
    createContentArea.kind          = bahamut::map::MapLuaRuntimeActionKind::ZoneCreateContentArea;
    createContentArea.actorId       = directorActorId;
    createContentArea.memberActorId = 0x100;
    createContentArea.contentAreaClassPath =
        "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    createContentArea.contentAreaContentScript = "man0l01";
    createContentArea.contentAreaName          = "SimpleContent30002";
    createContentArea.directorPath             = "Quest/QuestDirectorMan0l001";

    bahamut::map::MapLuaRuntimeAction addDirector;
    addDirector.kind    = bahamut::map::MapLuaRuntimeActionKind::AddDirector;
    addDirector.actorId = directorActorId;

    bahamut::map::MapLuaRuntimeAction addDirectorMember;
    addDirectorMember.kind          = bahamut::map::MapLuaRuntimeActionKind::DirectorAddMember;
    addDirectorMember.actorId       = directorActorId;
    addDirectorMember.memberActorId = directorActorId;

    bahamut::map::MapLuaRuntimeAction startDirector;
    startDirector.kind                   = bahamut::map::MapLuaRuntimeActionKind::DirectorStartDirector;
    startDirector.actorId                = directorActorId;
    startDirector.directorSpawnImmediate = false;

    bahamut::map::MapLuaRuntimeAction startContentGroup;
    startContentGroup.kind =
        bahamut::map::MapLuaRuntimeActionKind::DirectorStartContentGroup;
    startContentGroup.actorId = directorActorId;

    bahamut::map::MapLuaRuntimeAction contentZoneChange;
    contentZoneChange.kind =
        bahamut::map::MapLuaRuntimeActionKind::WorldManagerDoZoneChangeContent;
    contentZoneChange.actorId          = 0x100;
    contentZoneChange.contentAreaId    = 0;
    contentZoneChange.hasContentAreaId = true;
    contentZoneChange.spawnType        = 16;
    contentZoneChange.destinationPosition =
        bahamut::map::CharacterPosition{ -5.000, 16.350, 6.000, 0.500 };

    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;
    luaRuntime.runtimeActions    = {
        createContentArea,
        addDirector,
        addDirectorMember,
        startDirector,
        startContentGroup,
        contentZoneChange
    };
}

// Logs in 0x100 and 0x200 against a runtime whose OnLogin hook creates and
// enters a same-named content area, so each session holds its own instance.
static void PrimeTwoSessionsInSameNamedContent(
    std::vector<bahamut::test::TestChar>& characterFixtures,
    bahamut::map::MapRuntime&             runtime)
{
    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "two-instance login packet should build");
    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "two-instance login stream should build");
    bahamut::map::MapRuntimeResult first = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    BAHAMUT_REQUIRE(first.Succeeded(), "two-instance first login should process");

    PrimeSecondSession(characterFixtures, runtime, 0x200);
}

TEST_CASE("Content area create assigns distinct instance ids across sessions", "[map][map-runtime-content]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(
        bahamut::test::TestChar::Create(MakeCharacter()));
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    ConfigureContentCreateOnLogin(luaRuntime);
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeTwoSessionsInSameNamedContent(characterFixtures, runtime);

    const bahamut::map::MapSession* first  = runtime.Sessions().GetSession(0x100);
    const bahamut::map::MapSession* second = runtime.Sessions().GetSession(0x200);
    BAHAMUT_REQUIRE((first != nullptr && second != nullptr && first->contentAreas.size() == 1 && second->contentAreas.size() == 1 && first->character.has_value() && second->character.has_value()), "both sessions should hold one content area");

    const bahamut::map::MapContentAreaState& firstArea  = first->contentAreas[0];
    const bahamut::map::MapContentAreaState& secondArea = second->contentAreas[0];
    BAHAMUT_REQUIRE((firstArea.areaName == secondArea.areaName && firstArea.privateAreaType == secondArea.privateAreaType), "both instances should share the same client-visible name and type");
    BAHAMUT_REQUIRE(bahamut::map::ContentInstanceIdOf(firstArea) != bahamut::map::ContentInstanceIdOf(secondArea), "same-named content areas should get distinct instance ids");
    BAHAMUT_REQUIRE((first->character->currentContentInstanceId == bahamut::map::ContentInstanceIdOf(firstArea) && first->character->currentContentInstanceId != 0), "first character should carry its own instance stamp");
    BAHAMUT_REQUIRE((second->character->currentContentInstanceId == bahamut::map::ContentInstanceIdOf(secondArea) && second->character->currentContentInstanceId != 0), "second character should carry its own instance stamp");
    BAHAMUT_REQUIRE(first->currentContentGroupId == bahamut::map::MakeSessionContentGroupId(0x100, 1), "first content group id should mix the owning session");
    BAHAMUT_REQUIRE(second->currentContentGroupId == bahamut::map::MakeSessionContentGroupId(0x200, 1), "second content group id should mix the owning session");
    BAHAMUT_REQUIRE(first->currentContentGroupId != second->currentContentGroupId, "content group ids should never collide across sessions");
}

TEST_CASE("Content instances are not visibility or emote peers", "[map][map-runtime-content]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(
        bahamut::test::TestChar::Create(MakeCharacter()));
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    ConfigureContentCreateOnLogin(luaRuntime);
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeTwoSessionsInSameNamedContent(characterFixtures, runtime);

    auto sendZoneInComplete = [&runtime](std::uint32_t sessionId, std::uint32_t timestamp)
    {
        const auto packet = BuildZoneInCompletePacket(sessionId, timestamp);
        if (!packet.has_value())
        {
            return bahamut::map::MapRuntimeResult{};
        }
        const auto bytes = MakeStream({ *packet });
        if (!bytes.has_value())
        {
            return bahamut::map::MapRuntimeResult{};
        }
        return runtime.ProcessClientPacketStream(*bytes);
    };

    BAHAMUT_REQUIRE(sendZoneInComplete(0x100, 1).Succeeded(), "first content zone-in-complete should process");
    BAHAMUT_REQUIRE(sendZoneInComplete(0x200, 1).Succeeded(), "second content zone-in-complete should process");

    const bahamut::map::MapRuntimeResult firstDrain  = runtime.ProcessDrainPendingSends(0x100);
    const bahamut::map::MapRuntimeResult secondDrain = runtime.ProcessDrainPendingSends(0x200);
    BAHAMUT_REQUIRE(!ContainsOpcodeFromSource(firstDrain.clientSends, bahamut::protocol::MapServerOpcode::AddActor, 0x200), "first instance must not spawn the other instance's player");
    BAHAMUT_REQUIRE(!ContainsOpcodeFromSource(secondDrain.clientSends, bahamut::protocol::MapServerOpcode::AddActor, 0x100), "second instance must not spawn the other instance's player");

    // Zero both group ids so the exclusion below proves the instance stamp
    // alone, not the session-mixed content group id.
    bahamut::map::MapSession* firstSession  = runtime.Sessions().GetSession(0x100);
    bahamut::map::MapSession* secondSession = runtime.Sessions().GetSession(0x200);
    BAHAMUT_REQUIRE((firstSession != nullptr && secondSession != nullptr), "both content sessions should exist before the emote check");
    firstSession->currentContentGroupId  = 0;
    secondSession->currentContentGroupId = 0;
    secondSession->zoneInComplete        = true;

    // A position update re-runs the visibility sweep, so this proves the
    // stamp check in CollectPlayerVisibilityPeers without the group ids.
    const std::optional<bahamut::protocol::SubPacket> resyncMove =
        BuildPositionUpdatePacket(0x100, -4.0F, 16.35F, 6.0F, 0.5F, 2);
    const std::optional<std::vector<std::uint8_t>> resyncBytes =
        resyncMove.has_value() ? MakeStream({ *resyncMove }) : std::nullopt;
    BAHAMUT_REQUIRE(resyncBytes.has_value(), "group-free resync move stream should build");
    BAHAMUT_REQUIRE(runtime.ProcessClientPacketStream(*resyncBytes).Succeeded(), "group-free resync move should process");
    const bahamut::map::MapRuntimeResult firstResync  = runtime.ProcessDrainPendingSends(0x100);
    const bahamut::map::MapRuntimeResult secondResync = runtime.ProcessDrainPendingSends(0x200);
    BAHAMUT_REQUIRE(!ContainsOpcodeFromSource(firstResync.clientSends, bahamut::protocol::MapServerOpcode::AddActor, 0x200), "group-free resync must not spawn the other instance's player");
    BAHAMUT_REQUIRE(!ContainsOpcodeFromSource(secondResync.clientSends, bahamut::protocol::MapServerOpcode::AddActor, 0x100), "group-free resync must not spawn into the other instance");

    bahamut::map::EventRuntimeResult emote =
        runtime.DoActorEmote(0x100, 0x100, 0, 0x01, 10100);
    BAHAMUT_REQUIRE(emote.Succeeded(), "content emote should succeed for the emoter");

    std::vector<bahamut::protocol::SubPacket> crossInstanceSends =
        runtime.DrainPendingSessionSends(0x200);
    BAHAMUT_REQUIRE(crossInstanceSends.empty(), "an emote inside one instance must not reach the other instance");
}

// Zone and roster of the Limsa starter content, the spawn point table's
// SimpleContent30002 rows.
static constexpr std::uint32_t kInstancedContentZoneId = 193;

static constexpr std::uint32_t kInstancedContentAllyId = 193003;

static constexpr std::uint32_t kInstancedContentMob1Id = 193000;

static constexpr std::uint32_t kInstancedContentMob2Id = 193001;

static bahamut::map::MapLuaRuntimeAction MakeInstancedBattleNpcSpawn(
    const bahamut::map::MapContentAreaState& contentArea,
    std::uint32_t                            battleNpcId,
    std::uint32_t                            instanceSlot)
{
    bahamut::map::MapLuaRuntimeAction               action;
    const bahamut::map::MapContentBattleSpawnPoint* spawnPoint =
        ProductionMobSpawnPoints().FindByBattleNpcId(battleNpcId);
    if (spawnPoint == nullptr)
    {
        return action;
    }

    action.kind             = bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnBattleNpc;
    action.contentAreaId    = contentArea.contentAreaId;
    action.hasContentAreaId = true;
    action.battleNpcId      = spawnPoint->battleNpcId;
    action.battleNpcPoolId  = spawnPoint->battleNpcPoolId;
    action.actorId          = bahamut::map::MakeContentBattleNpcActorId(
        spawnPoint->zoneId, instanceSlot, spawnPoint->battleNpcId);
    action.contentActorClassId  = spawnPoint->actorClassId;
    action.contentActorUniqueId = std::string(spawnPoint->uniqueId);
    action.contentActorPosition = spawnPoint->position;
    return action;
}

// Runs the content create in the zone the spawn point table names, so onCreate
// spawns clear the validator. `slotSource` picks which slot each spawn claims.
static void ConfigureInstancedContentSpawnsOnLogin(
    FakeMapLuaRuntime&                                                     luaRuntime,
    std::function<std::uint32_t(const bahamut::map::MapContentAreaState&)> slotSource)
{
    ConfigureContentCreateOnLogin(luaRuntime);
    luaRuntime.runtimeActions[0].destinationZoneId = kInstancedContentZoneId;
    luaRuntime.contentHookExecuted                 = true;
    luaRuntime.contentHookScriptPath               = "instances/quests/Rhotano_Sea/Shapeless_Melody";
    luaRuntime.contentRuntimeActionsFactory =
        [slotSource = std::move(slotSource)](
            const bahamut::map::MapSession& session,
            std::uint32_t                   contentAreaId,
            std::string_view                functionName)
    {
        std::vector<bahamut::map::MapLuaRuntimeAction> actions;
        if (functionName != "onCreate")
        {
            return actions;
        }
        const auto contentArea = std::find_if(
            session.contentAreas.begin(),
            session.contentAreas.end(),
            [contentAreaId](const bahamut::map::MapContentAreaState& area)
            {
                return area.contentAreaId == contentAreaId;
            });
        if (contentArea == session.contentAreas.end())
        {
            return actions;
        }
        const std::uint32_t slot = slotSource(*contentArea);
        for (const std::uint32_t battleNpcId : { kInstancedContentAllyId,
                                                 kInstancedContentMob1Id,
                                                 kInstancedContentMob2Id })
        {
            actions.push_back(
                MakeInstancedBattleNpcSpawn(*contentArea, battleNpcId, slot));
        }

        bahamut::map::MapLuaRuntimeAction engage;
        engage.kind =
            bahamut::map::MapLuaRuntimeActionKind::ContentAreaEngageBattleNpc;
        engage.battleNpcId       = kInstancedContentMob1Id;
        engage.targetBattleNpcId = kInstancedContentAllyId;
        actions.push_back(engage);
        return actions;
    };
}

static std::vector<std::uint32_t> ContentAreaActorIds(
    const bahamut::map::MapContentAreaState& contentArea)
{
    std::vector<std::uint32_t> ids;
    ids.reserve(contentArea.spawnedActors.size());
    for (const bahamut::map::MapContentActorState& actor : contentArea.spawnedActors)
    {
        ids.push_back(actor.actorId);
    }
    std::sort(ids.begin(), ids.end());
    return ids;
}

TEST_CASE("Content instance spawns use disjoint actor ids", "[map][map-runtime-content]")
{
    // Keep this projection test independent of process-global multipliers.

    bahamut::map::SetActiveMapSettings(bahamut::map::MapSettings{});

    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(
        bahamut::test::TestChar::Create(MakeCharacter()));
    bahamut::map::ZoneRegistry zoneRegistry =
        MakeZoneRegistry({ 23001, kInstancedContentZoneId });
    FakeMapLuaRuntime luaRuntime;
    ConfigureInstancedContentSpawnsOnLogin(
        luaRuntime,
        [](const bahamut::map::MapContentAreaState& area)
        {
            return area.instanceSlot;
        });
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    PrimeTwoSessionsInSameNamedContent(characterFixtures, runtime);

    const bahamut::map::MapSession* first  = runtime.Sessions().GetSession(0x100);
    const bahamut::map::MapSession* second = runtime.Sessions().GetSession(0x200);
    BAHAMUT_REQUIRE((first != nullptr && second != nullptr && first->contentAreas.size() == 1 && second->contentAreas.size() == 1), "both sessions should hold one spawned content area");

    const bahamut::map::MapContentAreaState& firstArea  = first->contentAreas[0];
    const bahamut::map::MapContentAreaState& secondArea = second->contentAreas[0];
    const std::vector<std::uint32_t>         firstIds   = ContentAreaActorIds(firstArea);
    const std::vector<std::uint32_t>         secondIds  = ContentAreaActorIds(secondArea);
    std::vector<std::uint32_t>               shared;
    std::set_intersection(
        firstIds.begin(),
        firstIds.end(),
        secondIds.begin(),
        secondIds.end(),
        std::back_inserter(shared));

    const auto contentActorId =
        [](std::uint32_t slot, std::uint32_t battleNpcId)
    {
        return bahamut::map::MakeContentBattleNpcActorId(
            kInstancedContentZoneId, slot, battleNpcId);
    };
    const bahamut::map::MobState* firstAlly = runtime.Mobs().Get(
        contentActorId(firstArea.instanceSlot, kInstancedContentAllyId));
    const bahamut::map::MobState* secondAlly = runtime.Mobs().Get(
        contentActorId(secondArea.instanceSlot, kInstancedContentAllyId));
    const bahamut::map::MobState* firstMob = runtime.Mobs().Get(
        contentActorId(firstArea.instanceSlot, kInstancedContentMob1Id));
    const bahamut::map::MobState* secondMob = runtime.Mobs().Get(
        contentActorId(secondArea.instanceSlot, kInstancedContentMob1Id));

    BAHAMUT_REQUIRE((firstIds.size() == 3 && secondIds.size() == 3), "each instance should spawn its own three battle NPCs");
    BAHAMUT_REQUIRE(firstArea.instanceSlot != secondArea.instanceSlot, "same-zone content instances should hold distinct slots");
    BAHAMUT_REQUIRE(shared.empty(), "two instances of one content must not share any spawned actor id");
    BAHAMUT_REQUIRE((firstAlly != nullptr && firstAlly->owningSessionId == 0x100 && firstAlly->owningContentAreaId == firstArea.contentAreaId), "the first instance's mob rows should name their owner");
    BAHAMUT_REQUIRE((secondAlly != nullptr && secondAlly->owningSessionId == 0x200 && secondAlly->owningContentAreaId == secondArea.contentAreaId), "the second instance's mob rows should name their owner");
    BAHAMUT_REQUIRE((firstAlly != nullptr && firstAlly->hp == 600 && firstAlly->hpMax == 600 && firstAlly->mp == 110 && firstAlly->mpMax == 110 && firstAlly->level == 1 && firstAlly->strength == 10 && firstAlly->vitality == 10 && firstAlly->dexterity == 10 && firstAlly->intelligence == 10 && firstAlly->mind == 10 && firstAlly->piety == 10), "content battle NPCs should receive group resources and level-scaled attributes");
    BAHAMUT_REQUIRE((firstMob != nullptr && firstMob->hp == 67 && firstMob->hpMax == 67 && firstMob->mp == 110 && firstMob->mpMax == 110 && firstMob->level == 1), "content hostile mobs without group HP should take the level-curve HP and MP");
    BAHAMUT_REQUIRE((firstMob != nullptr && firstMob->enmity.Size() == 1 && firstMob->enmity.TopTarget() == contentActorId(firstArea.instanceSlot, kInstancedContentAllyId)), "engage by battle NPC id should enmity the caller's own ally");
    BAHAMUT_REQUIRE((secondMob != nullptr && secondMob->enmity.Size() == 1 && secondMob->enmity.TopTarget() == contentActorId(secondArea.instanceSlot, kInstancedContentAllyId)), "each instance's engage should stay inside its own roster");
}

TEST_CASE("Content pool overrides and level reach spawn", "[map][map-runtime-content]")
{
    const auto                                            catalog = ProductionMobSpawnPoints();
    std::vector<bahamut::map::MapContentBattleSpawnPoint> spawnPoints(
        catalog.SpawnPoints().begin(), catalog.SpawnPoints().end());
    const auto target = std::find_if(
        spawnPoints.begin(), spawnPoints.end(), [](const bahamut::map::MapContentBattleSpawnPoint& spawnPoint)
        {
            return spawnPoint.battleNpcId == kInstancedContentMob1Id;
        });
    BAHAMUT_REQUIRE(target != spawnPoints.end(), "content pool override test should resolve a spawn point");
    target->poolOverrides.hp       = 137U;
    target->poolOverrides.mp       = 19U;
    target->poolOverrides.strength = 23U;
    target->poolOverrides.vitality = 11U;
    target->poolOverrides.piety    = 13U;
    target->level                  = 5U;
    target->maxLevel               = 7U;

    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(
        bahamut::test::TestChar::Create(MakeCharacter()));
    bahamut::map::ZoneRegistry zoneRegistry =
        MakeZoneRegistry({ 23001, kInstancedContentZoneId });
    FakeMapLuaRuntime luaRuntime;
    ConfigureInstancedContentSpawnsOnLogin(
        luaRuntime,
        [](const bahamut::map::MapContentAreaState& area)
        {
            return area.instanceSlot;
        });
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(bahamut::map::MobSpawnPoints(std::move(spawnPoints)));
    PrimeTwoSessionsInSameNamedContent(characterFixtures, runtime);

    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->contentAreas.size() == 1U), "content pool override test should create an area");
    const auto&         area    = session->contentAreas.front();
    const std::uint32_t actorId = bahamut::map::MakeContentBattleNpcActorId(
        kInstancedContentZoneId, area.instanceSlot, kInstancedContentMob1Id);
    const bahamut::map::MobState* mob   = runtime.Mobs().Get(actorId);
    const auto                    actor = std::find_if(
        area.spawnedActors.begin(), area.spawnedActors.end(), [actorId](const bahamut::map::MapContentActorState& candidate)
        {
            return candidate.actorId == actorId;
        });
    BAHAMUT_REQUIRE((mob != nullptr && actor != area.spawnedActors.end()), "content pool override mob should spawn");
    BAHAMUT_REQUIRE((mob->hpMax == 137U && mob->mpMax == 19U && mob->strength == 23U && mob->vitality == 11U && mob->piety == 13U), "normal pool overrides should supply base resources and raw attributes");
    BAHAMUT_REQUIRE((mob->level >= 5U && mob->level <= 7U && actor->level == mob->level), "content spawn should retain the rolled level");
}

TEST_CASE("Content battle complete resolves to the owning instance", "[map][map-runtime-content]")
{
    const auto                                            catalog = ProductionMobSpawnPoints();
    std::vector<bahamut::map::MapContentBattleSpawnPoint> spawnPoints(
        catalog.SpawnPoints().begin(), catalog.SpawnPoints().end());
    for (auto& spawnPoint : spawnPoints)
    {
        if (spawnPoint.battleNpcId == kInstancedContentMob2Id)
        {
            spawnPoint.isHostile  = false;
            spawnPoint.allegiance = bahamut::map::kEnemyTargetingAllegiance;
        }
    }
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(
        bahamut::test::TestChar::Create(MakeCharacter()));
    bahamut::map::ZoneRegistry zoneRegistry =
        MakeZoneRegistry({ 23001, kInstancedContentZoneId });
    FakeMapLuaRuntime luaRuntime;
    ConfigureInstancedContentSpawnsOnLogin(
        luaRuntime,
        [](const bahamut::map::MapContentAreaState& area)
        {
            return area.instanceSlot;
        });
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(bahamut::map::MobSpawnPoints(std::move(spawnPoints)));

    PrimeTwoSessionsInSameNamedContent(characterFixtures, runtime);

    bahamut::map::MapSession* first  = runtime.Sessions().GetSession(0x100);
    bahamut::map::MapSession* second = runtime.Sessions().GetSession(0x200);
    BAHAMUT_REQUIRE((first != nullptr && second != nullptr && first->contentAreas.size() == 1 && second->contentAreas.size() == 1), "both sessions should hold one spawned content area");

    const std::uint32_t firstSlot  = first->contentAreas[0].instanceSlot;
    const std::uint32_t secondSlot = second->contentAreas[0].instanceSlot;
    const auto          mobActorId = [](std::uint32_t slot, std::uint32_t battleNpcId)
    {
        return bahamut::map::MakeContentBattleNpcActorId(
            kInstancedContentZoneId, slot, battleNpcId);
    };

    // With colliding slots the foreign-kill assertions below would be vacuous.
    BAHAMUT_REQUIRE(firstSlot != secondSlot, "kill attribution needs the two instances on distinct slots");

    // Both owners park on the same signal so the resume is attributable.
    first->backgroundCoroutineWait = bahamut::map::MapEventCoroutineWait{
        0xB01, 0x100, 0x100, 2, "duty", bahamut::map::MapCoroutineWaitKind::Signal, "battleComplete"
    };
    second->backgroundCoroutineWait = bahamut::map::MapEventCoroutineWait{
        0xB02, 0x200, 0x200, 2, "duty", bahamut::map::MapCoroutineWaitKind::Signal, "battleComplete"
    };
    bahamut::map::MapLuaRuntimeStatus resumeStatus;
    resumeStatus.executed = true;
    luaRuntime.eventResumeStatuses.push_back(resumeStatus);
    luaRuntime.eventResumeStatuses.push_back(resumeStatus);

    static_cast<void>(runtime.DamageMob(
        mobActorId(firstSlot, kInstancedContentMob1Id), 0x100, 1000));
    const bool firstKillResumed = !luaRuntime.eventResumeCalls.empty();

    static_cast<void>(runtime.DamageMob(
        mobActorId(firstSlot, kInstancedContentMob2Id), 0x100, 1000));

    first  = runtime.Sessions().GetSession(0x100);
    second = runtime.Sessions().GetSession(0x200);
    BAHAMUT_REQUIRE((first != nullptr && second != nullptr && first->contentAreas.size() == 1 && second->contentAreas.size() == 1), "both content areas should survive the kills");

    const auto defeatedCount = [](const bahamut::map::MapContentAreaState& area)
    {
        return std::count_if(
            area.spawnedActors.begin(),
            area.spawnedActors.end(),
            [](const bahamut::map::MapContentActorState& actor)
            {
                return actor.isDefeated;
            });
    };

    BAHAMUT_REQUIRE(!firstKillResumed, "a standing passive enemy should hold the owner's battleComplete gate");
    BAHAMUT_REQUIRE(defeatedCount(first->contentAreas[0]) == 2, "the killer's own roster should mark both defeated hostiles");
    BAHAMUT_REQUIRE(defeatedCount(second->contentAreas[0]) == 0, "another instance's roster must not be marked by a foreign kill");
    BAHAMUT_REQUIRE(luaRuntime.eventResumeCalls.size() == 1, "clearing one instance's hostiles should resume exactly one owner");
    BAHAMUT_REQUIRE((luaRuntime.eventResumeCalls[0].sessionId == 0x100 && luaRuntime.eventResumeCalls[0].coroutineId == 0xB01), "battleComplete should resume the owning session, not a first match");
    BAHAMUT_REQUIRE(second->backgroundCoroutineWait.has_value(), "the other instance's owner should stay parked");
}

TEST_CASE("Content spawn validator rejects cross-instance actor ids", "[map][map-runtime-content]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(
        bahamut::test::TestChar::Create(MakeCharacter()));
    bahamut::map::ZoneRegistry zoneRegistry =
        MakeZoneRegistry({ 23001, kInstancedContentZoneId });
    FakeMapLuaRuntime luaRuntime;
    // Every spawn claims slot 0, so the first instance validates and the
    // second one carries an id belonging to the first.
    ConfigureInstancedContentSpawnsOnLogin(
        luaRuntime,
        [](const bahamut::map::MapContentAreaState&)
        {
            return 0U;
        });
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "cross-instance validator login stream should build");
    BAHAMUT_REQUIRE(RunControlThenClientStream(runtime, runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }), *bytes).Succeeded(), "the slot-owning session should log in");

    // The second login's content create is expected to fail, so its result is
    // not asserted here; the assertions below read the resulting state.
    bahamut::map::CharacterCore peer = characterFixtures.front().Character();
    peer.id                          = 0x200;
    characterFixtures.push_back(
        bahamut::test::TestChar::Create(std::move(peer)));
    std::optional<bahamut::protocol::SubPacket> peerLogin = BuildLanguageCodePacket(0x200, 1);
    std::optional<std::vector<std::uint8_t>>    peerBytes =
        peerLogin.has_value() ? MakeStream({ *peerLogin }) : std::nullopt;
    BAHAMUT_REQUIRE(peerBytes.has_value(), "cross-instance peer login stream should build");
    static_cast<void>(RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x200, true }),
        *peerBytes));

    const bahamut::map::MapSession* first  = runtime.Sessions().GetSession(0x100);
    const bahamut::map::MapSession* second = runtime.Sessions().GetSession(0x200);
    BAHAMUT_REQUIRE((first != nullptr && second != nullptr), "both cross-instance validator sessions should exist");

    const bahamut::map::MobState* ally = runtime.Mobs().Get(
        bahamut::map::MakeContentBattleNpcActorId(
            kInstancedContentZoneId, 0, kInstancedContentAllyId));

    BAHAMUT_REQUIRE((first->contentAreas.size() == 1 && first->contentAreas[0].instanceSlot == 0 && first->contentAreas[0].spawnedActors.size() == 3), "the validator should accept spawns carrying the area's own slot");
    BAHAMUT_REQUIRE(second->contentAreas.empty(), "a spawn carrying another instance's slot should fail the create");
    BAHAMUT_REQUIRE((ally != nullptr && ally->owningSessionId == 0x100), "the rejected spawn must not take over the owning instance's row");
}

// A placement that names its member owns that member's slotted id, and the
// spawn id's own zone-local part no longer validates.
TEST_CASE("Content spawn member overrides the battle NPC slot", "[map][map-runtime-content]")
{
    constexpr std::uint32_t                         kMember = 7;
    const bahamut::map::MapContentBattleSpawnPoint* production =
        ProductionMobSpawnPoints().FindByBattleNpcId(kInstancedContentMob1Id);
    BAHAMUT_REQUIRE(production != nullptr, "member override test should resolve the Limsa starter mob");
    bahamut::map::MapContentBattleSpawnPoint spawnPoint = *production;
    spawnPoint.memberNumber                             = kMember;

    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(
        bahamut::test::TestChar::Create(MakeCharacter()));
    bahamut::map::ZoneRegistry zoneRegistry =
        MakeZoneRegistry({ 23001, kInstancedContentZoneId });
    FakeMapLuaRuntime luaRuntime;
    ConfigureInstancedContentSpawnsOnLogin(
        luaRuntime,
        [](const bahamut::map::MapContentAreaState& area)
        {
            return area.instanceSlot;
        });
    // The area opens empty: the two spawns below are the test.
    luaRuntime.contentRuntimeActionsFactory = nullptr;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(bahamut::map::MobSpawnPoints({ spawnPoint }));

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "member override login stream should build");
    BAHAMUT_REQUIRE(RunControlThenClientStream(runtime, runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }), *bytes).Succeeded(), "member override session should log into its content area");

    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->contentAreas.size() == 1U), "member override session should hold one content area");
    const bahamut::map::MapContentAreaState& area = session->contentAreas.front();
    const std::uint32_t                      memberActorId =
        bahamut::map::MakeContentBattleNpcActorId(kInstancedContentZoneId, area.instanceSlot, kMember);
    const std::uint32_t spawnIdActorId = bahamut::map::MakeContentBattleNpcActorId(
        kInstancedContentZoneId, area.instanceSlot, kInstancedContentMob1Id);

    const auto runSpawn = [&runtime, &luaRuntime, &area](std::uint32_t actorId)
    {
        bahamut::map::MapLuaRuntimeAction spawn =
            MakeInstancedBattleNpcSpawn(area, kInstancedContentMob1Id, area.instanceSlot);
        spawn.actorId                  = actorId;
        luaRuntime.eventRuntimeActions = { spawn };
        const std::optional<bahamut::protocol::SubPacket> eventStart =
            BuildEventStartPacket(0x100, 0x200, kEventOwnerActorId, 0x400, 0x500, 2, "talkDefault", { 0x0F });
        return eventStart.has_value() && ProcessClientPacket(runtime, *eventStart).Succeeded();
    };

    const bool                    memberApplied  = runSpawn(memberActorId);
    const bool                    spawnIdApplied = runSpawn(spawnIdActorId);
    const bahamut::map::MobState* memberMob      = runtime.Mobs().Get(memberActorId);
    BAHAMUT_REQUIRE(memberActorId != spawnIdActorId, "member 7 and the spawn id's member 0 should name different actors");
    BAHAMUT_REQUIRE((memberApplied && memberMob != nullptr && memberMob->owningSessionId == 0x100), "the spawn carrying the placement's member should apply and own its mob row");
    BAHAMUT_REQUIRE((!spawnIdApplied && runtime.Mobs().Get(spawnIdActorId) == nullptr), "the spawn carrying the spawn id's own member should fail the validator");
}

// setMobMod takes NO_AUTO_ATTACK beside NO_EXP on a mob the caller's own area
// holds, writes only the swing hold, and still refuses any other modifier.
TEST_CASE("Content actor set mob mod holds auto-attack", "[map][map-runtime-content]")
{
    PrimedMapRuntime<FakeMapLuaRuntime> primed(MakeCharacter());
    auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "setMobMod session should resolve");
    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = 0;
    contentArea.ownerSessionId  = 0x100;
    contentArea.starterActorId  = session->character->id;
    contentArea.parentZoneId    = session->zoneId;
    contentArea.areaName        = "SimpleContentMan40602";
    contentArea.directorActorId = bahamut::map::MakeDirectorActorId(session->zoneId, 0);
    session->contentAreas.push_back(std::move(contentArea));

    static constexpr std::uint32_t kMobActorId = 0x700;
    bahamut::map::MobState&        owned       = runtime.Mobs().GetOrCreate(kMobActorId);
    owned.actorId                              = kMobActorId;
    owned.zoneId                               = session->zoneId;
    owned.owningSessionId                      = 0x100;
    owned.owningContentAreaId                  = 0;

    const auto runSetMobMod = [&runtime, &luaRuntime](std::uint32_t modifierId, std::int32_t value)
    {
        bahamut::map::MapLuaRuntimeAction setMobMod;
        setMobMod.kind                 = bahamut::map::MapLuaRuntimeActionKind::ContentActorSetMobMod;
        setMobMod.actorId              = kMobActorId;
        setMobMod.modifierId           = modifierId;
        setMobMod.modifierValue        = value;
        luaRuntime.eventRuntimeActions = { setMobMod };
        const std::optional<bahamut::protocol::SubPacket> eventStart =
            BuildEventStartPacket(0x100, 0x200, kEventOwnerActorId, 0x400, 0x500, 2, "talkDefault", { 0x0F });
        return eventStart.has_value() && ProcessClientPacket(runtime, *eventStart).Succeeded();
    };

    const bool                    held           = runSetMobMod(bahamut::kNoAutoAttackMobModifierId, 1);
    const bahamut::map::MobState* afterHold      = runtime.Mobs().Get(kMobActorId);
    const bool                    holdWritten    = afterHold != nullptr && afterHold->noAutoAttack && !afterHold->noExperience;
    const bool                    released       = runSetMobMod(bahamut::kNoAutoAttackMobModifierId, 0);
    const bahamut::map::MobState* afterRelease   = runtime.Mobs().Get(kMobActorId);
    const bool                    releaseWritten = afterRelease != nullptr && !afterRelease->noAutoAttack;
    const bool                    refused        = !runSetMobMod(17U, 1);

    BAHAMUT_REQUIRE((held && holdWritten), "modifier 27 should hold the owned mob's swing and leave its EXP policy alone");
    BAHAMUT_REQUIRE((released && releaseWritten), "modifier 27 at zero should release the hold");
    BAHAMUT_REQUIRE(refused, "a modifier setMobMod does not carry should still fail the action");
}

// Spawns each instance's roster on create and steers that instance's own ally
// on update, so one tick's output names actor ids of exactly one instance.
static void ConfigureInstancedContentTickOnLogin(FakeMapLuaRuntime& luaRuntime)
{
    ConfigureContentCreateOnLogin(luaRuntime);
    luaRuntime.runtimeActions[0].destinationZoneId = kInstancedContentZoneId;
    luaRuntime.contentHookExecuted                 = true;
    luaRuntime.contentHookScriptPath               = "instances/quests/Rhotano_Sea/Shapeless_Melody";
    luaRuntime.contentRuntimeActionsFactory =
        [](const bahamut::map::MapSession& session,
           std::uint32_t                   contentAreaId,
           std::string_view                functionName)
    {
        std::vector<bahamut::map::MapLuaRuntimeAction> actions;
        const auto                                     contentArea = std::find_if(
            session.contentAreas.begin(),
            session.contentAreas.end(),
            [contentAreaId](const bahamut::map::MapContentAreaState& area)
            {
                return area.contentAreaId == contentAreaId;
            });
        if (contentArea == session.contentAreas.end())
        {
            return actions;
        }

        if (functionName == "onCreate")
        {
            for (const std::uint32_t battleNpcId : { kInstancedContentAllyId,
                                                     kInstancedContentMob1Id,
                                                     kInstancedContentMob2Id })
            {
                actions.push_back(MakeInstancedBattleNpcSpawn(
                    *contentArea, battleNpcId, contentArea->instanceSlot));
            }
            return actions;
        }

        if (functionName == "onUpdate")
        {
            bahamut::map::MapLuaRuntimeAction moveTo;
            moveTo.kind =
                bahamut::map::MapLuaRuntimeActionKind::ContentActorMoveTo;
            moveTo.actorId = bahamut::map::MakeContentBattleNpcActorId(
                kInstancedContentZoneId,
                contentArea->instanceSlot,
                kInstancedContentAllyId);
            moveTo.destinationPosition =
                bahamut::map::CharacterPosition{ 1.000, 0.000, 2.000, 0.000 };
            moveTo.actorState = 2;
            actions.push_back(moveTo);
        }

        return actions;
    };
}

// Replaces one session's onUpdate with the escort fail beat: a game message
// followed by a warp back to public, both inside the one hook call.
static void ConfigureContentFailBeatOnUpdate(
    FakeMapLuaRuntime& luaRuntime,
    std::uint32_t      failingSessionId)
{
    ConfigureInstancedContentTickOnLogin(luaRuntime);
    auto baseFactory = luaRuntime.contentRuntimeActionsFactory;
    luaRuntime.contentRuntimeActionsFactory =
        [baseFactory, failingSessionId](
            const bahamut::map::MapSession& session,
            std::uint32_t                   contentAreaId,
            std::string_view                functionName)
    {
        if (functionName != "onUpdate" || session.sessionId != failingSessionId)
        {
            return baseFactory(session, contentAreaId, functionName);
        }

        bahamut::map::MapLuaRuntimeAction message;
        message.kind             = bahamut::map::MapLuaRuntimeActionKind::SendGameMessage;
        message.textOwnerActorId = bahamut::map::kWorldMasterActorId;
        message.textId           = 50014;
        message.log              = bahamut::protocol::map::kMessageTypeSystem;
        message.luaParams        = { LuaBoolean(false) };

        bahamut::map::MapLuaRuntimeAction warpPublic;
        warpPublic.kind              = bahamut::map::MapLuaRuntimeActionKind::WorldManagerDoZoneChange;
        warpPublic.destinationZoneId = kInstancedContentZoneId;
        warpPublic.destinationPosition =
            bahamut::map::CharacterPosition{ 0.000, 0.000, 0.000, 0.000 };
        warpPublic.spawnType                  = 16;
        warpPublic.destinationPrivateArea     = std::nullopt;
        warpPublic.destinationPrivateAreaType = 0;

        return std::vector<bahamut::map::MapLuaRuntimeAction>{ message, warpPublic };
    };
}

// Finishes the client-side load, which both releases the content tick gate and
// makes the session eligible for broadcast traffic.
static bool CompleteZoneIn(bahamut::map::MapRuntime& runtime, std::uint32_t sessionId)
{
    const std::optional<bahamut::protocol::SubPacket> packet =
        BuildZoneInCompletePacket(sessionId, 1);
    const std::optional<std::vector<std::uint8_t>> bytes =
        packet.has_value() ? MakeStream({ *packet }) : std::nullopt;
    return bytes.has_value() && runtime.ProcessClientPacketStream(*bytes).Succeeded();
}

// Logs in a session that creates no content, in the instances' parent zone.
static void PrimePublicBystander(
    std::vector<bahamut::test::TestChar>& characterFixtures,
    FakeMapLuaRuntime&                    luaRuntime,
    bahamut::map::MapRuntime&             runtime,
    std::uint32_t                         sessionId)
{
    bahamut::map::CharacterCore bystander = MakeCharacter(kInstancedContentZoneId);
    bystander.id                          = sessionId;
    characterFixtures.push_back(
        bahamut::test::TestChar::Create(std::move(bystander)));
    luaRuntime.runtimeActions.clear();
    PrimeSecondSession(characterFixtures, runtime, sessionId);
}

static std::uint32_t InstanceAllyActorId(const bahamut::map::MapSession& session)
{
    if (session.contentAreas.empty())
    {
        return 0;
    }
    return bahamut::map::MakeContentBattleNpcActorId(
        kInstancedContentZoneId,
        session.contentAreas[0].instanceSlot,
        kInstancedContentAllyId);
}

static bool ContainsMoveFor(
    const std::vector<bahamut::protocol::SubPacket>& sends,
    std::uint32_t                                    actorId)
{
    return ContainsOpcodeFromSource(
        sends, bahamut::protocol::MapServerOpcode::MoveActorToPosition, actorId);
}

TEST_CASE("World manager actor fanout does not cross-deliver between content instances", "[map][map-runtime-content]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(
        bahamut::test::TestChar::Create(MakeCharacter()));
    bahamut::map::ZoneRegistry zoneRegistry =
        MakeZoneRegistry({ 23001, kInstancedContentZoneId });
    FakeMapLuaRuntime luaRuntime;
    ConfigureContentCreateOnLogin(luaRuntime);
    luaRuntime.contentHookExecuted   = true;
    luaRuntime.contentHookScriptPath = "instances/quests/Rhotano_Sea/Shapeless_Melody";

    bool despawnPhase = false;
    luaRuntime.contentRuntimeActionsFactory =
        [&despawnPhase](const bahamut::map::MapSession& session,
                        std::uint32_t,
                        std::string_view functionName)
    {
        std::vector<bahamut::map::MapLuaRuntimeAction> actions;
        if (functionName != "onUpdate")
        {
            return actions;
        }

        if (!despawnPhase)
        {
            bahamut::map::MapLuaRuntimeAction spawn;
            spawn.kind =
                bahamut::map::MapLuaRuntimeActionKind::WorldManagerSpawnActor;
            spawn.contentActorClassId  = 2290001;
            spawn.contentActorPosition = session.character.has_value()
                                             ? session.character->position
                                             : bahamut::map::CharacterPosition{};
            actions.push_back(spawn);
        }
        else if (!session.streamedActorIds.empty())
        {
            bahamut::map::MapLuaRuntimeAction despawn;
            despawn.kind =
                bahamut::map::MapLuaRuntimeActionKind::WorldManagerDespawnActor;
            despawn.actorId = session.streamedActorIds.back();
            actions.push_back(despawn);
        }

        return actions;
    };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    {
        INFO("WorldManager fan-out setup should create two content instances");
        PrimeTwoSessionsInSameNamedContent(characterFixtures, runtime);
    }
    BAHAMUT_REQUIRE((CompleteZoneIn(runtime, 0x100) && CompleteZoneIn(runtime, 0x200)), "WorldManager fan-out sessions should finish zoning in");

    bahamut::map::MapSession* firstSession  = runtime.Sessions().GetSession(0x100);
    bahamut::map::MapSession* secondSession = runtime.Sessions().GetSession(0x200);
    BAHAMUT_REQUIRE((firstSession != nullptr && secondSession != nullptr), "WorldManager fan-out sessions should remain available");

    // Keep the regression on the instance stamp rather than the session-mixed
    // content group id.
    firstSession->currentContentGroupId  = 0;
    secondSession->currentContentGroupId = 0;
    static_cast<void>(runtime.DrainPendingSessionSends(0x100));
    static_cast<void>(runtime.DrainPendingSessionSends(0x200));

    runtime.TickContentUpdate(12345);
    const std::vector<bahamut::protocol::SubPacket> firstSpawnSends =
        runtime.DrainPendingSessionSends(0x100);
    const std::vector<bahamut::protocol::SubPacket> secondSpawnSends =
        runtime.DrainPendingSessionSends(0x200);

    const auto addActorSources =
        [](const std::vector<bahamut::protocol::SubPacket>& sends)
    {
        std::vector<std::uint32_t> actorIds;
        for (const bahamut::protocol::SubPacket& packet : sends)
        {
            if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::AddActor) &&
                packet.header.sourceId != 0)
            {
                actorIds.push_back(packet.header.sourceId);
            }
        }
        return actorIds;
    };
    const std::vector<std::uint32_t> firstSpawnActorIds = addActorSources(firstSpawnSends);
    const std::vector<std::uint32_t> secondSpawnActorIds =
        addActorSources(secondSpawnSends);
    BAHAMUT_REQUIRE((!firstSpawnActorIds.empty() && !secondSpawnActorIds.empty()), "WorldManagerSpawnActor should deliver one spawn to each owner");
    BAHAMUT_REQUIRE(firstSpawnActorIds.front() != secondSpawnActorIds.back(), "WorldManagerSpawnActor should allocate distinct actor ids");
    BAHAMUT_REQUIRE(!ContainsOpcodeFromSource(firstSpawnSends, bahamut::protocol::MapServerOpcode::AddActor, secondSpawnActorIds.back()), "WorldManagerSpawnActor must not cross-deliver the second instance");
    BAHAMUT_REQUIRE(!ContainsOpcodeFromSource(secondSpawnSends, bahamut::protocol::MapServerOpcode::AddActor, firstSpawnActorIds.front()), "WorldManagerSpawnActor must not cross-deliver the first instance");

    const std::uint32_t firstActorId  = firstSpawnActorIds.front();
    const std::uint32_t secondActorId = secondSpawnActorIds.back();
    despawnPhase                      = true;
    runtime.TickContentUpdate(12345);
    const std::vector<bahamut::protocol::SubPacket> firstDespawnSends =
        runtime.DrainPendingSessionSends(0x100);
    const std::vector<bahamut::protocol::SubPacket> secondDespawnSends =
        runtime.DrainPendingSessionSends(0x200);

    BAHAMUT_REQUIRE(ContainsOpcodeFromSource(firstDespawnSends, bahamut::protocol::MapServerOpcode::RemoveActor, firstActorId), "WorldManagerDespawnActor should deliver the first instance removal");
    BAHAMUT_REQUIRE(ContainsOpcodeFromSource(secondDespawnSends, bahamut::protocol::MapServerOpcode::RemoveActor, secondActorId), "WorldManagerDespawnActor should deliver the second instance removal");
    BAHAMUT_REQUIRE(!ContainsOpcodeFromSource(firstDespawnSends, bahamut::protocol::MapServerOpcode::RemoveActor, secondActorId), "WorldManagerDespawnActor must not cross-deliver the second removal");
    BAHAMUT_REQUIRE(!ContainsOpcodeFromSource(secondDespawnSends, bahamut::protocol::MapServerOpcode::RemoveActor, firstActorId), "WorldManagerDespawnActor must not cross-deliver the first removal");
}

TEST_CASE("Content tick reaches only its own instance", "[map][map-runtime-content]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(
        bahamut::test::TestChar::Create(MakeCharacter()));
    bahamut::map::ZoneRegistry zoneRegistry =
        MakeZoneRegistry({ 23001, kInstancedContentZoneId });
    FakeMapLuaRuntime luaRuntime;
    ConfigureInstancedContentTickOnLogin(luaRuntime);
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    PrimeTwoSessionsInSameNamedContent(characterFixtures, runtime);
    BAHAMUT_REQUIRE((CompleteZoneIn(runtime, 0x100) && CompleteZoneIn(runtime, 0x200)), "both instance owners should finish zoning in");

    const bahamut::map::MapSession* first  = runtime.Sessions().GetSession(0x100);
    const bahamut::map::MapSession* second = runtime.Sessions().GetSession(0x200);
    BAHAMUT_REQUIRE((first != nullptr && second != nullptr && first->contentAreas.size() == 1 && second->contentAreas.size() == 1), "both sessions should hold one spawned content area");
    const std::uint32_t firstAlly  = InstanceAllyActorId(*first);
    const std::uint32_t secondAlly = InstanceAllyActorId(*second);
    BAHAMUT_REQUIRE((firstAlly != 0 && secondAlly != 0 && firstAlly != secondAlly), "the two instances should steer distinct ally actor ids");

    // Zero both group ids so the split below proves the instance stamp alone,
    // not the session-mixed content group id.
    bahamut::map::MapSession* firstSession  = runtime.Sessions().GetSession(0x100);
    bahamut::map::MapSession* secondSession = runtime.Sessions().GetSession(0x200);
    BAHAMUT_REQUIRE((firstSession != nullptr && secondSession != nullptr), "both content sessions should exist before the tick");
    firstSession->currentContentGroupId  = 0;
    secondSession->currentContentGroupId = 0;

    static_cast<void>(runtime.DrainPendingSessionSends(0x100));
    static_cast<void>(runtime.DrainPendingSessionSends(0x200));

    runtime.TickContentUpdate(12345);

    const std::vector<bahamut::protocol::SubPacket> firstSends =
        runtime.DrainPendingSessionSends(0x100);
    const std::vector<bahamut::protocol::SubPacket> secondSends =
        runtime.DrainPendingSessionSends(0x200);

    BAHAMUT_REQUIRE(ContainsMoveFor(firstSends, firstAlly), "an instance owner should receive its own content tick output");
    BAHAMUT_REQUIRE(!ContainsMoveFor(firstSends, secondAlly), "an instance owner must not receive the other instance's tick output");
    BAHAMUT_REQUIRE(ContainsMoveFor(secondSends, secondAlly), "the second owner should receive its own content tick output");
    BAHAMUT_REQUIRE(!ContainsMoveFor(secondSends, firstAlly), "the second owner must not receive the first instance's tick output");
}

TEST_CASE("A public bystander skips content tick traffic", "[map][map-runtime-content]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(
        bahamut::test::TestChar::Create(MakeCharacter()));
    bahamut::map::ZoneRegistry zoneRegistry =
        MakeZoneRegistry({ 23001, kInstancedContentZoneId });
    FakeMapLuaRuntime luaRuntime;
    ConfigureInstancedContentTickOnLogin(luaRuntime);
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    constexpr std::uint32_t kBystander      = 0x300;
    constexpr std::uint32_t kAmbientActorId = 0x600;

    PrimeTwoSessionsInSameNamedContent(characterFixtures, runtime);
    BAHAMUT_REQUIRE((CompleteZoneIn(runtime, 0x100) && CompleteZoneIn(runtime, 0x200)), "both instance owners should finish zoning in");
    {
        INFO("the public bystander should log in");
        PrimePublicBystander(characterFixtures, luaRuntime, runtime, kBystander);
    }
    BAHAMUT_REQUIRE(CompleteZoneIn(runtime, kBystander), "the public bystander should finish zoning in");

    const bahamut::map::MapSession* first     = runtime.Sessions().GetSession(0x100);
    const bahamut::map::MapSession* second    = runtime.Sessions().GetSession(0x200);
    const bahamut::map::MapSession* bystander = runtime.Sessions().GetSession(kBystander);
    BAHAMUT_REQUIRE((first != nullptr && second != nullptr && bystander != nullptr && bystander->contentAreas.empty() && bystander->zoneId == kInstancedContentZoneId), "the bystander should stand in the instances' parent zone with no content");
    const std::uint32_t firstAlly  = InstanceAllyActorId(*first);
    const std::uint32_t secondAlly = InstanceAllyActorId(*second);

    static_cast<void>(runtime.DrainPendingSessionSends(0x100));
    static_cast<void>(runtime.DrainPendingSessionSends(0x200));
    static_cast<void>(runtime.DrainPendingSessionSends(kBystander));

    runtime.TickContentUpdate(12345);
    const std::vector<bahamut::protocol::SubPacket> bystanderContentSends =
        runtime.DrainPendingSessionSends(kBystander);

    // The shape TickWorld and an ambient mob tick use: public sender scope.
    const std::optional<bahamut::protocol::SubPacket> ambientMove =
        bahamut::protocol::map::BuildMoveActorToPositionPacket(
            kAmbientActorId, 3.0f, 0.0f, 4.0f, 0.0f, 0);
    BAHAMUT_REQUIRE(ambientMove.has_value(), "the public ambient move should build");
    runtime.BroadcastToZone(
        kInstancedContentZoneId,
        { *ambientMove },
        0,
        std::nullopt,
        bahamut::map::PublicBroadcastScope());

    const std::vector<bahamut::protocol::SubPacket> bystanderPublicSends =
        runtime.DrainPendingSessionSends(kBystander);
    const std::vector<bahamut::protocol::SubPacket> firstPublicSends =
        runtime.DrainPendingSessionSends(0x100);

    BAHAMUT_REQUIRE((!ContainsMoveFor(bystanderContentSends, firstAlly) && !ContainsMoveFor(bystanderContentSends, secondAlly)), "a public bystander must receive neither instance's content tick output");
    BAHAMUT_REQUIRE(ContainsMoveFor(bystanderPublicSends, kAmbientActorId), "public zone traffic should still reach a public bystander");
    BAHAMUT_REQUIRE(!ContainsMoveFor(firstPublicSends, kAmbientActorId), "public zone traffic must not reach a session inside content");
}

TEST_CASE("A loading or repositioning session receives no broadcast", "[map][map-runtime-content]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(
        bahamut::test::TestChar::Create(MakeCharacter()));
    bahamut::map::ZoneRegistry zoneRegistry =
        MakeZoneRegistry({ 23001, kInstancedContentZoneId });
    FakeMapLuaRuntime luaRuntime;
    ConfigureInstancedContentTickOnLogin(luaRuntime);
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    constexpr std::uint32_t kLoading        = 0x300;
    constexpr std::uint32_t kAmbientActorId = 0x600;

    PrimeTwoSessionsInSameNamedContent(characterFixtures, runtime);
    BAHAMUT_REQUIRE((CompleteZoneIn(runtime, 0x100) && CompleteZoneIn(runtime, 0x200)), "both instance owners should finish zoning in");
    // Logs in but never acknowledges the load, so it stays mid-zone-in.
    {
        INFO("the loading session should log in");
        PrimePublicBystander(characterFixtures, luaRuntime, runtime, kLoading);
    }

    const bahamut::map::MapSession* loading = runtime.Sessions().GetSession(kLoading);
    BAHAMUT_REQUIRE((loading != nullptr && !loading->zoneInComplete && loading->zoneId == kInstancedContentZoneId), "the loading session should sit in the parent zone without zone-in complete");

    static_cast<void>(runtime.DrainPendingSessionSends(0x100));
    static_cast<void>(runtime.DrainPendingSessionSends(0x200));
    static_cast<void>(runtime.DrainPendingSessionSends(kLoading));

    const std::optional<bahamut::protocol::SubPacket> ambientMove =
        bahamut::protocol::map::BuildMoveActorToPositionPacket(
            kAmbientActorId, 3.0f, 0.0f, 4.0f, 0.0f, 0);
    BAHAMUT_REQUIRE(ambientMove.has_value(), "the public ambient move should build");

    runtime.TickContentUpdate(12345);
    runtime.BroadcastToZone(
        kInstancedContentZoneId,
        { *ambientMove },
        0,
        std::nullopt,
        bahamut::map::PublicBroadcastScope());
    const bool loadingStaysEmpty = !runtime.HasPendingSessionSends(kLoading);

    // Control: the same public send lands once the client reports the load done.
    BAHAMUT_REQUIRE(CompleteZoneIn(runtime, kLoading), "the loading session should finish zoning in");
    static_cast<void>(runtime.DrainPendingSessionSends(kLoading));
    runtime.BroadcastToZone(
        kInstancedContentZoneId,
        { *ambientMove },
        0,
        std::nullopt,
        bahamut::map::PublicBroadcastScope());
    const std::vector<bahamut::protocol::SubPacket> afterLoadSends =
        runtime.DrainPendingSessionSends(kLoading);

    // A same-zone move re-raises updatesLocked on an already-loaded session.
    bahamut::map::MapSession* repositioning = runtime.Sessions().GetSession(kLoading);
    BAHAMUT_REQUIRE(repositioning != nullptr, "the loaded session should still exist");
    repositioning->updatesLocked = true;
    runtime.BroadcastToZone(
        kInstancedContentZoneId,
        { *ambientMove },
        0,
        std::nullopt,
        bahamut::map::PublicBroadcastScope());
    const bool repositioningStaysEmpty = !runtime.HasPendingSessionSends(kLoading);

    BAHAMUT_REQUIRE(loadingStaysEmpty, "a session still loading must receive no broadcast traffic");
    BAHAMUT_REQUIRE(ContainsMoveFor(afterLoadSends, kAmbientActorId), "the same public send should land once the load completes");
    BAHAMUT_REQUIRE(repositioningStaysEmpty, "a session mid-reposition must receive no broadcast traffic");
}

TEST_CASE("A content tick batch survives the owner warping inside the hook", "[map][map-runtime-content]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(
        bahamut::test::TestChar::Create(MakeCharacter()));
    bahamut::map::ZoneRegistry zoneRegistry =
        MakeZoneRegistry({ 23001, kInstancedContentZoneId });
    FakeMapLuaRuntime luaRuntime;
    ConfigureContentFailBeatOnUpdate(luaRuntime, 0x100);
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    PrimeTwoSessionsInSameNamedContent(characterFixtures, runtime);
    BAHAMUT_REQUIRE((CompleteZoneIn(runtime, 0x100) && CompleteZoneIn(runtime, 0x200)), "both instance owners should finish zoning in");

    static_cast<void>(runtime.DrainPendingSessionSends(0x100));
    static_cast<void>(runtime.DrainPendingSessionSends(0x200));

    runtime.TickContentUpdate(12345);

    const std::vector<bahamut::protocol::SubPacket> failedOwnerSends =
        runtime.DrainPendingSessionSends(0x100);
    const std::vector<bahamut::protocol::SubPacket> peerSends =
        runtime.DrainPendingSessionSends(0x200);
    const bahamut::map::MapSession* failedOwner = runtime.Sessions().GetSession(0x100);

    // SetMap only ever rides a zone-in dispatch, so its arrival is the proof
    // the ejected client gets re-zoned instead of sitting in the dead area.
    const std::optional<std::size_t> beatMessageIndex = FindOpcodeIndex(
        failedOwnerSends,
        bahamut::protocol::MapServerOpcode::GameMessageWithoutActor2);
    const std::optional<std::size_t> zoneInSetMapIndex =
        FindOpcodeIndex(failedOwnerSends, bahamut::protocol::MapServerOpcode::SetMap);

    BAHAMUT_REQUIRE((failedOwner != nullptr && failedOwner->character.has_value() && !failedOwner->character->currentPrivateArea.has_value() && failedOwner->character->currentContentInstanceId == 0), "the fail beat should leave its owner standing in public");
    BAHAMUT_REQUIRE(ContainsOpcodeFromSource(failedOwnerSends, bahamut::protocol::MapServerOpcode::GameMessageWithoutActor2, bahamut::map::kWorldMasterActorId), "the beat's own message should reach the owner it just warped out");
    BAHAMUT_REQUIRE(!ContainsOpcodeFromSource(peerSends, bahamut::protocol::MapServerOpcode::GameMessageWithoutActor2, bahamut::map::kWorldMasterActorId), "the fail beat must not leak into the other instance");
    BAHAMUT_REQUIRE(zoneInSetMapIndex.has_value(), "the warp's zone-in dispatch should reach the owner it ejected");
    BAHAMUT_REQUIRE(CountOpcode(failedOwnerSends, bahamut::protocol::MapServerOpcode::AddActor) != 0, "the owner's zone-in dispatch should carry its spawn burst");
    BAHAMUT_REQUIRE((failedOwner != nullptr && !failedOwner->zoneInComplete), "the ejected owner should wait on a fresh client arrival");
    BAHAMUT_REQUIRE((beatMessageIndex.has_value() && zoneInSetMapIndex.has_value() && *beatMessageIndex < *zoneInSetMapIndex), "the beat's own sends should precede the zone-in burst");
    BAHAMUT_REQUIRE(!FindOpcodeIndex(peerSends, bahamut::protocol::MapServerOpcode::SetMap).has_value(), "the zone-in burst must not reach the other instance");
}

// The owned area's onUpdate finishes it, or fails it with `endKind`, once `finish` is
// raised, and every quest ENpc refresh queues a quest graphic for `questNpcActorId`.
static void ConfigureContentFinishOnUpdate(
    FakeMapLuaRuntime&                    luaRuntime,
    const bool&                           finish,
    std::uint32_t                         questNpcActorId,
    bahamut::map::MapLuaRuntimeActionKind endKind =
        bahamut::map::MapLuaRuntimeActionKind::ContentAreaContentFinished)
{
    ConfigureContentCreateOnLogin(luaRuntime);
    luaRuntime.contentHookExecuted   = true;
    luaRuntime.contentHookScriptPath = "instances/quests/Rhotano_Sea/Shapeless_Melody";
    luaRuntime.contentRuntimeActionsFactory =
        [&finish, endKind](const bahamut::map::MapSession&,
                           std::uint32_t    contentAreaId,
                           std::string_view functionName)
    {
        std::vector<bahamut::map::MapLuaRuntimeAction> actions;
        if (finish && functionName == "onUpdate")
        {
            bahamut::map::MapLuaRuntimeAction finished;
            finished.kind          = endKind;
            finished.contentAreaId = contentAreaId;
            actions.push_back(finished);
        }
        return actions;
    };
    luaRuntime.onRefreshQuestEnpcs = [questNpcActorId](bahamut::map::MapSession& session)
    {
        std::optional<bahamut::protocol::SubPacket> graphic =
            bahamut::protocol::map::BuildSetActorQuestGraphicPacket(
                questNpcActorId, bahamut::protocol::map::kSetActorQuestGraphicQuest);
        if (graphic.has_value())
        {
            session.pendingClientSends.push_back(std::move(*graphic));
        }
    };
}

// Logs 0x100 into its own content area and lands it there, inside the area's group.
static bahamut::map::MapSession* LandInOwnedContentArea(bahamut::map::MapRuntime& runtime)
{
    const std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    const std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    if (!bytes.has_value() ||
        !RunControlThenClientStream(
             runtime,
             runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
             *bytes)
             .Succeeded() ||
        !CompleteZoneIn(runtime, 0x100))
    {
        return nullptr;
    }

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    if (session == nullptr || !session->character.has_value() || session->contentAreas.size() != 1 ||
        session->contentAreas[0].isFinished || session->currentContentGroupId == 0)
    {
        return nullptr;
    }
    return session;
}

// The landing a teleport or a Return makes: public, in the area's own parent zone.
static bool LeaveForPublicZone(bahamut::map::MapRuntime& runtime)
{
    bahamut::map::MapRuntimeResult result;
    return runtime.Movement().ChangePlayerZone(
               result, 0x100, 23001, bahamut::map::CharacterPosition{ 4.000, 0.000, 4.000, 0.000 }, 2, std::nullopt, 0) &&
           result.error == bahamut::map::MapRuntimeError::None;
}

static bool NoDirectorHoldsContentGroup(const bahamut::map::MapSession& session)
{
    return std::all_of(
        session.directors.begin(),
        session.directors.end(),
        [](const bahamut::map::MapDirectorState& director)
        {
            return director.contentGroupId == 0;
        });
}

// The leave releases the group of the area it left running, which keeps ticking. Its late finish
// before the client lands erases it, and the landing re-establishes the quest ENpc graphics once.
TEST_CASE("Content finish after the owner left erases the area before landing", "[map][map-runtime-content]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    const std::uint32_t        questNpcActorId  = bahamut::map::MakeNpcActorId(23001, 1);
    bool                       finish           = false;
    FakeMapLuaRuntime          luaRuntime;
    ConfigureContentFinishOnUpdate(luaRuntime, finish, questNpcActorId);
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    bahamut::map::MapSession* session = LandInOwnedContentArea(runtime);
    BAHAMUT_REQUIRE(session != nullptr, "the owner should land inside its own content group");
    BAHAMUT_REQUIRE(LeaveForPublicZone(runtime), "the teleport should land in the public zone");
    BAHAMUT_REQUIRE((session->contentAreas.size() == 1 && session->contentAreas[0].ownerLeft && !session->contentAreas[0].isFinished), "leaving an unfinished area should keep it for its own tick");
    BAHAMUT_REQUIRE((session->contentGroups.empty() && session->currentContentGroupId == 0 && NoDirectorHoldsContentGroup(*session)), "leaving an unfinished area should release its content group");

    finish = true;
    runtime.TickContentUpdate(12345);
    BAHAMUT_REQUIRE(session->contentAreas.empty(), "the late finish should erase the area");

    const std::size_t                                 refreshesBefore = luaRuntime.refreshQuestEnpcsCalls;
    const std::optional<bahamut::protocol::SubPacket> landed          = BuildZoneInCompletePacket(0x100, 2);
    BAHAMUT_REQUIRE(landed.has_value(), "the landing ack should build");
    const bahamut::map::MapRuntimeResult landing = ProcessClientPacket(runtime, *landed);
    BAHAMUT_REQUIRE(landing.Succeeded(), "the landing ack should process");
    BAHAMUT_REQUIRE(ContainsOpcodeFromSource(landing.clientSends, bahamut::protocol::MapServerOpcode::SetActorQuestGraphic, questNpcActorId), "the landing should re-establish the quest ENpc graphic");
    BAHAMUT_REQUIRE(luaRuntime.refreshQuestEnpcsCalls == refreshesBefore + 1, "the landing should derive the quest ENpcs once");
}

// An area script may never finish a run its living owner left. The leave alone frees the
// landing's re-establish, and a finish that does come later queues no second derive.
TEST_CASE("Content left unfinished reestablishes on landing", "[map][map-runtime-content]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    const std::uint32_t        questNpcActorId  = bahamut::map::MakeNpcActorId(23001, 1);
    bool                       finish           = false;
    FakeMapLuaRuntime          luaRuntime;
    ConfigureContentFinishOnUpdate(luaRuntime, finish, questNpcActorId);
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    bahamut::map::MapSession* session = LandInOwnedContentArea(runtime);
    BAHAMUT_REQUIRE(session != nullptr, "the owner should land inside its own content group");
    BAHAMUT_REQUIRE(LeaveForPublicZone(runtime), "the teleport should land in the public zone");

    const std::size_t hookCallsBeforeTick = luaRuntime.contentHookCalls.size();
    runtime.TickContentUpdate(12345);
    BAHAMUT_REQUIRE((session->contentAreas.size() == 1 && !session->contentAreas[0].isFinished), "an area that never finishes should outlive its owner's leave");
    BAHAMUT_REQUIRE((luaRuntime.contentHookCalls.size() == hookCallsBeforeTick + 1 && luaRuntime.contentHookCalls.back().functionName == "onUpdate" && luaRuntime.contentHookCalls.back().contentAreaId == session->contentAreas[0].contentAreaId), "the area should keep ticking after its owner left");
    BAHAMUT_REQUIRE((session->contentGroups.empty() && session->currentContentGroupId == 0 && NoDirectorHoldsContentGroup(*session)), "the leave should release the content group");

    const std::size_t                                 zoneInsBefore   = session->zoneInLuaCallCount;
    const std::size_t                                 refreshesBefore = luaRuntime.refreshQuestEnpcsCalls;
    const std::optional<bahamut::protocol::SubPacket> landed          = BuildZoneInCompletePacket(0x100, 2);
    BAHAMUT_REQUIRE(landed.has_value(), "the landing ack should build");
    const bahamut::map::MapRuntimeResult landing = ProcessClientPacket(runtime, *landed);
    BAHAMUT_REQUIRE(landing.Succeeded(), "the landing ack should process");
    BAHAMUT_REQUIRE(session->zoneInLuaCallCount == zoneInsBefore + 1, "the landing should run the OnZoneIn re-establish");
    BAHAMUT_REQUIRE(luaRuntime.refreshQuestEnpcsCalls == refreshesBefore + 1, "the landing should derive the quest ENpcs once");
    BAHAMUT_REQUIRE(ContainsOpcodeFromSource(landing.clientSends, bahamut::protocol::MapServerOpcode::SetActorQuestGraphic, questNpcActorId), "the landing should re-establish the quest ENpc graphic");

    finish = true;
    runtime.TickContentUpdate(12345);
    const std::optional<bahamut::protocol::SubPacket> move =
        BuildPositionUpdatePacket(0x100, 5.000F, 0.000F, 5.000F, 0.000F, 2);
    BAHAMUT_REQUIRE(session->contentAreas.empty(), "the late finish should erase the area");
    BAHAMUT_REQUIRE(move.has_value(), "the next move should build");
    const bahamut::map::MapRuntimeResult next = ProcessClientPacket(runtime, *move);
    BAHAMUT_REQUIRE(next.Succeeded(), "the next move should process");
    BAHAMUT_REQUIRE(luaRuntime.refreshQuestEnpcsCalls == refreshesBefore + 1, "the late finish should queue no second quest ENpc derive");
}

// A finish with the owner still inside leaves the area to the exit cleanup, so the group holds
// until the warp out and the landing re-establishes as before.
TEST_CASE("Content finish with the owner inside keeps the area for exit", "[map][map-runtime-content]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    const std::uint32_t        questNpcActorId  = bahamut::map::MakeNpcActorId(23001, 1);
    bool                       finish           = false;
    FakeMapLuaRuntime          luaRuntime;
    ConfigureContentFinishOnUpdate(luaRuntime, finish, questNpcActorId);
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    bahamut::map::MapSession* session = LandInOwnedContentArea(runtime);
    BAHAMUT_REQUIRE(session != nullptr, "the owner should land inside its own content group");
    const std::uint64_t groupId = session->currentContentGroupId;

    finish = true;
    runtime.TickContentUpdate(12345);
    BAHAMUT_REQUIRE((session->contentAreas.size() == 1 && session->contentAreas[0].isFinished), "a finish inside should keep the finished area for the exit cleanup");
    BAHAMUT_REQUIRE((session->currentContentGroupId == groupId && session->contentGroups.size() == 1), "a finish inside should keep the group until the owner leaves");
    BAHAMUT_REQUIRE(LeaveForPublicZone(runtime), "the warp out should land in the public zone");
    BAHAMUT_REQUIRE((session->contentAreas.empty() && session->contentGroups.empty() && session->currentContentGroupId == 0 && NoDirectorHoldsContentGroup(*session)), "the exit cleanup should release the finished area and its group");

    const std::optional<bahamut::protocol::SubPacket> landed = BuildZoneInCompletePacket(0x100, 2);
    BAHAMUT_REQUIRE(landed.has_value(), "the landing ack should build");
    const bahamut::map::MapRuntimeResult landing = ProcessClientPacket(runtime, *landed);
    BAHAMUT_REQUIRE(landing.Succeeded(), "the landing ack should process");
    BAHAMUT_REQUIRE(ContainsOpcodeFromSource(landing.clientSends, bahamut::protocol::MapServerOpcode::SetActorQuestGraphic, questNpcActorId), "the landing should re-establish the quest ENpc graphic");
}

static void ParkEventWait(
    bahamut::map::MapSession&          session,
    bahamut::map::MapCoroutineWaitKind waitKind,
    std::uint64_t                      coroutineId,
    std::uint32_t                      eventOwner)
{
    bahamut::map::MapEventCoroutineWait wait;
    wait.coroutineId = coroutineId;
    wait.actorId     = session.ActorId();
    wait.eventOwner  = eventOwner;
    wait.eventType   = 1;
    wait.eventName   = "talkDefault";
    wait.waitKind    = waitKind;
    if (waitKind == bahamut::map::MapCoroutineWaitKind::Event)
    {
        session.eventCoroutineWait = std::move(wait);
    }
    else
    {
        session.backgroundCoroutineWait = std::move(wait);
    }
}

// A late finish of an area its owner left must not cancel what they opened since: a public
// talk, or a newer copy of the same area whose instance differs.
TEST_CASE("Content finish after the owner left keeps their parked wait", "[map][map-runtime-content]")
{
    const auto runCase = [](bool inNewerCopy)
    {
        bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
        bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
        const std::uint32_t        publicNpcActorId = bahamut::map::MakeNpcActorId(23001, 1);
        bool                       finish           = false;
        FakeMapLuaRuntime          luaRuntime;
        ConfigureContentFinishOnUpdate(luaRuntime, finish, publicNpcActorId);
        bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

        bahamut::map::MapSession* session = LandInOwnedContentArea(runtime);
        BAHAMUT_REQUIRE(session != nullptr, "the owner should land inside its own content group");
        BAHAMUT_REQUIRE(LeaveForPublicZone(runtime), "the return should land in the public zone");

        if (inNewerCopy)
        {
            const bahamut::map::MapContentAreaState& left = session->contentAreas[0];
            session->character->currentZoneId             = left.parentZoneId;
            session->character->currentPrivateArea        = left.areaName;
            session->character->currentPrivateAreaType    = left.privateAreaType;
            session->character->currentContentInstanceId  = bahamut::map::ContentInstanceIdOf(left) + 1;
        }

        constexpr std::uint64_t kPublicTalkCoroutineId = 0xD001;
        ParkEventWait(*session, bahamut::map::MapCoroutineWaitKind::Event, kPublicTalkCoroutineId, publicNpcActorId);

        finish = true;
        runtime.TickContentUpdate(12345);
        BAHAMUT_REQUIRE(session->contentAreas.empty(), "the late finish should erase the area it left");
        BAHAMUT_REQUIRE((session->eventCoroutineWait.has_value() && session->eventCoroutineWait->coroutineId == kPublicTalkCoroutineId && session->eventCoroutineWait->eventOwner == publicNpcActorId), "the late finish must keep the wait the owner parked since");
        BAHAMUT_REQUIRE(luaRuntime.releasedCoroutines.empty(), "the late finish must not release the owner's live coroutine");
    };

    runCase(false);
    runCase(true);
}

// A failure of an area its owner left keeps what they parked since, as a late finish does.
TEST_CASE("Content failure after the owner left keeps their parked wait", "[map][map-runtime-content]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    const std::uint32_t        publicNpcActorId = bahamut::map::MakeNpcActorId(23001, 1);
    bool                       fail             = false;
    FakeMapLuaRuntime          luaRuntime;
    ConfigureContentFinishOnUpdate(
        luaRuntime, fail, publicNpcActorId, bahamut::map::MapLuaRuntimeActionKind::ContentAreaContentFailed);
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    bahamut::map::MapSession* session = LandInOwnedContentArea(runtime);
    BAHAMUT_REQUIRE(session != nullptr, "the owner should land inside its own content group");
    BAHAMUT_REQUIRE(LeaveForPublicZone(runtime), "the return should land in the public zone");

    constexpr std::uint64_t kPublicTalkCoroutineId = 0xD003;
    ParkEventWait(*session, bahamut::map::MapCoroutineWaitKind::Event, kPublicTalkCoroutineId, publicNpcActorId);

    fail = true;
    runtime.TickContentUpdate(12345);
    BAHAMUT_REQUIRE(luaRuntime.contentHookCalls.end() != std::find_if(luaRuntime.contentHookCalls.begin(), luaRuntime.contentHookCalls.end(), [](const auto& call)
                                                                      {
                                                                          return call.functionName == "onAbort";
                                                                      }),
                    "the late failure should run the area's abort hook");
    BAHAMUT_REQUIRE((session->eventCoroutineWait.has_value() && session->eventCoroutineWait->coroutineId == kPublicTalkCoroutineId && session->eventCoroutineWait->eventOwner == publicNpcActorId), "the late failure must keep the wait the owner parked since");
    BAHAMUT_REQUIRE(luaRuntime.releasedCoroutines.empty(), "the late failure must not release the owner's live coroutine");
}

// The run's own waiter, last parked inside the area, outlives a Return.
// A late finish or failure of that area drops it so a relaunch can park its own, and keeps a
// talk parked since.
TEST_CASE("Content end after the owner left drops the run's park", "[map][map-runtime-content]")
{
    const auto runCase = [](bahamut::map::MapLuaRuntimeActionKind endKind)
    {
        bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
        bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
        const std::uint32_t        publicNpcActorId = bahamut::map::MakeNpcActorId(23001, 1);
        bool                       end              = false;
        FakeMapLuaRuntime          luaRuntime;
        ConfigureContentFinishOnUpdate(luaRuntime, end, publicNpcActorId, endKind);
        bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

        bahamut::map::MapSession* session = LandInOwnedContentArea(runtime);
        BAHAMUT_REQUIRE(session != nullptr, "the owner should land inside its own content group");

        // No event owner ties the waiter to the run, only the instance it parked in.
        constexpr std::uint64_t kRunWaiterCoroutineId  = 0xD004;
        constexpr std::uint64_t kPublicTalkCoroutineId = 0xD005;
        ParkEventWait(*session, bahamut::map::MapCoroutineWaitKind::Signal, kRunWaiterCoroutineId, 0);
        session->backgroundCoroutineWait->contentInstanceId =
            bahamut::map::ContentInstanceIdOf(session->contentAreas[0]);
        BAHAMUT_REQUIRE(LeaveForPublicZone(runtime), "the return should land in the public zone");
        BAHAMUT_REQUIRE(session->backgroundCoroutineWait.has_value(), "the Return itself should keep the run's waiter");
        ParkEventWait(*session, bahamut::map::MapCoroutineWaitKind::Event, kPublicTalkCoroutineId, publicNpcActorId);

        end = true;
        runtime.TickContentUpdate(12345);
        BAHAMUT_REQUIRE(!session->backgroundCoroutineWait.has_value(), "the late end should drop the waiter its abandoned run parked");
        BAHAMUT_REQUIRE((session->eventCoroutineWait.has_value() && session->eventCoroutineWait->coroutineId == kPublicTalkCoroutineId), "the late end must keep the talk the owner parked since");
        BAHAMUT_REQUIRE((luaRuntime.releasedCoroutines.size() == 1 && luaRuntime.releasedCoroutines[0] == kRunWaiterCoroutineId), "the late end should release only the run's waiter");
    };

    runCase(bahamut::map::MapLuaRuntimeActionKind::ContentAreaContentFinished);
    runCase(bahamut::map::MapLuaRuntimeActionKind::ContentAreaContentFailed);
}

// The owner still inside: the finish clears the run's parks so a stray signal cannot resume them.
TEST_CASE("Content finish with the owner inside clears a stale park", "[map][map-runtime-content]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    const std::uint32_t        questNpcActorId  = bahamut::map::MakeNpcActorId(23001, 1);
    bool                       finish           = false;
    FakeMapLuaRuntime          luaRuntime;
    ConfigureContentFinishOnUpdate(luaRuntime, finish, questNpcActorId);
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    bahamut::map::MapSession* session = LandInOwnedContentArea(runtime);
    BAHAMUT_REQUIRE(session != nullptr, "the owner should land inside its own content group");

    constexpr std::uint64_t kStaleParkCoroutineId = 0xD002;
    ParkEventWait(*session, bahamut::map::MapCoroutineWaitKind::Signal, kStaleParkCoroutineId, kEventOwnerActorId);
    session->pendingLuaSignals.push_back("stale-content-signal");

    finish = true;
    runtime.TickContentUpdate(12345);
    BAHAMUT_REQUIRE((session->contentAreas.size() == 1 && session->contentAreas[0].isFinished), "a finish inside should keep the area for the exit cleanup");
    BAHAMUT_REQUIRE((!session->eventCoroutineWait.has_value() && !session->backgroundCoroutineWait.has_value() && session->pendingLuaSignals.empty()), "a finish inside should clear the run's stale park and its pending signals");
    BAHAMUT_REQUIRE((luaRuntime.releasedCoroutines.size() == 1 && luaRuntime.releasedCoroutines[0] == kStaleParkCoroutineId), "a finish inside should release the stale coroutine once");
}

TEST_CASE("Session-scoped send skips other content groups", "[map][map-runtime-content]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(
        bahamut::test::TestChar::Create(MakeCharacter()));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry({ 23001 });
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    constexpr std::uint32_t kSessionA = 0x100;
    constexpr std::uint32_t kSessionB = 0x200;

    {
        INFO("session A should log in");
        PrimeLoggedInRuntime(runtime);
    }
    {
        INFO("session B should log in");
        PrimeSecondSession(characterFixtures, runtime, kSessionB);
    }

    bahamut::map::MapSession* sessionA = runtime.Sessions().GetSession(kSessionA);
    bahamut::map::MapSession* sessionB = runtime.Sessions().GetSession(kSessionB);
    BAHAMUT_REQUIRE((sessionA != nullptr && sessionB != nullptr && sessionA->character.has_value()), "both public sessions should be populated");
    const std::uint32_t actorIdA = sessionA->ActorId();
    sessionB->zoneInComplete     = true;

    // Both stand in the public zone; only the content group differs, which is
    // the pre-warp window where each starter is bound to its own group.
    sessionA->currentContentGroupId = bahamut::map::MakeSessionContentGroupId(kSessionA, 1);
    sessionB->currentContentGroupId = bahamut::map::MakeSessionContentGroupId(kSessionB, 1);
    static_cast<void>(runtime.ProcessSessionLinkDead(
        bahamut::ipc::SessionLinkDead{ kSessionA, true }));
    const bool crossGroupSkipped = !runtime.HasPendingSessionSends(kSessionB);

    sessionB->currentContentGroupId = sessionA->currentContentGroupId;
    static_cast<void>(runtime.ProcessSessionLinkDead(
        bahamut::ipc::SessionLinkDead{ kSessionA, false }));
    const std::vector<bahamut::protocol::SubPacket> sameGroupSends =
        runtime.DrainPendingSessionSends(kSessionB);

    BAHAMUT_REQUIRE(crossGroupSkipped, "a session's own send must not reach another content group");
    BAHAMUT_REQUIRE(ContainsOpcodeFromSource(sameGroupSends, bahamut::protocol::MapServerOpcode::SetActorIcon, actorIdA), "the same send should reach a session sharing the group");
}

TEST_CASE("Mob tick scopes owned rows and fans ambient rows", "[map][map-runtime-content]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(
        bahamut::test::TestChar::Create(MakeCharacter()));
    bahamut::map::ZoneRegistry zoneRegistry =
        MakeZoneRegistry({ 23001, kInstancedContentZoneId });
    FakeMapLuaRuntime luaRuntime;
    ConfigureInstancedContentTickOnLogin(luaRuntime);
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    constexpr std::uint32_t kBystander      = 0x300;
    constexpr std::uint32_t kAmbientActorId = 0x601;

    PrimeTwoSessionsInSameNamedContent(characterFixtures, runtime);
    BAHAMUT_REQUIRE((CompleteZoneIn(runtime, 0x100) && CompleteZoneIn(runtime, 0x200)), "both instance owners should finish zoning in");
    {
        INFO("the public bystander should log in");
        PrimePublicBystander(characterFixtures, luaRuntime, runtime, kBystander);
    }
    BAHAMUT_REQUIRE(CompleteZoneIn(runtime, kBystander), "the public bystander should finish zoning in");

    const bahamut::map::MapSession* first = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((first != nullptr && first->character.has_value() && first->contentAreas.size() == 1), "the first instance should be live before the kill");
    const bahamut::map::CharacterPosition ownerPosition = first->character->position;
    const std::uint32_t                   ownedMobId =
        bahamut::map::MakeContentBattleNpcActorId(
            kInstancedContentZoneId,
            first->contentAreas[0].instanceSlot,
            kInstancedContentMob1Id);

    BAHAMUT_REQUIRE((runtime.Mobs().Get(ownedMobId) != nullptr && runtime.Mobs().Get(ownedMobId)->owningSessionId == 0x100), "the instance mob should exist and name its owner");
    // Park both rows next to their audiences so area-of-interest cannot be the
    // reason a session misses the despawn.
    runtime.Mobs().GetOrCreate(ownedMobId).position = ownerPosition;

    bahamut::map::MobState& ambient = runtime.Mobs().GetOrCreate(kAmbientActorId);
    ambient.actorId                 = kAmbientActorId;
    ambient.classId                 = 2201407;
    ambient.zoneId                  = kInstancedContentZoneId;
    ambient.hpMax                   = 50;
    ambient.hp                      = 50;
    ambient.position                = ownerPosition;

    static_cast<void>(runtime.DrainPendingSessionSends(0x100));
    static_cast<void>(runtime.DrainPendingSessionSends(0x200));
    static_cast<void>(runtime.DrainPendingSessionSends(kBystander));

    static_cast<void>(runtime.DamageMob(ownedMobId, 0x100, 100000));
    static_cast<void>(runtime.DamageMob(kAmbientActorId, 0x100, 100000));
    runtime.TickMobs(1000);
    runtime.TickMobs(1000 + 19000);

    const std::vector<bahamut::protocol::SubPacket> ownerSends =
        runtime.DrainPendingSessionSends(0x100);
    const std::vector<bahamut::protocol::SubPacket> peerSends =
        runtime.DrainPendingSessionSends(0x200);
    const std::vector<bahamut::protocol::SubPacket> bystanderSends =
        runtime.DrainPendingSessionSends(kBystander);

    const auto hasRemove =
        [](const std::vector<bahamut::protocol::SubPacket>& sends, std::uint32_t actorId)
    {
        return ContainsOpcodeFromSource(
            sends, bahamut::protocol::MapServerOpcode::RemoveActor, actorId);
    };

    BAHAMUT_REQUIRE(hasRemove(ownerSends, ownedMobId), "an instance-owned row's tick output should reach its owner");
    BAHAMUT_REQUIRE((!hasRemove(peerSends, ownedMobId) && !hasRemove(bystanderSends, ownedMobId)), "an instance-owned row's tick output must reach nobody else");
    BAHAMUT_REQUIRE(hasRemove(bystanderSends, kAmbientActorId), "an ambient row's tick output should reach a public session");
    BAHAMUT_REQUIRE((!hasRemove(ownerSends, kAmbientActorId) && !hasRemove(peerSends, kAmbientActorId)), "an ambient row's tick output must not reach sessions inside content");
}

TEST_CASE("Content caster casts at a mob target", "[map][map-runtime-content]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    ScriptedDamageMapLuaRuntime    luaRuntime;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    BAHAMUT_REQUIRE(LoginHarnessPlayer(runtime, 0x100), "content caster player login should succeed");

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "content caster owner session should resolve");

    const std::uint32_t zoneId        = session->zoneId;
    const std::uint32_t casterActorId = bahamut::map::MakeNpcActorId(zoneId, 12); // Y'shtola
    const std::uint32_t mobActorId    = bahamut::map::MakeNpcActorId(zoneId, 8);  // aurelia

    // Content rows name their owning instance at spawn; observer routing reads
    // those fields rather than scanning every session's rosters.
    bahamut::map::MobState& mob = runtime.Mobs().GetOrCreate(mobActorId);
    mob.actorId                 = mobActorId;
    mob.zoneId                  = zoneId;
    mob.owningSessionId         = 0x100;
    mob.owningContentAreaId     = 0;
    mob.hp                      = 250;
    mob.hpMax                   = 250;
    mob.position                = { 5.000, 0.000, 0.000, 0.000 };
    mob.currentAIState          = bahamut::map::MobAIState::Engaged;

    bahamut::map::MobState& caster = runtime.Mobs().GetOrCreate(casterActorId);
    caster.actorId                 = casterActorId;
    caster.zoneId                  = zoneId;
    caster.owningSessionId         = 0x100;
    caster.owningContentAreaId     = 0;
    caster.hp                      = 500;
    caster.hpMax                   = 500;
    caster.isCaster                = true;
    caster.combatDecisionDraw      = []
    {
        return 0.0;
    };
    caster.position       = { 0.000, 0.000, 0.000, 0.000 };
    caster.homePosition   = caster.position;
    caster.currentAIState = bahamut::map::MobAIState::Engaged;
    caster.enmity.AddEnmity(mobActorId, 100.0);
    caster.spellId     = 27313;
    caster.spellDamage = 100;
    caster.spellRange  = 20.0;
    caster.castMs      = 2000;
    caster.recastMs    = 6000;
    caster.castType    = 2;
    caster.nextCastMs  = 0;

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId  = 0;
    contentArea.ownerSessionId = 0x100;
    contentArea.starterActorId = session->character->id;
    contentArea.parentZoneId   = zoneId;
    contentArea.areaName       = "SimpleContent30002";
    const auto pushActor       = [&contentArea, zoneId](std::uint32_t number, bool hostile)
    {
        bahamut::map::MapContentActorState actor;
        actor.contentAreaId = 0;
        actor.actorNumber   = number;
        actor.actorId       = bahamut::map::MakeNpcActorId(zoneId, number);
        actor.isBattleNpc   = true;
        actor.isHostile     = hostile;
        contentArea.spawnedActorIds.push_back(actor.actorId);
        contentArea.spawnedActors.push_back(std::move(actor));
    };
    pushActor(8, true);   // aurelia (hostile)
    pushActor(12, false); // Y'shtola (ally caster)
    session->contentAreas.push_back(std::move(contentArea));

    const auto casterX01Anim =
        [casterActorId](const bahamut::map::MapMobTickResult& tick, std::uint32_t anim)
    {
        for (const bahamut::protocol::SubPacket& packet : tick.clientSends)
        {
            if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::CommandResultX01) &&
                packet.header.sourceId == casterActorId &&
                ReadUInt32At(packet.payload, 0x04) == anim)
            {
                return true;
            }
        }
        return false;
    };

    const bahamut::map::MapMobTickResult startTick =
        runtime.TickMobAt(casterActorId, 100);
    const bool startEmitted = casterX01Anim(startTick, 0x6F000002U);

    const bahamut::map::MobState*        mobBefore = runtime.Mobs().Get(mobActorId);
    const std::uint32_t                  hpBefore  = mobBefore != nullptr ? mobBefore->hp : 0U;
    const bahamut::map::MapMobTickResult completeTick =
        runtime.TickMobAt(casterActorId, 2100);
    const bool                    completeEmitted = casterX01Anim(completeTick, 0x010011F7U);
    const bahamut::map::MobState* mobAfter        = runtime.Mobs().Get(mobActorId);
    const std::uint32_t           hpAfter         = mobAfter != nullptr ? mobAfter->hp : hpBefore;

    BAHAMUT_REQUIRE(startEmitted, "an ally caster with a mob top-target should emit a begin-cast row routed to the content owner");
    BAHAMUT_REQUIRE(completeEmitted, "cast completion should emit the spell row routed to the content owner");
    BAHAMUT_REQUIRE((mobAfter != nullptr && hpBefore == 250U && hpAfter == hpBefore - 100U), "cast completion should damage the mob by the flat 100 via DamageMob");
}

TEST_CASE("A held content caster does not begin a cast or damage its target", "[map][map-runtime-content]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    ScriptedDamageMapLuaRuntime    luaRuntime;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    BAHAMUT_REQUIRE(LoginHarnessPlayer(runtime, 0x100), "held caster player login should succeed");

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "held caster owner session should resolve");

    const std::uint32_t zoneId        = session->zoneId;
    const std::uint32_t casterActorId = bahamut::map::MakeNpcActorId(zoneId, 12); // Y'shtola
    const std::uint32_t mobActorId    = bahamut::map::MakeNpcActorId(zoneId, 8);  // aurelia

    bahamut::map::MobState& mob = runtime.Mobs().GetOrCreate(mobActorId);
    mob.actorId                 = mobActorId;
    mob.zoneId                  = zoneId;
    mob.owningSessionId         = 0x100;
    mob.owningContentAreaId     = 0;
    mob.hp                      = 250;
    mob.hpMax                   = 250;
    mob.position                = { 5.000, 0.000, 0.000, 0.000 };
    mob.currentAIState          = bahamut::map::MobAIState::Engaged;

    bahamut::map::MobState& caster = runtime.Mobs().GetOrCreate(casterActorId);
    caster.actorId                 = casterActorId;
    caster.zoneId                  = zoneId;
    caster.owningSessionId         = 0x100;
    caster.owningContentAreaId     = 0;
    caster.hp                      = 500;
    caster.hpMax                   = 500;
    caster.isCaster                = true;
    caster.noCast                  = true;
    caster.combatDecisionDraw      = []
    {
        return 0.0;
    };
    caster.position       = { 0.000, 0.000, 0.000, 0.000 };
    caster.homePosition   = caster.position;
    caster.currentAIState = bahamut::map::MobAIState::Engaged;
    caster.enmity.AddEnmity(mobActorId, 100.0);
    caster.spellId     = 27313;
    caster.spellDamage = 100;
    caster.spellRange  = 20.0;
    caster.castMs      = 2000;
    caster.recastMs    = 6000;
    caster.castType    = 2;
    caster.nextCastMs  = 0;

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId  = 0;
    contentArea.ownerSessionId = 0x100;
    contentArea.starterActorId = session->character->id;
    contentArea.parentZoneId   = zoneId;
    contentArea.areaName       = "SimpleContent30002";
    const auto pushActor       = [&contentArea, zoneId](std::uint32_t number, bool hostile)
    {
        bahamut::map::MapContentActorState actor;
        actor.contentAreaId = 0;
        actor.actorNumber   = number;
        actor.actorId       = bahamut::map::MakeNpcActorId(zoneId, number);
        actor.isBattleNpc   = true;
        actor.isHostile     = hostile;
        contentArea.spawnedActorIds.push_back(actor.actorId);
        contentArea.spawnedActors.push_back(std::move(actor));
    };
    pushActor(8, true);
    pushActor(12, false);
    session->contentAreas.push_back(std::move(contentArea));

    const auto beganCast = [casterActorId](const bahamut::map::MapMobTickResult& tick)
    {
        for (const bahamut::protocol::SubPacket& packet : tick.clientSends)
        {
            if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::CommandResultX01) &&
                packet.header.sourceId == casterActorId &&
                ReadUInt32At(packet.payload, 0x04) == 0x6F000002U)
            {
                return true;
            }
        }
        return false;
    };

    const bool startedEarly = beganCast(runtime.TickMobAt(casterActorId, 100));
    const bool startedLate  = beganCast(runtime.TickMobAt(casterActorId, 2100));

    const bahamut::map::MobState* held     = runtime.Mobs().Get(casterActorId);
    const bahamut::map::MobState* mobAfter = runtime.Mobs().Get(mobActorId);

    BAHAMUT_REQUIRE((!startedEarly && !startedLate), "a held caster should not begin a cast");
    BAHAMUT_REQUIRE((held != nullptr && !held->casting), "a held caster should not be casting");
    BAHAMUT_REQUIRE((mobAfter != nullptr && mobAfter->hp == 250U), "a held caster should not damage its target");
}

TEST_CASE("Content area teardown is remove-actor only", "[map][map-runtime-content]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    constexpr std::uint32_t kFencedActorId = 0x800;
    constexpr std::uint32_t kBareActorId   = 0x801;

    bahamut::map::ActorEventConditions     conditions;
    bahamut::map::PushCircleEventCondition fence;
    fence.conditionName = "exit";
    fence.radius        = 40.0F;
    fence.outwards      = true;
    conditions.pushWithCircleEventConditions.push_back(fence);
    bahamut::map::TalkEventCondition talk;
    talk.conditionName = "greet";
    conditions.talkEventConditions.push_back(talk);

    bahamut::map::MapContentAreaState  contentArea;
    bahamut::map::MapContentActorState fenced;
    fenced.actorId         = kFencedActorId;
    fenced.eventConditions = conditions;
    bahamut::map::MapContentActorState bare;
    bare.actorId              = kBareActorId;
    contentArea.spawnedActors = { fenced, bare };

    std::vector<bahamut::protocol::SubPacket> sends;
    runtime.AppendContentAreaActorDespawns(contentArea, sends);

    const auto findIndex =
        [&sends](bahamut::protocol::MapServerOpcode opcode, std::uint32_t sourceId) -> int
    {
        for (std::size_t i = 0; i < sends.size(); ++i)
        {
            if (HasOpcode(sends[i], opcode) && sends[i].header.sourceId == sourceId)
            {
                return static_cast<int>(i);
            }
        }
        return -1;
    };

    int setEventStatusCount = 0;
    for (const bahamut::protocol::SubPacket& send : sends)
    {
        if (HasOpcode(send, bahamut::protocol::MapServerOpcode::SetEventStatus))
        {
            ++setEventStatusCount;
        }
    }

    const int removeFenced =
        findIndex(bahamut::protocol::MapServerOpcode::RemoveActor, kFencedActorId);
    const int removeBare =
        findIndex(bahamut::protocol::MapServerOpcode::RemoveActor, kBareActorId);

    BAHAMUT_REQUIRE(setEventStatusCount == 0, "content teardown must emit NO SetEventStatus disable burst");
    BAHAMUT_REQUIRE((removeFenced >= 0 && removeBare >= 0 && removeFenced < removeBare), "both actors despawn via bare RemoveActor in roster order");
    BAHAMUT_REQUIRE(sends.size() == 2, "the teardown burst is exactly one RemoveActor per actor");
}

TEST_CASE("Content teardown armed fence is remove-actor only", "[map][map-runtime-content]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    BAHAMUT_REQUIRE(LoginHarnessPlayer(runtime, 0x100), "content teardown fence test player login should succeed");

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "content teardown fence test session should resolve");

    constexpr std::uint32_t           kStopperActorId = 0x900;
    bahamut::map::MapContentAreaState area;
    area.contentAreaId = 42;
    bahamut::map::MapContentActorState stopper;
    stopper.actorId = kStopperActorId; // the opening stopper, spawned with no conditions
    area.spawnedActors.push_back(stopper);
    session->contentAreas.push_back(area);

    const bahamut::map::EventRuntimeResult arm = runtime.SetEventStatus(
        0x100, kStopperActorId, "pushDefault", true, bahamut::protocol::map::kSetEventStatusPush);

    const bahamut::map::MapContentActorState& recorded =
        session->contentAreas[0].spawnedActors[0];
    const bool conditionRecorded = recorded.eventConditions.has_value() && recorded.eventConditions->pushWithCircleEventConditions.size() == 1 && recorded.eventConditions->pushWithCircleEventConditions[0].conditionName == "pushDefault";

    std::vector<bahamut::protocol::SubPacket> sends;
    runtime.AppendContentAreaActorDespawns(session->contentAreas[0], sends);

    const auto findIndex =
        [&sends](bahamut::protocol::MapServerOpcode opcode, std::uint32_t sourceId) -> int
    {
        for (std::size_t i = 0; i < sends.size(); ++i)
        {
            if (HasOpcode(sends[i], opcode) && sends[i].header.sourceId == sourceId)
            {
                return static_cast<int>(i);
            }
        }
        return -1;
    };

    const int disable =
        findIndex(bahamut::protocol::MapServerOpcode::SetEventStatus, kStopperActorId);
    const int remove =
        findIndex(bahamut::protocol::MapServerOpcode::RemoveActor, kStopperActorId);

    BAHAMUT_REQUIRE(arm.Succeeded(), "arming the fence via SetEventStatus should succeed");
    BAHAMUT_REQUIRE(conditionRecorded, "SetEventStatus(push, enabled) should record the fence on the content actor");
    BAHAMUT_REQUIRE(disable < 0, "teardown must NOT emit a SetEventStatus disable for the armed fence");
    BAHAMUT_REQUIRE(remove >= 0, "teardown should despawn the stopper with a bare RemoveActor");
}

TEST_CASE("Gridania stopper teardown is remove-actor only", "[map][map-runtime-content]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(166));
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ 166 });
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook     = bahamut::map::MapLuaHookKind::OnLogin;
    luaRuntime.contentHookExecuted   = true;
    luaRuntime.contentHookScriptPath = "instances/quests/Central_Shroud/Sundered_Skies";

    const std::uint32_t directorActorId = bahamut::map::MakeDirectorActorId(166, 0);
    const std::uint32_t openingStoperActorId =
        bahamut::map::MakeContentSpawnActorId(166, 0, 1);

    bahamut::map::MapLuaRuntimeAction createContentArea;
    createContentArea.kind          = bahamut::map::MapLuaRuntimeActionKind::ZoneCreateContentArea;
    createContentArea.actorId       = directorActorId;
    createContentArea.memberActorId = 0x100;
    createContentArea.contentAreaClassPath =
        "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    createContentArea.contentAreaContentScript = "man0g01";
    createContentArea.contentAreaName          = "SimpleContent30010";
    createContentArea.directorPath             = "Quest/QuestDirectorMan0g001";

    bahamut::map::MapLuaRuntimeAction spawnStoper;
    spawnStoper.kind                 = bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnActor;
    spawnStoper.contentAreaId        = 0;
    spawnStoper.actorId              = openingStoperActorId;
    spawnStoper.contentActorClassId  = 1090384;
    spawnStoper.contentActorUniqueId = "Opening_Stoper";
    spawnStoper.contentActorPosition =
        bahamut::map::CharacterPosition{ 356.090, 3.740, -701.620, -1.410 };

    luaRuntime.runtimeActions        = { createContentArea };
    luaRuntime.contentRuntimeActions = { spawnStoper };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    BAHAMUT_REQUIRE(LoginHarnessPlayer(runtime, 0x100), "Gridania stopper fence test player login should succeed");

    bahamut::map::MapSession*                 session = runtime.Sessions().GetSession(0x100);
    const bahamut::map::MapContentActorState* stopper = nullptr;
    if (session != nullptr && !session->contentAreas.empty())
    {
        for (const bahamut::map::MapContentActorState& actor :
             session->contentAreas[0].spawnedActors)
        {
            if (actor.actorId == openingStoperActorId)
            {
                stopper = &actor;
                break;
            }
        }
    }

    const bool fenceAttachedAtSpawn = stopper != nullptr && stopper->eventConditions.has_value() && std::any_of(stopper->eventConditions->pushWithCircleEventConditions.begin(), stopper->eventConditions->pushWithCircleEventConditions.end(), [](const bahamut::map::PushCircleEventCondition& condition)
                                                                                                                {
                                                                                                                    return condition.conditionName == "exit";
                                                                                                                });

    std::vector<bahamut::protocol::SubPacket> sends;
    if (session != nullptr && !session->contentAreas.empty())
    {
        runtime.AppendContentAreaActorDespawns(session->contentAreas[0], sends);
    }

    int pushDisable  = -1;
    int removeStoper = -1;
    for (std::size_t i = 0; i < sends.size(); ++i)
    {
        if (sends[i].header.sourceId != openingStoperActorId)
        {
            continue;
        }
        if (pushDisable < 0 && HasOpcode(sends[i], bahamut::protocol::MapServerOpcode::SetEventStatus))
        {
            pushDisable = static_cast<int>(i);
        }
        if (removeStoper < 0 && HasOpcode(sends[i], bahamut::protocol::MapServerOpcode::RemoveActor))
        {
            removeStoper = static_cast<int>(i);
        }
    }

    BAHAMUT_REQUIRE(stopper != nullptr, "the opening stopper should spawn as a content actor");
    BAHAMUT_REQUIRE(fenceAttachedAtSpawn, "the spawn path should attach the metadata 'exit' fence to the stopper");
    BAHAMUT_REQUIRE(pushDisable < 0, "the teardown must not emit any SetEventStatus for the stopper");
    BAHAMUT_REQUIRE(removeStoper >= 0, "the teardown should despawn the stopper with a bare RemoveActor");
}

static constexpr std::uint32_t    kGroveZoneId            = 151;
static constexpr std::string_view kGroveAreaName          = "SimpleContentMan20601";
static constexpr std::uint32_t    kGroveCompanionBnpcId   = 151008;
static constexpr std::uint32_t    kGroveSentryBnpcId      = 151000;
static constexpr std::uint32_t    kGroveCompanionOverride = 1070053;
// Breaking the Seals' trial has no curated spawn data, so its familiar shows
// through its catalog row: actor_class 2202206 and its display name 3202206.
static constexpr std::uint32_t    kFamiliarZoneId    = 154;
static constexpr std::string_view kFamiliarAreaName  = "SimpleContentCom0g101";
static constexpr std::uint32_t    kFamiliarBnpcId    = 154000;
static constexpr std::uint32_t    kFamiliarClassId   = 2202206;
static constexpr std::uint32_t    kFamiliarNameId    = 3202206;
static constexpr std::string_view kFamiliarClassName = "ScalelizardFireQuestCom0g1";

// Pool 87 spawns the companion under the band's first class; the script swaps
// in the player's own class. The sentry is the first imperial slot.
static bahamut::map::MobSpawnPoints GroveBattleSpawnPoints()
{
    bahamut::map::MapContentBattleSpawnPoint companion;
    companion.zoneId          = kGroveZoneId;
    companion.contentAreaName = std::string(kGroveAreaName);
    companion.battleNpcId     = kGroveCompanionBnpcId;
    companion.battleNpcPoolId = 87;
    companion.actorClassId    = 1070001;
    companion.uniqueId        = "Path_Companion";
    companion.position        = bahamut::map::CharacterPosition{ 1879.470, 34.153, -1018.649, 1.392 };
    companion.isHostile       = false;
    companion.hp              = 1200;
    companion.level           = 22;

    bahamut::map::MapContentBattleSpawnPoint sentry;
    sentry.zoneId          = kGroveZoneId;
    sentry.contentAreaName = std::string(kGroveAreaName);
    sentry.battleNpcId     = kGroveSentryBnpcId;
    sentry.battleNpcPoolId = 83;
    sentry.actorClassId    = 2280004;
    sentry.uniqueId        = "Man206_North_Retiarius_1";
    sentry.position        = bahamut::map::CharacterPosition{ 2045.685, 32.202, -1066.061, -2.886 };
    sentry.isHostile       = true;
    sentry.hp              = 700;
    sentry.level           = 22;

    bahamut::map::MapContentBattleSpawnPoint familiar;
    familiar.zoneId          = kFamiliarZoneId;
    familiar.contentAreaName = std::string(kFamiliarAreaName);
    familiar.battleNpcId     = kFamiliarBnpcId;
    familiar.battleNpcPoolId = 102;
    familiar.actorClassId    = kFamiliarClassId;
    familiar.uniqueId        = "Com0g1_Drake_Familiar";
    familiar.position        = bahamut::map::CharacterPosition{ 1199.652, 0.076, 1091.056, -1.714 };
    familiar.isHostile       = true;
    familiar.hp              = 2650;
    familiar.level           = 19;
    familiar.classPath       = "/Chara/Npc/Monster/Scalelizard/ScalelizardFireQuestCom0g1";
    familiar.displayNameId   = kFamiliarNameId;
    familiar.propertyFlags   = 23;
    familiar.eventConditions.emplace();
    familiar.eventConditions->noticeEventConditions.push_back({ 0, 1, "noticeEvent" });

    return bahamut::map::MobSpawnPoints({ companion, sentry, familiar });
}

static bahamut::map::CharacterAppearance MakeGroveSnpcGraphicRow(
    std::uint32_t baseId,
    std::uint32_t modelId)
{
    bahamut::map::CharacterAppearance appearance;
    appearance.baseId           = baseId;
    appearance.modelId          = modelId;
    appearance.appearanceIds[1] = 0x04000021U;
    return appearance;
}

static bahamut::map::MapLuaRuntimeAction MakeGroveBattleSpawn(
    std::uint32_t    battleNpcId,
    std::uint32_t    classOverride,
    std::string_view displayName)
{
    bahamut::map::MapLuaRuntimeAction               action;
    const bahamut::map::MobSpawnPoints              spawnPoints = GroveBattleSpawnPoints();
    const bahamut::map::MapContentBattleSpawnPoint* spawnPoint =
        spawnPoints.FindByBattleNpcId(battleNpcId);
    if (spawnPoint == nullptr)
    {
        return action;
    }

    action.kind             = bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnBattleNpc;
    action.contentAreaId    = 0;
    action.hasContentAreaId = true;
    action.battleNpcId      = spawnPoint->battleNpcId;
    action.battleNpcPoolId  = spawnPoint->battleNpcPoolId;
    action.actorId          = bahamut::map::MakeContentBattleNpcActorId(
        spawnPoint->zoneId, 0, spawnPoint->battleNpcId);
    action.contentActorClassId       = spawnPoint->actorClassId;
    action.contentActorUniqueId      = spawnPoint->uniqueId;
    action.contentActorPosition      = spawnPoint->position;
    action.contentActorClassOverride = classOverride;
    action.contentActorDisplayName   = std::string(displayName);
    return action;
}

// Logs 0x100 in and seeds the content area the spawn actions target, the grove
// unless named.
static bahamut::map::MapSession* PrimeGroveContentSession(
    bahamut::map::MapRuntime& runtime,
    std::uint32_t             zoneId   = kGroveZoneId,
    std::string_view          areaName = kGroveAreaName)
{
    PrimeLoggedInRuntime(runtime);

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    if (session == nullptr || !session->character.has_value())
    {
        return nullptr;
    }

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = 0;
    contentArea.ownerSessionId  = 0x100;
    contentArea.starterActorId  = session->character->id;
    contentArea.parentZoneId    = zoneId;
    contentArea.privateAreaType = 1;
    contentArea.areaName        = std::string(areaName);
    contentArea.directorActorId = bahamut::map::MakeDirectorActorId(zoneId, 0);
    session->contentAreas.push_back(std::move(contentArea));
    return session;
}

static bahamut::map::MapRuntimeResult RunGroveEventActions(
    bahamut::map::MapRuntime&                      runtime,
    FakeMapLuaRuntime&                             luaRuntime,
    std::vector<bahamut::map::MapLuaRuntimeAction> actions)
{
    luaRuntime.eventRuntimeActions = std::move(actions);
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x200, kEventOwnerActorId, 0x400, 0x500, 2, "talkDefault", { 0x0F });
    if (!eventStart.has_value())
    {
        bahamut::map::MapRuntimeResult failed;
        failed.error = bahamut::map::MapRuntimeError::PacketBuildFailed;
        return failed;
    }
    return ProcessClientPacket(runtime, *eventStart);
}

// A fighting companion spawns through spawnBattleNpcById under the player's own
// class and nickname, and streams as a FighterAlly battle NPC.
TEST_CASE("Content battle spawn companion override streams a named ally", "[map][map-runtime-content]")
{
    constexpr std::uint32_t kGraphicModelId  = 53;
    constexpr std::size_t   kAppearanceSlot  = 1;
    constexpr std::uint32_t kAppearanceValue = 0x04000021U;
    constexpr std::size_t   kClassNameOffset = 0x24;
    constexpr std::size_t   kNameIdOffset    = 0x00;
    constexpr std::size_t   kNameOffset      = 0x04;
    constexpr std::size_t   kTalkNameOffset  = 0x02;

    const std::uint32_t companionActorId =
        bahamut::map::MakeContentBattleNpcActorId(kGroveZoneId, 0, kGroveCompanionBnpcId);

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(kGroveZoneId));
    bahamut::map::ZoneRegistry zoneRegistry;
    (void)zoneRegistry.AddZone(MakeZone(kGroveZoneId, "fst0Field02"));

    {
        FakeMapLuaRuntime              luaRuntime;
        bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
        runtime.SetMobSpawnPoints(GroveBattleSpawnPoints());
        runtime.SetBattleNpcAppearances(
            { { kGroveCompanionOverride, MakeGroveSnpcGraphicRow(7U, kGraphicModelId) } });

        bahamut::map::MapSession* session = PrimeGroveContentSession(runtime);
        BAHAMUT_REQUIRE(session != nullptr, "companion override session should prime");

        const bahamut::map::MapRuntimeResult spawnResult = RunGroveEventActions(
            runtime,
            luaRuntime,
            { MakeGroveBattleSpawn(kGroveCompanionBnpcId, kGroveCompanionOverride, "Oof") });
        session = runtime.Sessions().GetSession(0x100);
        BAHAMUT_REQUIRE(spawnResult.Succeeded(), "companion override spawn should apply");
        BAHAMUT_REQUIRE((session != nullptr && session->contentAreas.size() == 1 && session->contentAreas[0].spawnedActors.size() == 1), "companion override spawn should add one roster row");

        const bahamut::map::MapContentActorState companion = session->contentAreas[0].spawnedActors[0];
        const bahamut::map::MobState*            mob       = runtime.Mobs().Get(companionActorId);
        BAHAMUT_REQUIRE((companion.actorId == companionActorId && companion.actorClassId == kGroveCompanionOverride), "the roster row should carry the override class, not the pool's");
        BAHAMUT_REQUIRE(companion.customDisplayName == "Oof", "the roster row should carry the display name the script passed");
        BAHAMUT_REQUIRE((companion.isBattleNpc && !companion.isHostile), "the companion should be an allied battle NPC");
        BAHAMUT_REQUIRE((companion.classPath == "/chara/npc/monster/fighter/FighterAllyOpeningAttacker" && companion.className == "FighterAllyOpeningAttacker"), "a battle NPC in the companion band should resolve the FighterAlly record");
        BAHAMUT_REQUIRE((mob != nullptr && mob->classId == kGroveCompanionOverride), "the mob row should carry the override class");

        session->character->currentPrivateArea     = std::string(kGroveAreaName);
        session->character->currentPrivateAreaType = 1;
        std::optional<bahamut::protocol::SubPacket> move =
            BuildPositionUpdatePacket(0x100, 1882.422F, 34.153F, -1018.115F, 1.392F, 2);
        BAHAMUT_REQUIRE(move.has_value(), "companion override move packet should build");

        const bahamut::map::MapRuntimeResult streamResult = ProcessClientPacket(runtime, *move);
        BAHAMUT_REQUIRE(streamResult.Succeeded(), "companion override stream tick should process");
        BAHAMUT_REQUIRE(ContainsAddActorFromSource(streamResult.clientSends, companionActorId), "the content stream should ship the companion");

        const bahamut::protocol::SubPacket* instantiate = nullptr;
        const bahamut::protocol::SubPacket* actorName   = nullptr;
        const bahamut::protocol::SubPacket* appearance  = nullptr;
        bool                                talkDefault = false;
        for (const bahamut::protocol::SubPacket& packet : streamResult.clientSends)
        {
            if (packet.header.sourceId != companionActorId)
            {
                continue;
            }
            if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::ActorInstantiate))
            {
                instantiate = &packet;
            }
            else if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetTalkEventCondition))
            {
                talkDefault = talkDefault || PayloadMatchesString(packet, kTalkNameOffset, "talkDefault");
            }
            else if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetDisplayName))
            {
                actorName = &packet;
            }
            else if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorAppearance))
            {
                appearance = &packet;
            }
        }
        const std::optional<std::uint32_t> slot = FindSetActorAppearanceSlotFromSource(
            streamResult.clientSends,
            companionActorId,
            kAppearanceSlot);

        BAHAMUT_REQUIRE((instantiate != nullptr && PayloadMatchesString(*instantiate, kClassNameOffset, "FighterAllyOpeningAttacker")), "the companion should instantiate as FighterAllyOpeningAttacker");
        BAHAMUT_REQUIRE((actorName != nullptr && ReadUInt32At(actorName->payload, kNameIdOffset) == bahamut::protocol::map::kSetDisplayNameCustomNameId && PayloadMatchesString(*actorName, kNameOffset, "Oof")), "the companion name packet should carry the custom name id and the nickname");
        BAHAMUT_REQUIRE((appearance != nullptr && ReadUInt32At(appearance->payload, 0x00) == kGraphicModelId), "the companion should stream the override class's graphic row model");
        BAHAMUT_REQUIRE((slot.has_value() && *slot == kAppearanceValue), "the companion should stream the override class's graphic row appearance ids");
        BAHAMUT_REQUIRE(talkDefault, "the companion should stream a talkDefault SetTalkEventCondition");
    }

    // 2280004 is an imperial class outside the companion band.
    FakeMapLuaRuntime              luaRuntime;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(GroveBattleSpawnPoints());
    bahamut::map::MapSession* session = PrimeGroveContentSession(runtime);
    BAHAMUT_REQUIRE(session != nullptr, "out-of-band override session should prime");

    const bahamut::map::MapRuntimeResult rejected = RunGroveEventActions(
        runtime,
        luaRuntime,
        { MakeGroveBattleSpawn(kGroveCompanionBnpcId, 2280004, "Oof") });
    session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(!rejected.Succeeded(), "an out-of-band override should fail the spawn");
    BAHAMUT_REQUIRE(rejected.luaRuntimeStatus.message.rfind("failed to apply Lua runtime action ContentAreaSpawnBattleNpc", 0) == 0, "an out-of-band override should report the battle spawn action");
    BAHAMUT_REQUIRE((session != nullptr && session->contentAreas.size() == 1 && session->contentAreas[0].spawnedActors.empty()), "an out-of-band override should add no roster row");
    BAHAMUT_REQUIRE(runtime.Mobs().Get(companionActorId) == nullptr, "an out-of-band override should create no mob row");
}

// A script-supplied level replaces the spawn row's, on both the roster row and the mob.
TEST_CASE("Content battle spawn level override replaces the row level", "[map][map-runtime-content]")
{
    constexpr std::uint16_t kScriptLevel = 7;

    const std::uint32_t companionActorId =
        bahamut::map::MakeContentBattleNpcActorId(kGroveZoneId, 0, kGroveCompanionBnpcId);

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(kGroveZoneId));
    bahamut::map::ZoneRegistry zoneRegistry;
    (void)zoneRegistry.AddZone(MakeZone(kGroveZoneId, "fst0Field02"));

    std::uint16_t rowLevel = 0;
    for (const std::uint16_t levelOverride : { std::uint16_t{ 0 }, kScriptLevel })
    {
        FakeMapLuaRuntime              luaRuntime;
        bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
        runtime.SetMobSpawnPoints(GroveBattleSpawnPoints());
        bahamut::map::MapSession* session = PrimeGroveContentSession(runtime);
        BAHAMUT_REQUIRE(session != nullptr, "level override session should prime");

        bahamut::map::MapLuaRuntimeAction spawn      = MakeGroveBattleSpawn(kGroveCompanionBnpcId, 0, "");
        spawn.contentActorLevelOverride              = levelOverride;
        const bahamut::map::MapRuntimeResult applied = RunGroveEventActions(runtime, luaRuntime, { spawn });
        session                                      = runtime.Sessions().GetSession(0x100);
        BAHAMUT_REQUIRE(applied.Succeeded(), "level override spawn should apply");
        BAHAMUT_REQUIRE((session != nullptr && session->contentAreas[0].spawnedActors.size() == 1), "level override spawn should add one roster row");

        const bahamut::map::MobState* mob = runtime.Mobs().Get(companionActorId);
        const std::uint16_t           got = session->contentAreas[0].spawnedActors[0].level;
        BAHAMUT_REQUIRE((mob != nullptr && mob->level == got), "the mob row should carry the roster row's level");
        if (levelOverride == 0)
        {
            rowLevel = got;
        }
        else
        {
            BAHAMUT_REQUIRE(rowLevel != kScriptLevel, "the fixture row must not already sit at the override level");
            BAHAMUT_REQUIRE(got == kScriptLevel, "the override should replace the spawn row's level");
        }
    }
}

// True when the sends spawn the familiar from its catalog row: an AddActor, an
// instantiate under the actor class's own name and the class's display name.
static bool ShipsCatalogFamiliar(
    const std::vector<bahamut::protocol::SubPacket>& sends,
    std::uint32_t                                    familiarActorId)
{
    constexpr std::size_t kClassNameOffset = 0x24;
    constexpr std::size_t kNameIdOffset    = 0x00;

    bool instantiate = false;
    bool name        = false;
    for (const bahamut::protocol::SubPacket& packet : sends)
    {
        if (packet.header.sourceId != familiarActorId)
        {
            continue;
        }
        instantiate = instantiate ||
                      (HasOpcode(packet, bahamut::protocol::MapServerOpcode::ActorInstantiate) &&
                       PayloadMatchesString(packet, kClassNameOffset, kFamiliarClassName));
        name        = name || (HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetDisplayName) &&
                               ReadUInt32At(packet.payload, kNameIdOffset) == kFamiliarNameId);
    }
    return ContainsAddActorFromSource(sends, familiarActorId) && instantiate && name;
}

// A content zone change into the owner's area 0, which spawns its actors.
static bahamut::map::MapLuaRuntimeAction MakeOwnerContentZoneChange(
    const bahamut::map::CharacterPosition& destination)
{
    bahamut::map::MapLuaRuntimeAction action;
    action.kind                = bahamut::map::MapLuaRuntimeActionKind::WorldManagerDoZoneChangeContent;
    action.actorId             = 0x100;
    action.contentAreaId       = 0;
    action.hasContentAreaId    = true;
    action.spawnType           = 16;
    action.destinationPosition = destination;
    return action;
}

[[nodiscard]] static bool Streamed(const bahamut::map::MapSession& session, std::uint32_t actorId)
{
    return std::find(session.streamedActorIds.begin(), session.streamedActorIds.end(), actorId) !=
           session.streamedActorIds.end();
}

// A content area without curated spawn data spawns its catalog battle NPC for
// the owner, from the actor class row, on the owner's next move.
TEST_CASE("A catalog content mob streams to its owner on a move", "[map][content][database][map-runtime-content]")
{
    const std::uint32_t familiarActorId =
        bahamut::map::MakeContentBattleNpcActorId(kFamiliarZoneId, 0, kFamiliarBnpcId);

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(kFamiliarZoneId));
    bahamut::map::ZoneRegistry zoneRegistry;
    (void)zoneRegistry.AddZone(MakeZone(kFamiliarZoneId, "fst0Field05"));
    FakeMapLuaRuntime              luaRuntime;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(GroveBattleSpawnPoints());

    bahamut::map::MapSession* session = PrimeGroveContentSession(runtime, kFamiliarZoneId, kFamiliarAreaName);
    REQUIRE(session != nullptr);
    const bahamut::map::MapRuntimeResult spawnResult = RunGroveEventActions(
        runtime,
        luaRuntime,
        { MakeGroveBattleSpawn(kFamiliarBnpcId, 0, "") });
    REQUIRE(spawnResult.Succeeded());
    session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    REQUIRE(session->contentAreas.size() == 1);
    REQUIRE(session->contentAreas[0].spawnedActors.size() == 1);

    const bahamut::map::MapContentActorState& familiar = session->contentAreas[0].spawnedActors[0];
    CHECK(familiar.actorId == familiarActorId);
    CHECK(familiar.classPath == "/chara/npc/monster/scalelizard/ScalelizardFireQuestCom0g1");
    CHECK(familiar.className == kFamiliarClassName);
    REQUIRE(familiar.eventConditions.has_value());
    CHECK(familiar.eventConditions->noticeEventConditions.size() == 1);

    session->character->currentPrivateArea       = std::string(kFamiliarAreaName);
    session->character->currentPrivateAreaType   = 1;
    session->character->currentContentInstanceId = bahamut::map::ContentInstanceIdOf(session->contentAreas[0]);
    const std::optional<bahamut::protocol::SubPacket> move =
        BuildPositionUpdatePacket(0x100, 1195.693F, 0.076F, 1090.484F, 1.428F, 2);
    REQUIRE(move.has_value());

    const bahamut::map::MapRuntimeResult streamResult = ProcessClientPacket(runtime, *move);
    REQUIRE(streamResult.Succeeded());
    CHECK(ShipsCatalogFamiliar(streamResult.clientSends, familiarActorId));
    session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    CHECK(Streamed(*session, familiarActorId));

    // The next move finds it already streamed.
    const bahamut::map::MapRuntimeResult again = ProcessClientPacket(runtime, *move);
    REQUIRE(again.Succeeded());
    CHECK_FALSE(ContainsAddActorFromSource(again.clientSends, familiarActorId));
}

TEST_CASE("A catalog content mob spawns on a forced zone-in into its area", "[map][content][database][map-runtime-content]")
{
    const std::uint32_t familiarActorId =
        bahamut::map::MakeContentBattleNpcActorId(kFamiliarZoneId, 0, kFamiliarBnpcId);

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(kFamiliarZoneId));
    bahamut::map::ZoneRegistry zoneRegistry;
    (void)zoneRegistry.AddZone(MakeZone(kFamiliarZoneId, "fst0Field05"));
    FakeMapLuaRuntime              luaRuntime;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(GroveBattleSpawnPoints());

    const auto primedContentSession = PrimeGroveContentSession(runtime, kFamiliarZoneId, kFamiliarAreaName);
    REQUIRE(primedContentSession != nullptr);
    const bahamut::map::MapRuntimeResult entered = RunGroveEventActions(
        runtime,
        luaRuntime,
        { MakeGroveBattleSpawn(kFamiliarBnpcId, 0, ""),
          MakeOwnerContentZoneChange({ 1195.693, 0.076, 1090.484, 1.428 }) });
    INFO(entered.luaRuntimeStatus.message);
    REQUIRE(entered.Succeeded());
    CHECK(ShipsCatalogFamiliar(entered.zoneInClientSends, familiarActorId));
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    CHECK(session->character->currentContentInstanceId == bahamut::map::ContentInstanceIdOf(session->contentAreas[0]));
    CHECK(Streamed(*session, familiarActorId));
}

// A session admitted into the owner's area sees its catalog mob on its own move,
// and its own tracking set records it. Matching instance stamps alone show nothing.
TEST_CASE("A catalog content mob streams to an admitted participant only", "[map][content][database][map-runtime-content]")
{
    constexpr std::uint32_t kSecond = 0x200;
    const std::uint32_t     familiarActorId =
        bahamut::map::MakeContentBattleNpcActorId(kFamiliarZoneId, 0, kFamiliarBnpcId);

    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(MakeCharacter(kFamiliarZoneId)));
    bahamut::map::ZoneRegistry zoneRegistry;
    (void)zoneRegistry.AddZone(MakeZone(kFamiliarZoneId, "fst0Field05"));
    FakeMapLuaRuntime              luaRuntime;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(GroveBattleSpawnPoints());

    const auto primedContentSession = PrimeGroveContentSession(runtime, kFamiliarZoneId, kFamiliarAreaName);
    REQUIRE(primedContentSession != nullptr);
    REQUIRE(RunGroveEventActions(runtime, luaRuntime, { MakeGroveBattleSpawn(kFamiliarBnpcId, 0, "") }).Succeeded());
    PrimeSecondSession(characterFixtures, runtime, kSecond);

    bahamut::map::MapSession* owner = runtime.Sessions().GetSession(0x100);
    bahamut::map::MapSession* other = runtime.Sessions().GetSession(kSecond);
    REQUIRE(owner != nullptr);
    REQUIRE(other != nullptr);
    REQUIRE(other->character.has_value());
    REQUIRE(owner->contentAreas.size() == 1);
    other->character->currentPrivateArea       = std::string(kFamiliarAreaName);
    other->character->currentPrivateAreaType   = 1;
    other->character->currentContentInstanceId = bahamut::map::ContentInstanceIdOf(owner->contentAreas[0]);

    const std::optional<bahamut::protocol::SubPacket> move =
        BuildPositionUpdatePacket(kSecond, 1195.693F, 0.076F, 1090.484F, 1.428F, 2);
    REQUIRE(move.has_value());

    // A session that was never admitted gets nothing from matching stamps.
    const bahamut::map::MapRuntimeResult stranger = ProcessClientPacket(runtime, *move);
    REQUIRE(stranger.Succeeded());
    CHECK_FALSE(ContainsAddActorFromSource(stranger.clientSends, familiarActorId));
    other = runtime.Sessions().GetSession(kSecond);
    REQUIRE(other != nullptr);
    CHECK_FALSE(Streamed(*other, familiarActorId));

    owner = runtime.Sessions().GetSession(0x100);
    REQUIRE(owner != nullptr);
    bahamut::map::MapContentAreaState& area = owner->contentAreas[0];
    other->contentParticipation             = bahamut::map::MapContentParticipation{
        0x100, owner->registrationGeneration, area.contentAreaId, area.registrationGeneration, area.directorActorId
    };
    area.participants.push_back(bahamut::map::MapContentParticipant{
        kSecond, other->registrationGeneration, other->worldRegistrationGeneration, kFamiliarZoneId, {} });

    const bahamut::map::MapRuntimeResult streamResult = ProcessClientPacket(runtime, *move);
    REQUIRE(streamResult.Succeeded());
    CHECK(ShipsCatalogFamiliar(streamResult.clientSends, familiarActorId));
    other = runtime.Sessions().GetSession(kSecond);
    owner = runtime.Sessions().GetSession(0x100);
    REQUIRE(other != nullptr);
    REQUIRE(owner != nullptr);
    CHECK(Streamed(*other, familiarActorId));
    CHECK_FALSE(Streamed(*owner, familiarActorId));

    // Another instance of the same area shows nothing.
    other->character->currentContentInstanceId += 1;
    other->streamedActorIds.clear();
    const bahamut::map::MapRuntimeResult elsewhere = ProcessClientPacket(runtime, *move);
    REQUIRE(elsewhere.Succeeded());
    CHECK_FALSE(ContainsAddActorFromSource(elsewhere.clientSends, familiarActorId));
}

// An actor its area has no spawn record for is left out of the zone-in spawn;
// the rest of the area still spawns.
TEST_CASE("A content actor without spawn data does not abort the zone-in", "[map][content][database][map-runtime-content]")
{
    const std::uint32_t sentryActorId =
        bahamut::map::MakeContentBattleNpcActorId(kGroveZoneId, 0, kGroveSentryBnpcId);
    const std::uint32_t strayActorId =
        bahamut::map::MakeContentBattleNpcActorId(kGroveZoneId, 0, 151099);

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(kGroveZoneId));
    bahamut::map::ZoneRegistry zoneRegistry;
    (void)zoneRegistry.AddZone(MakeZone(kGroveZoneId, "fst0Field02"));
    FakeMapLuaRuntime              luaRuntime;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(GroveBattleSpawnPoints());

    bahamut::map::MapSession* session = PrimeGroveContentSession(runtime);
    REQUIRE(session != nullptr);
    // Populace 1000001 has no record in the grove's roster.
    bahamut::map::MapContentActorState stray;
    stray.contentAreaId = 0;
    stray.actorNumber   = 99;
    stray.actorId       = strayActorId;
    stray.actorClassId  = 1000001;
    stray.uniqueId      = "Grove_Stray";
    stray.position      = bahamut::map::CharacterPosition{ 1880.0, 34.153, -1018.0, 0.0 };
    session->contentAreas[0].spawnedActors.push_back(stray);

    const bahamut::map::MapRuntimeResult entered = RunGroveEventActions(
        runtime,
        luaRuntime,
        { MakeGroveBattleSpawn(kGroveSentryBnpcId, 0, ""),
          MakeOwnerContentZoneChange({ 1879.470, 34.153, -1018.649, 1.392 }) });
    INFO(entered.luaRuntimeStatus.message);
    REQUIRE(entered.Succeeded());
    CHECK(ContainsAddActorFromSource(entered.zoneInClientSends, sentryActorId));
    CHECK_FALSE(ContainsAddActorFromSource(entered.zoneInClientSends, strayActorId));
}

// Graphic values are the actor_class_graphic.main_hand cells of rows 1070049
// (walnut wand, weapon family 316) and 1070017 (battle fork, family 161).
TEST_CASE("Content battle spawn companion behavior binds class lists", "[map][map-runtime-content]")
{
    constexpr std::uint32_t kWandOverride  = 1070049;
    constexpr std::uint32_t kForkOverride  = 1070017;
    constexpr std::uint32_t kBlankOverride = 1070108;
    constexpr std::uint32_t kWandGraphic   = 331351042U;
    constexpr std::uint32_t kForkGraphic   = 168823828U;
    constexpr std::uint32_t kConjurerList  = 7023U;
    constexpr std::uint32_t kLancerList    = 7008U;

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(kGroveZoneId));
    bahamut::map::ZoneRegistry zoneRegistry;
    (void)zoneRegistry.AddZone(MakeZone(kGroveZoneId, "fst0Field02"));
    const std::uint32_t companionActorId =
        bahamut::map::MakeContentBattleNpcActorId(kGroveZoneId, 0, kGroveCompanionBnpcId);

    struct BehaviorCase
    {
        std::string_view label;
        std::uint32_t    classOverride;
        std::uint32_t    mainHand;
        bool             seedLists;
        std::uint32_t    spellListId;
        std::uint32_t    skillListId;
        bool             caster;
    };

    const BehaviorCase cases[] = {
        { "wand", kWandOverride, kWandGraphic, true, kConjurerList, 0U, true },
        { "fork", kForkOverride, kForkGraphic, true, 0U, kLancerList, false },
        { "blank preset", kBlankOverride, 0U, true, 0U, 0U, false },
        { "wand without a seeded list", kWandOverride, kWandGraphic, false, 0U, 0U, false },
    };

    for (const BehaviorCase& behaviorCase : cases)
    {
        FakeMapLuaRuntime              luaRuntime;
        bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
        runtime.SetMobSpawnPoints(GroveBattleSpawnPoints());
        bahamut::map::CharacterAppearance row = MakeGroveSnpcGraphicRow(7U, 53U);
        row.appearanceIds[static_cast<std::size_t>(bahamut::map::CharacterAppearanceSlot::MainHand)] =
            behaviorCase.mainHand;
        runtime.SetBattleNpcAppearances({ { behaviorCase.classOverride, row } });
        if (behaviorCase.seedLists)
        {
            bahamut::map::MobSpellListCatalog spells;
            spells.Add(kConjurerList, 27355U);
            runtime.SetMobSpellLists(std::move(spells));
            bahamut::map::MobSkillListCatalog skills;
            skills.Add(kLancerList, 27757U);
            runtime.SetMobSkillLists(std::move(skills));
        }

        const std::string         prefix  = "companion behavior (" + std::string(behaviorCase.label) + "): ";
        bahamut::map::MapSession* session = PrimeGroveContentSession(runtime);
        BAHAMUT_REQUIRE(session != nullptr, prefix + "session should prime");

        const bahamut::map::MapRuntimeResult spawnResult = RunGroveEventActions(
            runtime,
            luaRuntime,
            { MakeGroveBattleSpawn(kGroveCompanionBnpcId, behaviorCase.classOverride, "Oof") });
        const bahamut::map::MobState* mob = runtime.Mobs().Get(companionActorId);
        BAHAMUT_REQUIRE((spawnResult.Succeeded() && mob != nullptr), prefix + "spawn should apply");
        BAHAMUT_REQUIRE((mob->spellListId == behaviorCase.spellListId && mob->skillListId == behaviorCase.skillListId && mob->isCaster == behaviorCase.caster), prefix + "the spawn should bind the behavior list and caster flag");
    }
}

// The companion fights through its mob row: engage seeds its enmity, a
// release drops it from one sentry's table, and MINIMUM_HP_LOCK keeps it alive.
TEST_CASE("Content actor engage seeds companion enmity", "[map][map-runtime-content]")
{
    const std::uint32_t companionActorId =
        bahamut::map::MakeContentBattleNpcActorId(kGroveZoneId, 0, kGroveCompanionBnpcId);
    const std::uint32_t sentryActorId =
        bahamut::map::MakeContentBattleNpcActorId(kGroveZoneId, 0, kGroveSentryBnpcId);

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(kGroveZoneId));
    bahamut::map::ZoneRegistry zoneRegistry;
    (void)zoneRegistry.AddZone(MakeZone(kGroveZoneId, "fst0Field02"));
    FakeMapLuaRuntime              luaRuntime;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(GroveBattleSpawnPoints());

    bahamut::map::MapSession* session = PrimeGroveContentSession(runtime);
    BAHAMUT_REQUIRE(session != nullptr, "companion enmity session should prime");
    const std::uint32_t playerActorId = session->character->id;

    BAHAMUT_REQUIRE(RunGroveEventActions(runtime, luaRuntime, { MakeGroveBattleSpawn(kGroveCompanionBnpcId, kGroveCompanionOverride, "Oof"), MakeGroveBattleSpawn(kGroveSentryBnpcId, 0, "") }).Succeeded(), "companion enmity spawns should apply");

    const auto engage = [](std::uint32_t actorId, std::uint32_t targetActorId)
    {
        bahamut::map::MapLuaRuntimeAction action;
        action.kind          = bahamut::map::MapLuaRuntimeActionKind::ContentActorEngage;
        action.actorId       = actorId;
        action.targetActorId = targetActorId;
        return action;
    };

    BAHAMUT_REQUIRE(RunGroveEventActions(runtime, luaRuntime, { engage(companionActorId, sentryActorId), engage(sentryActorId, playerActorId), engage(sentryActorId, companionActorId) }).Succeeded(), "companion enmity engages should apply");

    const bahamut::map::MobState* companion = runtime.Mobs().Get(companionActorId);
    const bahamut::map::MobState* sentry    = runtime.Mobs().Get(sentryActorId);
    BAHAMUT_REQUIRE((companion != nullptr && companion->enmity.TopTarget() == sentryActorId), "engaging the companion on a sentry should make the sentry its top target");
    BAHAMUT_REQUIRE((sentry != nullptr && sentry->enmity.Size() == 2), "the sentry should hold enmity on both the player and the companion");

    bahamut::map::MapLuaRuntimeAction removeEnmity;
    removeEnmity.kind          = bahamut::map::MapLuaRuntimeActionKind::ContentActorRemoveEnmity;
    removeEnmity.actorId       = sentryActorId;
    removeEnmity.targetActorId = companionActorId;
    BAHAMUT_REQUIRE(RunGroveEventActions(runtime, luaRuntime, { removeEnmity }).Succeeded(), "removeEnmity should apply");

    sentry = runtime.Mobs().Get(sentryActorId);
    BAHAMUT_REQUIRE((sentry != nullptr && sentry->enmity.Size() == 1 && !sentry->enmity.EnmityForEntity(companionActorId).has_value()), "removeEnmity should drop the companion's entry from the sentry");
    BAHAMUT_REQUIRE((sentry != nullptr && sentry->enmity.EnmityForEntity(playerActorId).has_value()), "removeEnmity should leave the player's entry on the sentry");

    bahamut::map::MapLuaRuntimeAction clearEnmity;
    clearEnmity.kind    = bahamut::map::MapLuaRuntimeActionKind::ContentActorClearEnmity;
    clearEnmity.actorId = sentryActorId;

    bahamut::map::MapLuaRuntimeAction hpLock;
    hpLock.kind          = bahamut::map::MapLuaRuntimeActionKind::ContentActorSetMod;
    hpLock.actorId       = companionActorId;
    hpLock.modifierId    = bahamut::kMinimumHpLockModifierId;
    hpLock.modifierValue = 1;

    BAHAMUT_REQUIRE(RunGroveEventActions(runtime, luaRuntime, { clearEnmity, hpLock }).Succeeded(), "clearEnmity and the hp lock should apply");

    const bahamut::map::MapMobDamageResult overkill =
        runtime.DamageMob(companionActorId, sentryActorId, 9999);
    sentry    = runtime.Mobs().Get(sentryActorId);
    companion = runtime.Mobs().Get(companionActorId);

    BAHAMUT_REQUIRE((sentry != nullptr && sentry->enmity.Size() == 0), "clearEnmity should empty the sentry's enmity table");
    BAHAMUT_REQUIRE(overkill.Succeeded(), "damaging the locked companion should succeed");
    BAHAMUT_REQUIRE((companion != nullptr && companion->minimumHpLock && companion->hp == 1), "MINIMUM_HP_LOCK should floor the companion at 1 HP");
    BAHAMUT_REQUIRE((companion != nullptr && companion->currentAIState != bahamut::map::MobAIState::Dead), "a locked companion should never enter the Dead state");
}

static std::filesystem::path ContentQuestTransitionScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" /
           "map_runtime_content_quest_transition";
}

// A content onUpdate dispatches with no event provenance, so a transition it
// records with cause 'immediate' applies: the man300 briefing's 25 -> 30 move.
TEST_CASE("Content OnUpdate applies an immediate quest transition", "[map][map-runtime-content]")
{
    constexpr std::uint32_t kQuestId   = 110015;
    constexpr std::uint16_t kQuestSlot = 0;

    bahamut::map::CharacterCore character = MakeCharacter();
    character.scenarioQuests.push_back({ kQuestSlot, kQuestId, "{}", 0, 25 });
    character.vars.push_back({ bahamut::map::BuildQuestProgVarName(kQuestId), 25, 0 });
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    characterInterface.db.onUpdate(std::string(bahamut::map::kSaveQuestTransitionVarSql), 1);

    bahamut::map::ZoneRegistry      zoneRegistry = MakeZoneRegistry();
    bahamut::lua::LuaHost           host(ContentQuestTransitionScriptsRoot());
    bahamut::map::LuaHostMapRuntime luaRuntime(host);
    bahamut::map::SeededMapRuntime  runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);
    BAHAMUT_REQUIRE(CompleteZoneIn(runtime, 0x100), "transition probe should finish zoning in");

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "transition probe session should log in");

    const std::uint32_t            directorActorId = bahamut::map::MakeDirectorActorId(session->zoneId, 0);
    bahamut::map::MapDirectorState director;
    director.directorId      = 0;
    director.actorId         = directorActorId;
    director.zoneId          = session->zoneId;
    director.scriptPath      = "Quest/QuestDirectorMan30001";
    director.hasContentGroup = true;
    session->directors.push_back(std::move(director));

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId                    = 0;
    contentArea.ownerSessionId                   = 0x100;
    contentArea.starterActorId                   = session->character->id;
    contentArea.parentZoneId                     = session->zoneId;
    contentArea.directorActorId                  = directorActorId;
    contentArea.areaName                         = "QuestTransitionProbe";
    contentArea.directorPath                     = "Quest/QuestDirectorMan30001";
    session->character->currentPrivateArea       = contentArea.areaName;
    session->character->currentPrivateAreaType   = contentArea.privateAreaType;
    session->character->currentContentInstanceId = bahamut::map::ContentInstanceIdOf(contentArea);
    session->contentAreas.push_back(std::move(contentArea));
    static_cast<void>(runtime.DrainPendingSessionSends(0x100));

    runtime.TickContentUpdate(1000);
    const std::vector<bahamut::protocol::SubPacket> firstTick =
        runtime.DrainPendingSessionSends(0x100);

    const auto questPhase = [&runtime]() -> std::optional<std::uint32_t>
    {
        const bahamut::map::MapSession* current = runtime.Sessions().GetSession(0x100);
        if (current == nullptr || !current->character.has_value())
        {
            return std::nullopt;
        }
        for (const bahamut::map::CharacterScenarioQuest& quest : current->character->scenarioQuests)
        {
            if (quest.questId == kQuestId)
            {
                return quest.currentPhase;
            }
        }
        return std::nullopt;
    };
    const auto progValue = [&runtime]() -> std::optional<std::int32_t>
    {
        const bahamut::map::MapSession* current = runtime.Sessions().GetSession(0x100);
        if (current == nullptr || !current->character.has_value())
        {
            return std::nullopt;
        }
        const std::string progName = bahamut::map::BuildQuestProgVarName(kQuestId);
        for (const bahamut::map::CharacterVar& variable : current->character->vars)
        {
            if (variable.name == progName)
            {
                return variable.value;
            }
        }
        return std::nullopt;
    };

    const auto journal = std::find_if(
        firstTick.begin(),
        firstTick.end(),
        [](const bahamut::protocol::SubPacket& packet)
        {
            return HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorProperty) &&
                   packet.header.sourceId == 0x100;
        });
    const auto phaseMessage = std::find_if(
        firstTick.begin(),
        firstTick.end(),
        [](const bahamut::protocol::SubPacket& packet)
        {
            return HasOpcode(packet, bahamut::protocol::MapServerOpcode::GameMessageWithoutActor2);
        });
    BAHAMUT_REQUIRE(progValue() == 30, "the content tick should move the Prog from 25 to 30");
    BAHAMUT_REQUIRE(questPhase() == 30U, "the content tick should apply the journal phase");
    BAHAMUT_REQUIRE(SavedScenarioQuestCalls(characterInterface.db).size() == 1, "the content tick transition should persist once");
    {
        INFO("the content tick should send the journal update");
        REQUIRE(journal != firstTick.end());
        ExpectQuestJournalUpdatePacket(*journal, 0x100, kQuestSlot, bahamut::map::kCharacterScenarioQuestPrefix | kQuestId, "content tick transition journal");
    }
    {
        INFO("the content tick should send the phase message");
        REQUIRE(phaseMessage != firstTick.end());
        ExpectQuestGameMessagePacket(*phaseMessage, 25116, kQuestId, "content tick transition phase");
    }

    runtime.TickContentUpdate(2000);
    const std::vector<bahamut::protocol::SubPacket> secondTick =
        runtime.DrainPendingSessionSends(0x100);

    BAHAMUT_REQUIRE((progValue() == 30 && questPhase() == 30U), "a spent milestone should leave the quest where the first tick put it");
    BAHAMUT_REQUIRE(SavedScenarioQuestCalls(characterInterface.db).size() == 1, "a spent milestone should not persist again");
    BAHAMUT_REQUIRE(CountOpcode(secondTick, bahamut::protocol::MapServerOpcode::GameMessageWithoutActor2) == 0, "a spent milestone should send no second phase message");
}

// The area name resolves to QuestTransitionProbe, which has no onCreate, so
// only the explicit script's failing onCreate can make this create unwind.
TEST_CASE("A failing explicit content onCreate unwinds the real create", "[map][lua][content][map-runtime-content]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.vars.push_back({ "content_explicit_create_probe", 1, 0 });
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));

    bahamut::map::ZoneRegistry      zoneRegistry = MakeZoneRegistry();
    bahamut::lua::LuaHost           host(ContentQuestTransitionScriptsRoot());
    bahamut::map::LuaHostMapRuntime luaRuntime(host);
    bahamut::map::SeededMapRuntime  runtime(zoneRegistry, luaRuntime);

    const std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    REQUIRE(login.has_value());
    const std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    REQUIRE(bytes.has_value());

    const bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    CHECK_FALSE(result.Succeeded());
    CHECK(result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed);
    CHECK(result.luaRuntimeStatus.scriptPath == "instances/quests/Probe/ExplicitCreateFails");
    CHECK(result.luaRuntimeStatus.message.find("explicit content onCreate failed") != std::string::npos);
    REQUIRE(session != nullptr);
    CHECK(session->contentAreas.empty());
    CHECK(std::none_of(session->directors.begin(),
                       session->directors.end(),
                       [](const bahamut::map::MapDirectorState& director)
                       {
                           return director.scriptPath == "Quest/QuestDirectorMan30001";
                       }));
    CHECK(session->contentGroups.empty());
    CHECK(session->currentContentGroupId == 0);
}

// One simple-content run as plain values, so a case can compare it after other
// sessions allocate or the owner's session is replaced.
struct ContentRunRow
{
    std::uint32_t actorId                = 0;
    std::uint64_t registrationGeneration = 0;
};

struct ContentRunSnapshot
{
    std::uint32_t              sessionId           = 0;
    std::uint64_t              sessionRegistration = 0;
    std::uint64_t              worldRegistration   = 0;
    std::uint32_t              contentAreaId       = 0;
    std::uint64_t              areaRegistration    = 0;
    std::uint32_t              instanceSlot        = 0;
    std::uint32_t              directorActorId     = 0;
    std::uint64_t              eventWaitId         = 0;
    std::uint64_t              backgroundWaitId    = 0;
    std::vector<ContentRunRow> rows;
};

static ContentRunSnapshot CaptureContentRun(bahamut::map::MapRuntime& runtime, std::uint32_t sessionId)
{
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(sessionId);
    REQUIRE(session != nullptr);
    REQUIRE(session->contentAreas.size() == 1);
    const bahamut::map::MapContentAreaState& area = session->contentAreas.front();
    REQUIRE_FALSE(area.isFinished);

    ContentRunSnapshot run;
    run.sessionId           = sessionId;
    run.sessionRegistration = session->registrationGeneration;
    run.worldRegistration   = session->worldRegistrationGeneration;
    run.contentAreaId       = area.contentAreaId;
    run.areaRegistration    = area.registrationGeneration;
    run.instanceSlot        = area.instanceSlot;
    run.directorActorId     = area.directorActorId;
    run.eventWaitId         = session->eventCoroutineWait.has_value() ? session->eventCoroutineWait->coroutineId : 0;
    run.backgroundWaitId    = session->backgroundCoroutineWait.has_value() ? session->backgroundCoroutineWait->coroutineId : 0;
    for (const bahamut::map::MapContentActorState& actor : area.spawnedActors)
    {
        const bahamut::map::MobState* mob = runtime.Mobs().Get(actor.actorId);
        REQUIRE(mob != nullptr);
        REQUIRE(mob->owningSessionId == sessionId);
        REQUIRE(mob->owningContentAreaId == area.contentAreaId);
        run.rows.push_back({ actor.actorId, mob->registrationGeneration });
    }
    REQUIRE(run.rows.size() == 3);
    return run;
}

static void RequireContentRunIntact(bahamut::map::MapRuntime& runtime, const ContentRunSnapshot& run)
{
    INFO("content run of session " << run.sessionId);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(run.sessionId);
    REQUIRE(session != nullptr);
    CHECK(session->registrationGeneration == run.sessionRegistration);
    REQUIRE(session->contentAreas.size() == 1);
    const bahamut::map::MapContentAreaState& area = session->contentAreas.front();
    CHECK(area.contentAreaId == run.contentAreaId);
    CHECK(area.registrationGeneration == run.areaRegistration);
    CHECK(area.instanceSlot == run.instanceSlot);
    CHECK(area.directorActorId == run.directorActorId);
    CHECK_FALSE(area.isFinished);
    CHECK(area.spawnedActors.size() == run.rows.size());
    CHECK((session->eventCoroutineWait.has_value() ? session->eventCoroutineWait->coroutineId : 0) == run.eventWaitId);
    CHECK((session->backgroundCoroutineWait.has_value() ? session->backgroundCoroutineWait->coroutineId : 0) == run.backgroundWaitId);
    for (const ContentRunRow& row : run.rows)
    {
        INFO("roster actor " << row.actorId);
        const bahamut::map::MobState* mob = runtime.Mobs().Get(row.actorId);
        REQUIRE(mob != nullptr);
        CHECK(mob->registrationGeneration == row.registrationGeneration);
        CHECK(mob->owningSessionId == run.sessionId);
        CHECK(mob->owningContentAreaId == run.contentAreaId);
    }
}

static bool ContentRunsShareActorId(const ContentRunSnapshot& left, const ContentRunSnapshot& right)
{
    return std::any_of(
        left.rows.begin(),
        left.rows.end(),
        [&right](const ContentRunRow& row)
        {
            return std::any_of(
                right.rows.begin(),
                right.rows.end(),
                [&row](const ContentRunRow& other)
                {
                    return other.actorId == row.actorId;
                });
        });
}

// Replacement stops at the begin: a full login would run the fixture's content factory again.
static void DisposeContentOwner(bahamut::map::MapRuntime& runtime, std::uint32_t ownerId, bool replacement)
{
    const bahamut::map::MapSession* owner = runtime.Sessions().GetSession(ownerId);
    REQUIRE(owner != nullptr);
    if (replacement)
    {
        REQUIRE(runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ ownerId, true }).Succeeded());
        return;
    }
    bahamut::ipc::SessionEnd end;
    end.sessionId                   = ownerId;
    end.worldRegistrationGeneration = owner->worldRegistrationGeneration;
    REQUIRE(runtime.ProcessSessionEnd(end).Succeeded());
    REQUIRE(runtime.Sessions().GetSession(ownerId) == nullptr);
}

// A rejected disposal request must leave the live run and its slot reserved; the
// next owner's allocation is the slot oracle.
TEST_CASE("Normal content closure preserves rejected owners", "[map][content][map-runtime-content]")
{
    constexpr std::uint32_t kOwnerA = 0x100;
    constexpr std::uint32_t kOwnerB = 0x200;
    constexpr std::uint32_t kOwnerC = 0x300;

    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(MakeCharacter()));
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ 23001, kInstancedContentZoneId });
    FakeMapLuaRuntime          luaRuntime;
    ConfigureInstancedContentSpawnsOnLogin(
        luaRuntime,
        [](const bahamut::map::MapContentAreaState& area)
        {
            return area.instanceSlot;
        });
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    REQUIRE(LandInOwnedContentArea(runtime) != nullptr);
    const ContentRunSnapshot a = CaptureContentRun(runtime, kOwnerA);
    REQUIRE(a.instanceSlot == 0);

    SECTION("stale session end")
    {
        bahamut::ipc::SessionEnd end;
        end.sessionId                   = kOwnerA;
        end.worldRegistrationGeneration = a.worldRegistration + 1;
        static_cast<void>(runtime.ProcessSessionEnd(end));
    }
    SECTION("saving session end")
    {
        bahamut::map::MapSession* owner = runtime.Sessions().GetSession(kOwnerA);
        REQUIRE(owner != nullptr);
        owner->bazaarPurchaseSaving = true;
        bahamut::ipc::SessionEnd end;
        end.sessionId                   = kOwnerA;
        end.worldRegistrationGeneration = a.worldRegistration;
        CHECK(runtime.ProcessSessionEnd(end).error == bahamut::map::MapRuntimeError::CharacterSaveFailed);
        owner = runtime.Sessions().GetSession(kOwnerA);
        REQUIRE(owner != nullptr);
        owner->bazaarPurchaseSaving = false;
    }
    SECTION("saving session replacement")
    {
        bahamut::map::MapSession* owner = runtime.Sessions().GetSession(kOwnerA);
        REQUIRE(owner != nullptr);
        owner->bazaarPurchaseSaving = true;
        CHECK(runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ kOwnerA, true }).error == bahamut::map::MapRuntimeError::CharacterSaveFailed);
        owner = runtime.Sessions().GetSession(kOwnerA);
        REQUIRE(owner != nullptr);
        owner->bazaarPurchaseSaving = false;
    }
    RequireContentRunIntact(runtime, a);

    // B can only take slot 1 if the rejected request left A's slot reserved.
    PrimeSecondSession(characterFixtures, runtime, kOwnerB);
    const ContentRunSnapshot b = CaptureContentRun(runtime, kOwnerB);
    CHECK(b.instanceSlot == 1);
    CHECK_FALSE(ContentRunsShareActorId(a, b));
    RequireContentRunIntact(runtime, a);

    DisposeContentOwner(runtime, kOwnerA, false);
    PrimeSecondSession(characterFixtures, runtime, kOwnerC);
    const ContentRunSnapshot c = CaptureContentRun(runtime, kOwnerC);
    CHECK(c.instanceSlot == 0);
    CHECK_FALSE(ContentRunsShareActorId(b, c));
    RequireContentRunIntact(runtime, b);
}

TEST_CASE("Normal content closure protects reused resources", "[map][content][map-runtime-content]")
{
    constexpr std::uint32_t kOwnerA = 0x100;
    constexpr std::uint32_t kOwnerB = 0x200;
    constexpr std::uint32_t kOwnerC = 0x300;

    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(MakeCharacter()));
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ 23001, kInstancedContentZoneId });
    FakeMapLuaRuntime          luaRuntime;
    ConfigureInstancedContentSpawnsOnLogin(
        luaRuntime,
        [](const bahamut::map::MapContentAreaState& area)
        {
            return area.instanceSlot;
        });
    // The armed owner's area finishes on its next update; every other call keeps the spawns.
    std::uint32_t finishingOwner = 0;
    luaRuntime.contentRuntimeActionsFactory =
        [spawns = luaRuntime.contentRuntimeActionsFactory, &finishingOwner](
            const bahamut::map::MapSession& session,
            std::uint32_t                   contentAreaId,
            std::string_view                functionName)
    {
        if (functionName != "onUpdate" || session.sessionId != finishingOwner)
        {
            return spawns(session, contentAreaId, functionName);
        }
        bahamut::map::MapLuaRuntimeAction finished;
        finished.kind          = bahamut::map::MapLuaRuntimeActionKind::ContentAreaContentFinished;
        finished.contentAreaId = contentAreaId;
        return std::vector<bahamut::map::MapLuaRuntimeAction>{ finished };
    };
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    REQUIRE(LandInOwnedContentArea(runtime) != nullptr);
    const ContentRunSnapshot a = CaptureContentRun(runtime, kOwnerA);
    REQUIRE(a.instanceSlot == 0);

    SECTION("finished slot reused by another owner")
    {
        finishingOwner = kOwnerA;
        runtime.TickContentUpdate(12345);
        finishingOwner                                = 0;
        const bahamut::map::MapSession* finishedOwner = runtime.Sessions().GetSession(kOwnerA);
        REQUIRE(finishedOwner != nullptr);
        REQUIRE(finishedOwner->contentAreas.size() == 1);
        REQUIRE(finishedOwner->contentAreas.front().isFinished);
        for (const ContentRunRow& row : a.rows)
        {
            REQUIRE(runtime.Mobs().Get(row.actorId) == nullptr);
        }

        // B takes the slot the finish released, under the same spawn-point-derived actor ids.
        PrimeSecondSession(characterFixtures, runtime, kOwnerB);
        const ContentRunSnapshot b = CaptureContentRun(runtime, kOwnerB);
        REQUIRE(b.instanceSlot == 0);
        REQUIRE(ContentRunsShareActorId(a, b));

        bool replacement = false;
        SECTION("accepted session end")
        {
            replacement = false;
        }
        SECTION("direct session replacement")
        {
            replacement = true;
        }
        DisposeContentOwner(runtime, kOwnerA, replacement);
        RequireContentRunIntact(runtime, b);

        // Releasing A's finished slot again would hand B's slot to C.
        PrimeSecondSession(characterFixtures, runtime, kOwnerC);
        const ContentRunSnapshot c = CaptureContentRun(runtime, kOwnerC);
        CHECK(c.instanceSlot == 1);
        CHECK_FALSE(ContentRunsShareActorId(b, c));
        RequireContentRunIntact(runtime, b);
    }
    SECTION("public row at an old roster id")
    {
        // The documented public/content numeric-id overlap: a public row now holds one roster id.
        const std::uint32_t collidingId = a.rows.front().actorId;
        runtime.Mobs().Remove(collidingId);
        bahamut::map::MobState& staged         = runtime.Mobs().GetOrCreate(collidingId);
        staged.zoneId                          = kInstancedContentZoneId;
        const std::uint64_t publicRegistration = staged.registrationGeneration;
        REQUIRE(publicRegistration != 0);
        REQUIRE(staged.owningSessionId == 0);
        REQUIRE(staged.owningContentAreaId == 0);

        bool replacement = false;
        SECTION("accepted session end")
        {
            replacement = false;
        }
        SECTION("direct session replacement")
        {
            replacement = true;
        }
        DisposeContentOwner(runtime, kOwnerA, replacement);

        // Checked before B's create can reuse the numeric id.
        const bahamut::map::MobState* publicRow = runtime.Mobs().Get(collidingId);
        REQUIRE(publicRow != nullptr);
        CHECK(publicRow->registrationGeneration == publicRegistration);
        CHECK(publicRow->owningSessionId == 0);
        CHECK(publicRow->owningContentAreaId == 0);
        for (std::size_t index = 1; index < a.rows.size(); ++index)
        {
            INFO("old roster actor " << a.rows[index].actorId);
            CHECK(runtime.Mobs().Get(a.rows[index].actorId) == nullptr);
        }

        PrimeSecondSession(characterFixtures, runtime, kOwnerB);
        const ContentRunSnapshot b = CaptureContentRun(runtime, kOwnerB);
        CHECK(b.instanceSlot == 0);
    }
}

namespace
{

struct GuildleveCampEntryExpectation
{
    bool                                      bloodshore;
    bool                                      campTranquil;
    bool                                      emeraldMoss;
    bool                                      skullValley;
    bool                                      horizon;
    bool                                      drybone;
    bool                                      blackBrush;
    bool                                      bentbranch;
    std::uint32_t                             zoneId;
    std::array<std::vector<std::uint32_t>, 4> sourceIdsByAim;
    std::array<std::uint8_t, 4>               targets;
    std::uint16_t                             level;
    std::uint32_t                             firstMarker;
    std::uint32_t                             secondAimTarget;
    std::uint32_t                             rewardGil;
    std::uint32_t                             rewardExp;
};

// Level 30 and 40 and faction leves stand outside the camp id ranges below. Their zone is the
// marker zone of the definition. Lower La Noscea is the default.
std::uint32_t GuildleveZoneOutsideCampRanges(const std::uint16_t guildleveId)
{
    switch (guildleveId)
    {
        case 1001:
            return 129U;
        case 1002:
            return 130U;
        case 1003:
            return 154U;
        case 1005:
            return 172U;
        case 1007:
            return 174U;
        case 1008:
            return 174U;
        case 1009:
            return 143U;
        case 1010:
            return 151U;
        case 1012:
            return 174U;
        case 1013:
            return 174U;
        case 1014:
            return 152U;
        case 1015:
            return 152U;
        case 1016:
            return 152U;
        case 1017:
            return 148U;
        case 1018:
            return 174U;
        case 1019:
            return 135U;
        case 1020:
            return 135U;
        case 1101:
            return 129U;
        case 1102:
            return 130U;
        case 1103:
            return 154U;
        case 1104:
            return 172U;
        case 1105:
            return 132U;
        case 1107:
            return 174U;
        case 1108:
            return 151U;
        case 1109:
            return 143U;
        case 1110:
            return 151U;
        case 1113:
            return 130U;
        case 1114:
            return 130U;
        case 1115:
            return 131U;
        case 1116:
            return 130U;
        case 1117:
            return 145U;
        case 1118:
            return 129U;
        case 10901:
            return 129U;
        case 10902:
            return 129U;
        case 10904:
            return 129U;
        case 10921:
            return 135U;
        case 10922:
            return 135U;
        case 10924:
            return 135U;
        case 10925:
            return 135U;
        case 11421:
            return 132U;
        case 11424:
            return 132U;
        case 11425:
            return 132U;
        case 11681:
            return 172U;
        case 11682:
            return 172U;
        case 11684:
            return 172U;
        case 11685:
            return 172U;
        case 11701:
            return 171U;
        case 11704:
            return 171U;
        case 11705:
            return 171U;
        case 11721:
            return 174U;
        case 11722:
            return 174U;
        case 11724:
            return 174U;
        case 11725:
            return 174U;
        case 12221:
            return 176U;
        case 12224:
            return 176U;
        case 12225:
            return 176U;
        case 12481:
            return 150U;
        case 12482:
            return 150U;
        case 12484:
            return 150U;
        case 12485:
            return 150U;
        case 12501:
            return 151U;
        case 12502:
            return 151U;
        case 12504:
            return 151U;
        case 12505:
            return 151U;
        case 12521:
            return 152U;
        case 12524:
            return 152U;
        case 13021:
            return 157U;
        case 13024:
            return 157U;
        case 13025:
            return 157U;
        case 13026:
            return 157U;
        case 10905:
            return 129U;
        case 10909:
            return 129U;
        case 10929:
            return 135U;
        case 11426:
            return 132U;
        case 11707:
            return 171U;
        case 11708:
            return 171U;
        case 11709:
            return 171U;
        case 11727:
            return 174U;
        case 11728:
            return 174U;
        case 11729:
            return 174U;
        case 12226:
            return 176U;
        case 12509:
            return 151U;
        case 12525:
            return 152U;
        case 12529:
            return 152U;
        case 10906:
            return 129U;
        case 10907:
            return 129U;
        case 10908:
            return 129U;
        case 10927:
            return 135U;
        case 10928:
            return 135U;
        case 12507:
            return 151U;
        case 12508:
            return 151U;
        case 12527:
            return 152U;
        case 12528:
            return 152U;
        default:
            return 128U;
    }
}

GuildleveCampEntryExpectation ExpectedGuildleveCampEntry(const std::uint16_t guildleveId)
{
    const bool          bloodshore   = guildleveId >= 10861 && guildleveId <= 10875;
    const bool          campTranquil = guildleveId >= 12461 && guildleveId <= 12475;
    const bool          emeraldMoss  = guildleveId >= 12441 && guildleveId <= 12455;
    const bool          skullValley  = guildleveId >= 10881 && guildleveId <= 10888;
    const bool          horizon      = guildleveId >= 11661 && guildleveId <= 11675;
    const bool          drybone      = guildleveId >= 11641 && guildleveId <= 11655;
    const bool          blackBrush   = guildleveId >= 11601 && guildleveId <= 11635;
    const bool          bentbranch   = guildleveId >= 12401 && guildleveId <= 12435;
    const std::uint32_t zoneId       = campTranquil ? 154U : bloodshore ? 130U
                                                         : emeraldMoss  ? 152U
                                                         : drybone      ? 171U
                                                         : horizon      ? 172U
                                                         : skullValley  ? 129U
                                                         : bentbranch   ? 150U
                                                         : blackBrush   ? 170U
                                                                        : GuildleveZoneOutsideCampRanges(guildleveId);
    INFO("Clear Guildleve " << guildleveId);
    std::array<std::vector<std::uint32_t>, 4> sourceIdsByAim{};
    std::array<std::uint8_t, 4>               targets{};
    std::uint16_t                             level           = 0;
    std::uint32_t                             firstMarker     = 0;
    std::uint32_t                             secondAimTarget = 0;
    std::uint32_t                             rewardGil       = 0;
    std::uint32_t                             rewardExp       = 0;
    switch (guildleveId)
    {
        case 2:
            targets         = { 9, 0, 0, 0 };
            level           = 5;
            firstMarker     = 50002009;
            secondAimTarget = 0;
            rewardGil       = 80;
            rewardExp       = 550;
            break;
        case 3:
            targets         = { 3, 1, 0, 0 };
            level           = 5;
            firstMarker     = 50003004;
            secondAimTarget = 50003003;
            rewardGil       = 70;
            rewardExp       = 450;
            break;
        case 4:
            targets         = { 3, 1, 0, 0 };
            level           = 5;
            firstMarker     = 50004004;
            secondAimTarget = 50004003;
            rewardGil       = 70;
            rewardExp       = 450;
            break;
        case 10801:
            targets         = { 3, 0, 0, 0 };
            level           = 1;
            firstMarker     = 60801003;
            secondAimTarget = 0;
            rewardGil       = 50;
            rewardExp       = 250;
            break;
        case 10802:
            targets         = { 3, 0, 0, 0 };
            level           = 1;
            firstMarker     = 60802003;
            secondAimTarget = 0;
            rewardGil       = 50;
            rewardExp       = 250;
            break;
        case 10821:
            targets         = { 5, 0, 0, 0 };
            level           = 1;
            firstMarker     = 60821005;
            secondAimTarget = 0;
            rewardGil       = 70;
            rewardExp       = 450;
            break;
        case 10822:
            targets         = { 5, 0, 0, 0 };
            level           = 1;
            firstMarker     = 60822005;
            secondAimTarget = 0;
            rewardGil       = 70;
            rewardExp       = 450;
            break;
        case 10825:
            targets         = { 6, 0, 0, 0 };
            level           = 1;
            firstMarker     = 60825006;
            secondAimTarget = 0;
            rewardGil       = 80;
            rewardExp       = 550;
            break;
        case 10826:
            targets         = { 5, 0, 0, 0 };
            level           = 1;
            firstMarker     = 60826005;
            secondAimTarget = 0;
            rewardGil       = 70;
            rewardExp       = 450;
            break;
        case 10827:
            targets         = { 6, 0, 0, 0 };
            level           = 1;
            firstMarker     = 60827006;
            secondAimTarget = 0;
            rewardGil       = 80;
            rewardExp       = 550;
            break;
        case 10828:
            targets         = { 5, 0, 0, 0 };
            level           = 1;
            firstMarker     = 60828005;
            secondAimTarget = 0;
            rewardGil       = 70;
            rewardExp       = 450;
            break;
        case 10829:
            targets         = { 3, 0, 0, 0 };
            level           = 1;
            firstMarker     = 60829003;
            secondAimTarget = 0;
            rewardGil       = 50;
            rewardExp       = 250;
            break;
        case 10830:
            targets         = { 3, 0, 0, 0 };
            level           = 1;
            firstMarker     = 60830003;
            secondAimTarget = 0;
            rewardGil       = 50;
            rewardExp       = 250;
            break;
        case 10831:
            targets         = { 3, 0, 0, 0 };
            level           = 1;
            firstMarker     = 60831003;
            secondAimTarget = 0;
            rewardGil       = 50;
            rewardExp       = 250;
            break;
        case 10832:
            targets         = { 3, 0, 0, 0 };
            level           = 1;
            firstMarker     = 60832003;
            secondAimTarget = 0;
            rewardGil       = 50;
            rewardExp       = 250;
            break;
        case 10833:
            targets         = { 3, 0, 0, 0 };
            level           = 1;
            firstMarker     = 60833003;
            secondAimTarget = 0;
            rewardGil       = 50;
            rewardExp       = 250;
            break;
        case 10834:
            targets         = { 3, 0, 0, 0 };
            level           = 1;
            firstMarker     = 60834003;
            secondAimTarget = 0;
            rewardGil       = 50;
            rewardExp       = 250;
            break;
        case 10835:
            targets         = { 3, 0, 0, 0 };
            level           = 1;
            firstMarker     = 60835003;
            secondAimTarget = 0;
            rewardGil       = 50;
            rewardExp       = 250;
            break;
        case 11601:
            targets        = { 3, 0, 0, 0 };
            level          = 1;
            firstMarker    = 61601003;
            rewardGil      = 50;
            rewardExp      = 250;
            sourceIdsByAim = { { { 61601000, 61601001, 61601002 }, {}, {}, {} } };
            break;
        case 11621:
            targets        = { 6, 0, 0, 0 };
            level          = 1;
            firstMarker    = 61621006;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 61621000, 61621001, 61621002, 61621003, 61621004, 61621005 }, {}, {}, {} } };
            break;
        case 11622:
            targets        = { 2, 4, 0, 0 };
            level          = 1;
            firstMarker    = 61622006;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 61622000, 61622001 }, { 61622002, 61622003, 61622004, 61622005 }, {}, {} } };
            break;
        case 11625:
            targets        = { 6, 0, 0, 0 };
            level          = 1;
            firstMarker    = 61625006;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 61625000, 61625001, 61625002, 61625003, 61625004, 61625005 }, {}, {}, {} } };
            break;
        case 11626:
            targets        = { 6, 0, 0, 0 };
            level          = 1;
            firstMarker    = 61626006;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 61626000, 61626001, 61626002, 61626003, 61626004, 61626005 }, {}, {}, {} } };
            break;
        case 11627:
            targets        = { 6, 0, 0, 0 };
            level          = 1;
            firstMarker    = 61627006;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 61627000, 61627001, 61627002, 61627003, 61627004, 61627005 }, {}, {}, {} } };
            break;
        case 11628:
            targets        = { 6, 0, 0, 0 };
            level          = 1;
            firstMarker    = 61628006;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 61628000, 61628001, 61628002, 61628003, 61628004, 61628005 }, {}, {}, {} } };
            break;
        case 11602:
            targets        = { 9, 0, 0, 0 };
            level          = 1;
            firstMarker    = 61602009;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 61602000, 61602001, 61602002, 61602003, 61602004, 61602005, 61602006, 61602007, 61602008 }, {}, {}, {} } };
            break;
        case 11629:
            targets        = { 9, 0, 0, 0 };
            level          = 1;
            firstMarker    = 61629009;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 61629000, 61629001, 61629002, 61629003, 61629004, 61629005, 61629006, 61629007, 61629008 }, {}, {}, {} } };
            break;
        case 11630:
            targets        = { 9, 0, 0, 0 };
            level          = 1;
            firstMarker    = 61630009;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 61630000, 61630001, 61630002, 61630003, 61630004, 61630005, 61630006, 61630007, 61630008 }, {}, {}, {} } };
            break;
        case 11631:
            targets        = { 9, 0, 0, 0 };
            level          = 1;
            firstMarker    = 61631009;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 61631000, 61631001, 61631002, 61631003, 61631004, 61631005, 61631006, 61631007, 61631008 }, {}, {}, {} } };
            break;
        case 11632:
            targets        = { 9, 0, 0, 0 };
            level          = 1;
            firstMarker    = 61632009;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 61632000, 61632001, 61632002, 61632003, 61632004, 61632005, 61632006, 61632007, 61632008 }, {}, {}, {} } };
            break;
        case 11633:
            targets        = { 9, 0, 0, 0 };
            level          = 1;
            firstMarker    = 61633009;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 61633000, 61633001, 61633002, 61633003, 61633004, 61633005, 61633006, 61633007, 61633008 }, {}, {}, {} } };
            break;
        case 11634:
            targets        = { 9, 0, 0, 0 };
            level          = 1;
            firstMarker    = 61634009;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 61634000, 61634001, 61634002, 61634003, 61634004, 61634005, 61634006, 61634007, 61634008 }, {}, {}, {} } };
            break;
        case 11635:
            targets        = { 9, 0, 0, 0 };
            level          = 1;
            firstMarker    = 61635009;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 61635000, 61635001, 61635002, 61635003, 61635004, 61635005, 61635006, 61635007, 61635008 }, {}, {}, {} } };
            break;
        case 12401:
            targets        = { 3, 0, 0, 0 };
            level          = 1;
            firstMarker    = 62401003;
            rewardGil      = 50;
            rewardExp      = 250;
            sourceIdsByAim = { { { 62401000, 62401001, 62401002 }, {}, {}, {} } };
            break;
        case 12402:
            targets        = { 9, 0, 0, 0 };
            level          = 1;
            firstMarker    = 62402009;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 62402000, 62402001, 62402002, 62402003, 62402004, 62402005, 62402006, 62402007, 62402008 }, {}, {}, {} } };
            break;
        case 12421:
            targets        = { 3, 3, 0, 0 };
            level          = 1;
            firstMarker    = 62421006;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 62421000, 62421001, 62421002 }, { 62421003, 62421004, 62421005 }, {}, {} } };
            break;
        case 12422:
            targets        = { 6, 0, 0, 0 };
            level          = 1;
            firstMarker    = 62422006;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 62422000, 62422001, 62422002, 62422003, 62422004, 62422005 }, {}, {}, {} } };
            break;
        case 12425:
            targets        = { 3, 3, 0, 0 };
            level          = 1;
            firstMarker    = 62425006;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 62425000, 62425001, 62425002 }, { 62425003, 62425004, 62425005 }, {}, {} } };
            break;
        case 12426:
            targets        = { 6, 0, 0, 0 };
            level          = 1;
            firstMarker    = 62426006;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 62426000, 62426001, 62426002, 62426003, 62426004, 62426005 }, {}, {}, {} } };
            break;
        case 12427:
            targets        = { 6, 0, 0, 0 };
            level          = 1;
            firstMarker    = 62427006;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 62427000, 62427001, 62427002, 62427003, 62427004, 62427005 }, {}, {}, {} } };
            break;
        case 12428:
            targets        = { 6, 0, 0, 0 };
            level          = 1;
            firstMarker    = 62428006;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 62428000, 62428001, 62428002, 62428003, 62428004, 62428005 }, {}, {}, {} } };
            break;
        case 12429:
            targets        = { 9, 0, 0, 0 };
            level          = 1;
            firstMarker    = 62429009;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 62429000, 62429001, 62429002, 62429003, 62429004, 62429005, 62429006, 62429007, 62429008 }, {}, {}, {} } };
            break;
        case 12430:
            targets        = { 9, 0, 0, 0 };
            level          = 1;
            firstMarker    = 62430009;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 62430000, 62430001, 62430002, 62430003, 62430004, 62430005, 62430006, 62430007, 62430008 }, {}, {}, {} } };
            break;
        case 12431:
            targets        = { 9, 0, 0, 0 };
            level          = 1;
            firstMarker    = 62431009;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 62431000, 62431001, 62431002, 62431003, 62431004, 62431005, 62431006, 62431007, 62431008 }, {}, {}, {} } };
            break;
        case 12432:
            targets        = { 9, 0, 0, 0 };
            level          = 1;
            firstMarker    = 62432009;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 62432000, 62432001, 62432002, 62432003, 62432004, 62432005, 62432006, 62432007, 62432008 }, {}, {}, {} } };
            break;
        case 12433:
            targets        = { 9, 0, 0, 0 };
            level          = 1;
            firstMarker    = 62433009;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 62433000, 62433001, 62433002, 62433003, 62433004, 62433005, 62433006, 62433007, 62433008 }, {}, {}, {} } };
            break;
        case 12434:
            targets        = { 9, 0, 0, 0 };
            level          = 1;
            firstMarker    = 62434009;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 62434000, 62434001, 62434002, 62434003, 62434004, 62434005, 62434006, 62434007, 62434008 }, {}, {}, {} } };
            break;
        case 12435:
            targets        = { 9, 0, 0, 0 };
            level          = 1;
            firstMarker    = 62435009;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 62435000, 62435001, 62435002, 62435003, 62435004, 62435005, 62435006, 62435007, 62435008 }, {}, {}, {} } };
            break;
        case 10881:
            targets         = { 3, 4, 1, 0 };
            level           = 10;
            firstMarker     = 60881008;
            secondAimTarget = 60881003;
            rewardGil       = 80;
            rewardExp       = 550;
            sourceIdsByAim  = { { { 60881000, 60881001, 60881002 }, { 60881003, 60881004, 60881005, 60881006 }, { 60881007 }, {} } };
            break;
        case 10882:
            targets         = { 4, 4, 0, 0 };
            level           = 10;
            firstMarker     = 60882008;
            secondAimTarget = 60882004;
            rewardGil       = 80;
            rewardExp       = 550;
            sourceIdsByAim  = { { { 60882000, 60882001, 60882002, 60882003 }, { 60882004, 60882005, 60882006, 60882007 }, {}, {} } };
            break;
        case 10884:
            targets         = { 1, 2, 0, 0 };
            level           = 10;
            firstMarker     = 60884003;
            secondAimTarget = 60884001;
            rewardGil       = 50;
            rewardExp       = 250;
            sourceIdsByAim  = { { { 60884000 }, { 60884001, 60884002 }, {}, {} } };
            break;
        case 10885:
            targets         = { 4, 6, 8, 0 };
            level           = 10;
            firstMarker     = 60885018;
            secondAimTarget = 60885004;
            rewardGil       = 80;
            rewardExp       = 550;
            sourceIdsByAim  = { { { 60885000, 60885001, 60885002, 60885003 }, { 60885004, 60885005 }, { 60885010, 60885011 }, {} } };
            break;
        case 10886:
            targets         = { 6, 2, 0, 0 };
            level           = 10;
            firstMarker     = 60886008;
            secondAimTarget = 60886006;
            rewardGil       = 80;
            rewardExp       = 550;
            sourceIdsByAim  = { { { 60886000, 60886001, 60886002, 60886003, 60886004, 60886005 }, { 60886006, 60886007 }, {}, {} } };
            break;
        case 10887:
            targets         = { 6, 7, 0, 0 };
            level           = 10;
            firstMarker     = 60887013;
            secondAimTarget = 60887006;
            rewardGil       = 80;
            rewardExp       = 550;
            sourceIdsByAim  = { { { 60887000, 60887001, 60887002, 60887003, 60887004, 60887005 }, { 60887006 }, {}, {} } };
            break;
        case 10888:
            targets         = { 6, 8, 0, 0 };
            level           = 10;
            firstMarker     = 60888014;
            secondAimTarget = 60888006;
            rewardGil       = 80;
            rewardExp       = 550;
            sourceIdsByAim  = { { { 60888000, 60888001, 60888002, 60888003, 60888004, 60888005 }, { 60888006, 60888007 }, {}, {} } };
            break;
        case 11661:
            targets        = { 5, 5, 0, 0 };
            level          = 20;
            firstMarker    = 61661010;
            rewardGil      = 160;
            rewardExp      = 1100;
            sourceIdsByAim = { { { 61661000, 61661001, 61661002, 61661003, 61661004 }, { 61661005, 61661006, 61661007, 61661008, 61661009 }, {}, {} } };
            break;
        case 11662:
            targets        = { 10, 0, 0, 0 };
            level          = 20;
            firstMarker    = 61662010;
            rewardGil      = 160;
            rewardExp      = 1100;
            sourceIdsByAim = { { { 61662000, 61662001, 61662002, 61662003, 61662004, 61662005, 61662006, 61662007, 61662008, 61662009 }, {}, {}, {} } };
            break;
        case 11665:
            targets        = { 6, 1, 0, 1 };
            level          = 20;
            firstMarker    = 61665008;
            rewardGil      = 160;
            rewardExp      = 1100;
            sourceIdsByAim = { { { 61665000, 61665001, 61665002, 61665003, 61665004, 61665005 }, { 61665006 }, {}, { 61665007 } } };
            break;
        case 11666:
            targets        = { 2, 0, 2, 0 };
            level          = 20;
            firstMarker    = 61666004;
            rewardGil      = 140;
            rewardExp      = 900;
            sourceIdsByAim = { { { 61666000, 61666001, 61666007, 61666008, 61666009 }, {}, { 61666002, 61666003, 61666010, 61666011, 61666012 }, {} } };
            break;
        case 11667:
            targets        = { 4, 0, 0, 0 };
            level          = 20;
            firstMarker    = 61667004;
            rewardGil      = 140;
            rewardExp      = 900;
            sourceIdsByAim = { { { 61667000, 61667001, 61667002, 61667003, 61667007, 61667008, 61667009, 61667010, 61667011, 61667012 }, {}, {}, {} } };
            break;
        case 11669:
            targets        = { 9, 0, 0, 0 };
            level          = 20;
            firstMarker    = 61669009;
            rewardGil      = 65;
            rewardExp      = 400;
            sourceIdsByAim = { { { 61669000, 61669001, 61669002, 61669003, 61669004, 61669005, 61669006, 61669007, 61669008 }, {}, {}, {} } };
            break;
        case 11670:
            targets        = { 9, 0, 0, 0 };
            level          = 20;
            firstMarker    = 61670009;
            rewardGil      = 65;
            rewardExp      = 400;
            sourceIdsByAim = { { { 61670000, 61670001, 61670002, 61670003, 61670004, 61670005, 61670006, 61670007, 61670008 }, {}, {}, {} } };
            break;
        case 11671:
            targets        = { 9, 0, 0, 0 };
            level          = 20;
            firstMarker    = 61671009;
            rewardGil      = 65;
            rewardExp      = 400;
            sourceIdsByAim = { { { 61671000, 61671001, 61671002, 61671003, 61671004, 61671005, 61671006, 61671007, 61671008 }, {}, {}, {} } };
            break;
        case 11672:
            targets        = { 9, 0, 0, 0 };
            level          = 20;
            firstMarker    = 61672009;
            rewardGil      = 65;
            rewardExp      = 400;
            sourceIdsByAim = { { { 61672000, 61672001, 61672002, 61672003, 61672004, 61672005, 61672006, 61672007, 61672008 }, {}, {}, {} } };
            break;
        case 11673:
            targets        = { 9, 0, 0, 0 };
            level          = 20;
            firstMarker    = 61673009;
            rewardGil      = 65;
            rewardExp      = 400;
            sourceIdsByAim = { { { 61673000, 61673001, 61673002, 61673003, 61673004, 61673005, 61673006, 61673007, 61673008 }, {}, {}, {} } };
            break;
        case 11674:
            targets        = { 9, 0, 0, 0 };
            level          = 20;
            firstMarker    = 61674009;
            rewardGil      = 65;
            rewardExp      = 400;
            sourceIdsByAim = { { { 61674000, 61674001, 61674002, 61674003, 61674004, 61674005, 61674006, 61674007, 61674008 }, {}, {}, {} } };
            break;
        case 11675:
            targets        = { 9, 0, 0, 0 };
            level          = 20;
            firstMarker    = 61675009;
            rewardGil      = 65;
            rewardExp      = 400;
            sourceIdsByAim = { { { 61675000, 61675001, 61675002, 61675003, 61675004, 61675005, 61675006, 61675007, 61675008 }, {}, {}, {} } };
            break;
        case 11641:
            targets        = { 8, 0, 0, 0 };
            level          = 10;
            firstMarker    = 61641008;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 61641000, 61641001, 61641002, 61641003, 61641004, 61641005, 61641006, 61641007 }, {}, {}, {} } };
            break;
        case 11642:
            targets        = { 6, 2, 0, 0 };
            level          = 10;
            firstMarker    = 61642008;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 61642000, 61642001, 61642002, 61642003, 61642004, 61642005 }, { 61642006, 61642007 }, {}, {} } };
            break;
        case 11644:
            targets        = { 6, 9, 0, 0 };
            level          = 10;
            firstMarker    = 61644015;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 61644000, 61644001, 61644002, 61644003, 61644004, 61644005 }, { 61644006, 61644007, 61644008 }, {}, {} } };
            break;
        case 11645:
            targets        = { 4, 6, 8, 0 };
            level          = 10;
            firstMarker    = 61645018;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 61645000, 61645001, 61645002, 61645003 }, { 61645004, 61645005 }, { 61645010, 61645011 }, {} } };
            break;
        case 11646:
            targets        = { 6, 2, 0, 0 };
            level          = 10;
            firstMarker    = 61646008;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 61646000, 61646001, 61646002, 61646003, 61646004, 61646005 }, { 61646006, 61646007 }, {}, {} } };
            break;
        case 11647:
            targets        = { 6, 8, 0, 0 };
            level          = 10;
            firstMarker    = 61647014;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 61647000, 61647001, 61647002, 61647003, 61647004, 61647005 }, { 61647006, 61647007 }, {}, {} } };
            break;
        case 11648:
            targets        = { 6, 8, 0, 0 };
            level          = 10;
            firstMarker    = 61648014;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 61648000, 61648001, 61648002, 61648003, 61648004, 61648005 }, { 61648006, 61648007 }, {}, {} } };
            break;
        case 11649:
            targets        = { 9, 0, 0, 0 };
            level          = 10;
            firstMarker    = 61649009;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 61649000, 61649001, 61649002, 61649003, 61649004, 61649005, 61649006, 61649007, 61649008 }, {}, {}, {} } };
            break;
        case 11650:
            targets        = { 9, 0, 0, 0 };
            level          = 10;
            firstMarker    = 61650009;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 61650000, 61650001, 61650002, 61650003, 61650004, 61650005, 61650006, 61650007, 61650008 }, {}, {}, {} } };
            break;
        case 11651:
            targets        = { 9, 0, 0, 0 };
            level          = 10;
            firstMarker    = 61651009;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 61651000, 61651001, 61651002, 61651003, 61651004, 61651005, 61651006, 61651007, 61651008 }, {}, {}, {} } };
            break;
        case 11652:
            targets        = { 9, 0, 0, 0 };
            level          = 10;
            firstMarker    = 61652009;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 61652000, 61652001, 61652002, 61652003, 61652004, 61652005, 61652006, 61652007, 61652008 }, {}, {}, {} } };
            break;
        case 11653:
            targets        = { 9, 0, 0, 0 };
            level          = 10;
            firstMarker    = 61653009;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 61653000, 61653001, 61653002, 61653003, 61653004, 61653005, 61653006, 61653007, 61653008 }, {}, {}, {} } };
            break;
        case 11654:
            targets        = { 9, 0, 0, 0 };
            level          = 10;
            firstMarker    = 61654009;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 61654000, 61654001, 61654002, 61654003, 61654004, 61654005, 61654006, 61654007, 61654008 }, {}, {}, {} } };
            break;
        case 11655:
            targets        = { 9, 0, 0, 0 };
            level          = 10;
            firstMarker    = 61655009;
            rewardGil      = 80;
            rewardExp      = 550;
            sourceIdsByAim = { { { 61655000, 61655001, 61655002, 61655003, 61655004, 61655005, 61655006, 61655007, 61655008 }, {}, {}, {} } };
            break;
        case 12441:
            targets         = { 4, 4, 0, 0 };
            level           = 10;
            firstMarker     = 62441008;
            secondAimTarget = 62441004;
            rewardGil       = 80;
            rewardExp       = 550;
            sourceIdsByAim  = { { { 62441000, 62441001, 62441002, 62441003 }, { 62441004, 62441005, 62441006, 62441007 }, {}, {} } };
            break;
        case 12442:
            targets         = { 9, 0, 0, 0 };
            level           = 10;
            firstMarker     = 62442009;
            secondAimTarget = 0;
            rewardGil       = 80;
            rewardExp       = 550;
            sourceIdsByAim  = { { { 62442000, 62442001, 62442002, 62442003, 62442004, 62442005, 62442006, 62442007, 62442008 }, {}, {}, {} } };
            break;
        case 12444:
            targets         = { 6, 8, 0, 0 };
            level           = 10;
            firstMarker     = 62444014;
            secondAimTarget = 62444006;
            rewardGil       = 80;
            rewardExp       = 550;
            sourceIdsByAim  = { { { 62444000, 62444001, 62444002, 62444003, 62444004, 62444005 }, { 62444006, 62444007 }, {}, {} } };
            break;
        case 12445:
            targets         = { 5, 8, 0, 0 };
            level           = 10;
            firstMarker     = 62445013;
            secondAimTarget = 62445005;
            rewardGil       = 80;
            rewardExp       = 550;
            sourceIdsByAim  = { { { 62445000, 62445001, 62445002, 62445003, 62445004 }, { 62445005, 62445006, 62445007 }, {}, {} } };
            break;
        case 12446:
            targets         = { 4, 2, 0, 0 };
            level           = 10;
            firstMarker     = 62446006;
            secondAimTarget = 62446004;
            rewardGil       = 80;
            rewardExp       = 550;
            sourceIdsByAim  = { { { 62446000, 62446001, 62446002, 62446003 }, { 62446004, 62446005 }, {}, {} } };
            break;
        case 12447:
            targets         = { 4, 8, 0, 0 };
            level           = 10;
            firstMarker     = 62447012;
            secondAimTarget = 62447004;
            rewardGil       = 80;
            rewardExp       = 550;
            sourceIdsByAim  = { { { 62447000, 62447001, 62447002, 62447003 }, { 62447004, 62447005, 62447006, 62447007 }, {}, {} } };
            break;
        case 12448:
            targets         = { 6, 7, 0, 1 };
            level           = 10;
            firstMarker     = 62448014;
            secondAimTarget = 62448006;
            rewardGil       = 80;
            rewardExp       = 550;
            sourceIdsByAim  = { { { 62448000, 62448001, 62448002, 62448003, 62448004, 62448005 }, { 62448006, 62448007, 62448008, 62448009, 62448010, 62448011, 62448012 }, {}, { 62448013 } } };
            break;
        case 12449:
            targets         = { 9, 0, 0, 0 };
            level           = 10;
            firstMarker     = 62449009;
            secondAimTarget = 0;
            rewardGil       = 80;
            rewardExp       = 550;
            sourceIdsByAim  = { { { 62449000, 62449001, 62449002, 62449003, 62449004, 62449005, 62449006, 62449007, 62449008 }, {}, {}, {} } };
            break;
        case 12450:
            targets         = { 9, 0, 0, 0 };
            level           = 10;
            firstMarker     = 62450009;
            secondAimTarget = 0;
            rewardGil       = 80;
            rewardExp       = 550;
            sourceIdsByAim  = { { { 62450000, 62450001, 62450002, 62450003, 62450004, 62450005, 62450006, 62450007, 62450008 }, {}, {}, {} } };
            break;
        case 12451:
            targets         = { 9, 0, 0, 0 };
            level           = 10;
            firstMarker     = 62451009;
            secondAimTarget = 0;
            rewardGil       = 80;
            rewardExp       = 550;
            sourceIdsByAim  = { { { 62451000, 62451001, 62451002, 62451003, 62451004, 62451005, 62451006, 62451007, 62451008 }, {}, {}, {} } };
            break;
        case 12452:
            targets         = { 9, 0, 0, 0 };
            level           = 10;
            firstMarker     = 62452009;
            secondAimTarget = 0;
            rewardGil       = 80;
            rewardExp       = 550;
            sourceIdsByAim  = { { { 62452000, 62452001, 62452002, 62452003, 62452004, 62452005, 62452006, 62452007, 62452008 }, {}, {}, {} } };
            break;
        case 12453:
            targets         = { 9, 0, 0, 0 };
            level           = 10;
            firstMarker     = 62453009;
            secondAimTarget = 0;
            rewardGil       = 80;
            rewardExp       = 550;
            sourceIdsByAim  = { { { 62453000, 62453001, 62453002, 62453003, 62453004, 62453005, 62453006, 62453007, 62453008 }, {}, {}, {} } };
            break;
        case 12454:
            targets         = { 9, 0, 0, 0 };
            level           = 10;
            firstMarker     = 62454009;
            secondAimTarget = 0;
            rewardGil       = 80;
            rewardExp       = 550;
            sourceIdsByAim  = { { { 62454000, 62454001, 62454002, 62454003, 62454004, 62454005, 62454006, 62454007, 62454008 }, {}, {}, {} } };
            break;
        case 12455:
            targets         = { 9, 0, 0, 0 };
            level           = 10;
            firstMarker     = 62455009;
            secondAimTarget = 0;
            rewardGil       = 80;
            rewardExp       = 550;
            sourceIdsByAim  = { { { 62455000, 62455001, 62455002, 62455003, 62455004, 62455005, 62455006, 62455007, 62455008 }, {}, {}, {} } };
            break;
        case 10861:
            targets         = { 11, 0, 0, 0 };
            level           = 20;
            firstMarker     = 60861011;
            secondAimTarget = 0;
            rewardGil       = 160;
            rewardExp       = 1100;
            sourceIdsByAim  = { { { 60861000, 60861001, 60861002, 60861003, 60861004, 60861005, 60861006, 60861007, 60861008, 60861009, 60861010 }, {}, {}, {} } };
            break;
        case 10862:
            targets         = { 3, 3, 3, 2 };
            level           = 20;
            firstMarker     = 60862011;
            secondAimTarget = 60862003;
            rewardGil       = 160;
            rewardExp       = 1100;
            sourceIdsByAim  = { { { 60862000, 60862001, 60862002 }, { 60862003, 60862004, 60862005 }, { 60862006, 60862007, 60862008 }, { 60862009, 60862010 } } };
            break;
        case 10865:
            targets         = { 2, 4, 6, 0 };
            level           = 20;
            firstMarker     = 60865012;
            secondAimTarget = 60865002;
            rewardGil       = 160;
            rewardExp       = 1100;
            sourceIdsByAim  = { { { 60865000, 60865001 }, { 60865002, 60865003 }, { 60865006, 60865007 }, {} } };
            break;
        case 10866:
            targets         = { 4, 0, 0, 0 };
            level           = 20;
            firstMarker     = 60866004;
            secondAimTarget = 0;
            rewardGil       = 140;
            rewardExp       = 900;
            sourceIdsByAim  = { { { 60866000, 60866001, 60866002, 60866003, 60866007, 60866008, 60866009, 60866010, 60866011, 60866012 }, {}, {}, {} } };
            break;
        case 10867:
            targets         = { 4, 0, 0, 0 };
            level           = 20;
            firstMarker     = 60867004;
            secondAimTarget = 0;
            rewardGil       = 140;
            rewardExp       = 900;
            sourceIdsByAim  = { { { 60867000, 60867001, 60867002, 60867003, 60867007, 60867008, 60867009, 60867010, 60867011, 60867012 }, {}, {}, {} } };
            break;
        case 10869:
            targets         = { 1, 0, 0, 0 };
            level           = 20;
            firstMarker     = 60869001;
            secondAimTarget = 0;
            rewardGil       = 100;
            rewardExp       = 500;
            sourceIdsByAim  = { { { 60869000 }, {}, {}, {} } };
            break;
        case 10870:
            targets         = { 1, 0, 0, 0 };
            level           = 20;
            firstMarker     = 60870001;
            secondAimTarget = 0;
            rewardGil       = 100;
            rewardExp       = 500;
            sourceIdsByAim  = { { { 60870000 }, {}, {}, {} } };
            break;
        case 10871:
            targets         = { 1, 0, 0, 0 };
            level           = 20;
            firstMarker     = 60871001;
            secondAimTarget = 0;
            rewardGil       = 100;
            rewardExp       = 500;
            sourceIdsByAim  = { { { 60871000 }, {}, {}, {} } };
            break;
        case 10872:
            targets         = { 1, 0, 0, 0 };
            level           = 20;
            firstMarker     = 60872001;
            secondAimTarget = 0;
            rewardGil       = 100;
            rewardExp       = 500;
            sourceIdsByAim  = { { { 60872000 }, {}, {}, {} } };
            break;
        case 10873:
            targets         = { 1, 0, 0, 0 };
            level           = 20;
            firstMarker     = 60873001;
            secondAimTarget = 0;
            rewardGil       = 100;
            rewardExp       = 500;
            sourceIdsByAim  = { { { 60873000 }, {}, {}, {} } };
            break;
        case 10874:
            targets         = { 1, 0, 0, 0 };
            level           = 20;
            firstMarker     = 60874001;
            secondAimTarget = 0;
            rewardGil       = 100;
            rewardExp       = 500;
            sourceIdsByAim  = { { { 60874000 }, {}, {}, {} } };
            break;
        case 10875:
            targets         = { 1, 0, 0, 0 };
            level           = 20;
            firstMarker     = 60875001;
            secondAimTarget = 0;
            rewardGil       = 100;
            rewardExp       = 500;
            sourceIdsByAim  = { { { 60875000 }, {}, {}, {} } };
            break;
        case 12461:
            targets        = { 3, 6, 0, 0 };
            level          = 20;
            firstMarker    = 62461009;
            rewardGil      = 160;
            rewardExp      = 1100;
            sourceIdsByAim = { { { 62461000, 62461001, 62461002 }, { 62461003, 62461004, 62461005, 62461006, 62461007, 62461008 }, {}, {} } };
            break;
        case 12462:
            targets        = { 10, 0, 0, 0 };
            level          = 20;
            firstMarker    = 62462010;
            rewardGil      = 160;
            rewardExp      = 1100;
            sourceIdsByAim = { { { 62462000, 62462001, 62462002, 62462003, 62462004, 62462005, 62462006, 62462007, 62462008, 62462009 }, {}, {}, {} } };
            break;
        case 12465:
            targets        = { 8, 10, 0, 0 };
            level          = 20;
            firstMarker    = 62465018;
            rewardGil      = 160;
            rewardExp      = 1100;
            sourceIdsByAim = { { { 62465000, 62465001, 62465002, 62465003, 62465004, 62465005, 62465006, 62465007 }, { 62465008, 62465009 }, {}, {} } };
            break;
        case 12466:
            targets        = { 4, 0, 0, 0 };
            level          = 20;
            firstMarker    = 62466004;
            rewardGil      = 140;
            rewardExp      = 900;
            sourceIdsByAim = { { { 62466000, 62466001, 62466002, 62466003, 62466007, 62466008, 62466009, 62466010, 62466011, 62466012 }, {}, {}, {} } };
            break;
        case 12467:
            targets        = { 2, 0, 2, 0 };
            level          = 20;
            firstMarker    = 62467004;
            rewardGil      = 140;
            rewardExp      = 900;
            sourceIdsByAim = { { { 62467000, 62467001, 62467007, 62467008, 62467009 }, {}, { 62467002, 62467003, 62467010, 62467011, 62467012 }, {} } };
            break;
        case 12469:
            targets        = { 9, 0, 0, 0 };
            level          = 20;
            firstMarker    = 62469009;
            rewardGil      = 160;
            rewardExp      = 1100;
            sourceIdsByAim = { { { 62469000, 62469001, 62469002, 62469003, 62469004, 62469005, 62469006, 62469007, 62469008 }, {}, {}, {} } };
            break;
        case 12470:
            targets        = { 9, 0, 0, 0 };
            level          = 20;
            firstMarker    = 62470009;
            rewardGil      = 160;
            rewardExp      = 1100;
            sourceIdsByAim = { { { 62470000, 62470001, 62470002, 62470003, 62470004, 62470005, 62470006, 62470007, 62470008 }, {}, {}, {} } };
            break;
        case 12471:
            targets        = { 9, 0, 0, 0 };
            level          = 20;
            firstMarker    = 62471009;
            rewardGil      = 160;
            rewardExp      = 1100;
            sourceIdsByAim = { { { 62471000, 62471001, 62471002, 62471003, 62471004, 62471005, 62471006, 62471007, 62471008 }, {}, {}, {} } };
            break;
        case 12472:
            targets        = { 9, 0, 0, 0 };
            level          = 20;
            firstMarker    = 62472009;
            rewardGil      = 160;
            rewardExp      = 1100;
            sourceIdsByAim = { { { 62472000, 62472001, 62472002, 62472003, 62472004, 62472005, 62472006, 62472007, 62472008 }, {}, {}, {} } };
            break;
        case 12473:
            targets        = { 9, 0, 0, 0 };
            level          = 20;
            firstMarker    = 62473009;
            rewardGil      = 160;
            rewardExp      = 1100;
            sourceIdsByAim = { { { 62473000, 62473001, 62473002, 62473003, 62473004, 62473005, 62473006, 62473007, 62473008 }, {}, {}, {} } };
            break;
        case 12474:
            targets        = { 9, 0, 0, 0 };
            level          = 20;
            firstMarker    = 62474009;
            rewardGil      = 160;
            rewardExp      = 1100;
            sourceIdsByAim = { { { 62474000, 62474001, 62474002, 62474003, 62474004, 62474005, 62474006, 62474007, 62474008 }, {}, {}, {} } };
            break;
        case 12475:
            targets        = { 9, 0, 0, 0 };
            level          = 20;
            firstMarker    = 62475009;
            rewardGil      = 160;
            rewardExp      = 1100;
            sourceIdsByAim = { { { 62475000, 62475001, 62475002, 62475003, 62475004, 62475005, 62475006, 62475007, 62475008 }, {}, {}, {} } };
            break;
        case 1001:
            targets        = { 4, 2, 4, 0 };
            level          = 20;
            firstMarker    = 64001010;
            rewardGil      = 1035;
            rewardExp      = 1100;
            sourceIdsByAim = { { { 64001000, 64001001, 64001002, 64001003 }, { 64001004, 64001005 }, { 64001006, 64001007, 64001008, 64001009 }, {} } };
            break;
        case 1002:
            targets        = { 10, 0, 0, 0 };
            level          = 20;
            firstMarker    = 64002010;
            rewardGil      = 1035;
            rewardExp      = 1100;
            sourceIdsByAim = { { { 64002000, 64002001, 64002002, 64002003, 64002004, 64002005, 64002006, 64002007, 64002008, 64002009 }, {}, {}, {} } };
            break;
        case 1003:
            targets        = { 2, 2, 2, 2 };
            level          = 20;
            firstMarker    = 64003008;
            rewardGil      = 1035;
            rewardExp      = 1100;
            sourceIdsByAim = { { { 64003000, 64003001 }, { 64003002, 64003003 }, { 64003004, 64003005 }, { 64003006, 64003007 } } };
            break;
        case 1004:
            targets        = { 12, 0, 0, 0 };
            level          = 30;
            firstMarker    = 64004012;
            rewardGil      = 1240;
            rewardExp      = 1650;
            sourceIdsByAim = { { { 64004000, 64004001, 64004002, 64004003, 64004004, 64004005, 64004006, 64004007, 64004008, 64004009, 64004010, 64004011 }, {}, {}, {} } };
            break;
        case 1005:
            targets        = { 4, 6, 9, 0 };
            level          = 30;
            firstMarker    = 64005019;
            rewardGil      = 1115;
            rewardExp      = 1650;
            sourceIdsByAim = { { { 64005000, 64005001, 64005002, 64005003 }, { 64005004, 64005005, 64005006, 64005007, 64005008, 64005009 }, { 64005010, 64005011, 64005012, 64005013, 64005014, 64005015, 64005016, 64005017, 64005018 }, {} } };
            break;
        case 1007:
            targets        = { 2, 2, 2, 2 };
            level          = 40;
            firstMarker    = 64007008;
            rewardGil      = 1195;
            rewardExp      = 2200;
            sourceIdsByAim = { { { 64007000, 64007001 }, { 64007002, 64007003 }, { 64007004, 64007005 }, { 64007006, 64007007 } } };
            break;
        case 1008:
            targets        = { 5, 4, 3, 0 };
            level          = 40;
            firstMarker    = 64008012;
            rewardGil      = 1195;
            rewardExp      = 2200;
            sourceIdsByAim = { { { 64008000, 64008001, 64008002, 64008003, 64008004 }, { 64008005, 64008006, 64008007, 64008008 }, { 64008009, 64008010, 64008011 }, {} } };
            break;
        case 1009:
            targets        = { 8, 0, 0, 0 };
            level          = 40;
            firstMarker    = 64009008;
            rewardGil      = 1195;
            rewardExp      = 2200;
            sourceIdsByAim = { { { 64009000, 64009001, 64009002, 64009003, 64009004, 64009005, 64009006, 64009007 }, {}, {}, {} } };
            break;
        case 1010:
            targets        = { 12, 0, 0, 0 };
            level          = 40;
            firstMarker    = 64010012;
            rewardGil      = 1195;
            rewardExp      = 2200;
            sourceIdsByAim = { { { 64010000, 64010001, 64010002, 64010003, 64010004, 64010005, 64010006, 64010007, 64010008, 64010009, 64010010, 64010011 }, {}, {}, {} } };
            break;
        case 1012:
            targets        = { 3, 6, 0, 0 };
            level          = 50;
            firstMarker    = 64012009;
            rewardGil      = 1275;
            rewardExp      = 2750;
            sourceIdsByAim = { { { 64012000, 64012003, 64012006 }, { 64012001, 64012002, 64012004, 64012005, 64012007, 64012008 }, {}, {} } };
            break;
        case 1013:
            targets        = { 1, 1, 2, 4 };
            level          = 50;
            firstMarker    = 64013008;
            rewardGil      = 1275;
            rewardExp      = 2750;
            sourceIdsByAim = { { { 64013004 }, { 64013005 }, { 64013000, 64013002 }, { 64013001, 64013003, 64013006, 64013007 } } };
            break;
        case 1014:
            targets        = { 3, 6, 0, 0 };
            level          = 50;
            firstMarker    = 64014009;
            rewardGil      = 1275;
            rewardExp      = 2750;
            sourceIdsByAim = { { { 64014000, 64014003, 64014006 }, { 64014001, 64014002, 64014004, 64014005, 64014007, 64014008 }, {}, {} } };
            break;
        case 1015:
            targets        = { 3, 4, 0, 1 };
            level          = 50;
            firstMarker    = 64015008;
            rewardGil      = 1275;
            rewardExp      = 2750;
            sourceIdsByAim = { { { 64015000, 64015001, 64015002 }, { 64015003, 64015004, 64015005, 64015006 }, {}, { 64015007 } } };
            break;
        case 1016:
            targets        = { 1, 1, 3, 4 };
            level          = 50;
            firstMarker    = 64016009;
            rewardGil      = 1275;
            rewardExp      = 2750;
            sourceIdsByAim = { { { 64016006 }, { 64016007 }, { 64016000, 64016002, 64016004 }, { 64016001, 64016003, 64016005, 64016008 } } };
            break;
        case 1017:
            targets        = { 1, 1, 1, 1 };
            level          = 50;
            firstMarker    = 64017004;
            rewardGil      = 1275;
            rewardExp      = 2750;
            sourceIdsByAim = { { { 64017000 }, { 64017001 }, { 64017002 }, { 64017003 } } };
            break;
        case 1018:
            targets        = { 1, 1, 1, 0 };
            level          = 50;
            firstMarker    = 64018003;
            sourceIdsByAim = { { { 64018000 }, { 64018001 }, { 64018002 }, {} } };
            break;
        case 1019:
            targets        = { 6, 1, 1, 0 };
            level          = 50;
            firstMarker    = 64019008;
            sourceIdsByAim = { { { 64019000, 64019001, 64019002, 64019003, 64019004, 64019005 }, { 64019006 }, { 64019007 }, {} } };
            break;
        case 1020:
            targets        = { 1, 1, 0, 0 };
            level          = 50;
            firstMarker    = 64020002;
            rewardGil      = 1275;
            rewardExp      = 2750;
            sourceIdsByAim = { { { 64020000 }, { 64020001 }, {}, {} } };
            break;
        case 1101:
            targets        = { 1, 11, 0, 0 };
            level          = 20;
            firstMarker    = 64101012;
            rewardGil      = 660;
            rewardExp      = 1100;
            sourceIdsByAim = { { { 64101000 }, { 64101001, 64101002, 64101003, 64101004, 64101005, 64101006, 64101007, 64101008, 64101009, 64101010, 64101011 }, {}, {} } };
            break;
        case 1102:
            targets        = { 1, 3, 8, 0 };
            level          = 20;
            firstMarker    = 64102012;
            rewardGil      = 660;
            rewardExp      = 1100;
            sourceIdsByAim = { { { 64102000 }, { 64102001, 64102002, 64102003 }, { 64102004, 64102005, 64102006, 64102007, 64102008, 64102009, 64102010, 64102011 }, {} } };
            break;
        case 1103:
            targets        = { 1, 3, 6, 0 };
            level          = 20;
            firstMarker    = 64103010;
            rewardGil      = 660;
            rewardExp      = 1100;
            sourceIdsByAim = { { { 64103000 }, { 64103001, 64103002, 64103003 }, { 64103004, 64103005, 64103006, 64103007, 64103008, 64103009 }, {} } };
            break;
        case 1104:
            targets        = { 1, 8, 0, 3 };
            level          = 30;
            firstMarker    = 64104012;
            rewardGil      = 802;
            rewardExp      = 1650;
            sourceIdsByAim = { { { 64104000 }, { 64104001, 64104002, 64104003, 64104004, 64104005, 64104006, 64104007, 64104008 }, {}, { 64104009, 64104010, 64104011 } } };
            break;
        case 1105:
            targets        = { 1, 8, 3, 0 };
            level          = 30;
            firstMarker    = 64105012;
            rewardGil      = 802;
            rewardExp      = 1650;
            sourceIdsByAim = { { { 64105000 }, { 64105001, 64105002, 64105003, 64105004, 64105005, 64105006, 64105007, 64105008 }, { 64105009, 64105010, 64105011 }, {} } };
            break;
        case 1106:
            targets        = { 1, 1, 4, 6 };
            level          = 30;
            firstMarker    = 64106012;
            rewardGil      = 802;
            rewardExp      = 1650;
            sourceIdsByAim = { { { 64106000 }, { 64106001 }, { 64106002, 64106003, 64106004, 64106005 }, { 64106006, 64106007, 64106008, 64106009, 64106010, 64106011 } } };
            break;
        case 1107:
            targets        = { 1, 6, 0, 3 };
            level          = 40;
            firstMarker    = 64107010;
            rewardGil      = 820;
            rewardExp      = 2200;
            sourceIdsByAim = { { { 64107000 }, { 64107001, 64107002, 64107003, 64107004, 64107005, 64107006 }, {}, { 64107007, 64107008, 64107009 } } };
            break;
        case 1108:
            targets        = { 1, 2, 0, 5 };
            level          = 40;
            firstMarker    = 64108008;
            rewardGil      = 820;
            rewardExp      = 2200;
            sourceIdsByAim = { { { 64108000 }, { 64108001, 64108002 }, {}, { 64108003, 64108004, 64108005, 64108006, 64108007 } } };
            break;
        case 1109:
            targets        = { 1, 7, 0, 0 };
            level          = 40;
            firstMarker    = 64109008;
            rewardGil      = 820;
            rewardExp      = 2200;
            sourceIdsByAim = { { { 64109000 }, { 64109001, 64109002, 64109003, 64109004, 64109005, 64109006, 64109007 }, {}, {} } };
            break;
        case 1110:
            targets        = { 1, 6, 5, 0 };
            level          = 40;
            firstMarker    = 64110012;
            rewardGil      = 820;
            rewardExp      = 2200;
            sourceIdsByAim = { { { 64110000 }, { 64110001, 64110002, 64110003, 64110004, 64110005, 64110006 }, { 64110007, 64110008, 64110009, 64110010, 64110011 }, {} } };
            break;
        case 1113:
            targets        = { 1, 1, 0, 0 };
            level          = 50;
            firstMarker    = 64113002;
            sourceIdsByAim = { { { 64113001 }, { 64113000 }, {}, {} } };
            break;
        case 1114:
            targets        = { 5, 1, 0, 1 };
            level          = 50;
            firstMarker    = 64114006;
            sourceIdsByAim = { { { 64114000, 64114001, 64114002, 64114003, 64114004 }, { 64114005 }, {}, {} } };
            break;
        case 1115:
            targets        = { 3, 1, 0, 0 };
            level          = 50;
            firstMarker    = 64115004;
            rewardGil      = 900;
            rewardExp      = 2750;
            sourceIdsByAim = { { { 64115000, 64115001, 64115002 }, { 64115003 }, {}, {} } };
            break;
        case 1116:
            targets        = { 6, 1, 1, 0 };
            level          = 50;
            firstMarker    = 64116008;
            sourceIdsByAim = { { { 64116000, 64116001, 64116002, 64116003, 64116004, 64116005 }, { 64116006 }, { 64116007 }, {} } };
            break;
        case 1117:
            targets        = { 1, 0, 0, 1 };
            level          = 50;
            firstMarker    = 64117002;
            sourceIdsByAim = { { { 64117000 }, {}, {}, { 64117001 } } };
            break;
        case 1118:
            targets        = { 1, 0, 0, 1 };
            level          = 50;
            firstMarker    = 64118002;
            sourceIdsByAim = { { { 64118000 }, {}, {}, { 64118001 } } };
            break;
        case 1119:
            targets        = { 1, 1, 0, 1 };
            level          = 50;
            firstMarker    = 64119003;
            sourceIdsByAim = { { { 64119000 }, { 64119001 }, {}, { 64119002 } } };
            break;
        case 10841:
            targets        = { 10, 2, 0, 0 };
            level          = 30;
            firstMarker    = 60841012;
            rewardGil      = 240;
            rewardExp      = 1650;
            sourceIdsByAim = { { { 60841000, 60841001, 60841002, 60841003, 60841004, 60841005, 60841006, 60841007, 60841008, 60841009 }, { 60841010, 60841011 }, {}, {} } };
            break;
        case 10842:
            targets        = { 8, 0, 0, 0 };
            level          = 30;
            firstMarker    = 60842008;
            rewardGil      = 240;
            rewardExp      = 1650;
            sourceIdsByAim = { { { 60842000, 60842001, 60842002, 60842003, 60842004, 60842005, 60842006, 60842007 }, {}, {}, {} } };
            break;
        case 10844:
            targets        = { 6, 2, 4, 0 };
            level          = 30;
            firstMarker    = 60844012;
            sourceIdsByAim = { { { 60844000, 60844001, 60844002, 60844003, 60844004, 60844005 }, { 60844006, 60844007 }, { 60844008, 60844009, 60844010, 60844011 }, {} } };
            break;
        case 10845:
            targets        = { 2, 0, 0, 0 };
            level          = 30;
            firstMarker    = 60845003;
            rewardGil      = 150;
            rewardExp      = 750;
            sourceIdsByAim = { { { 60845000, 60845001, 60845002 }, {}, {}, {} } };
            break;
        case 10901:
            targets        = { 8, 0, 0, 0 };
            level          = 40;
            firstMarker    = 60901008;
            rewardGil      = 320;
            rewardExp      = 2200;
            sourceIdsByAim = { { { 60901000, 60901001, 60901002, 60901003, 60901004, 60901005, 60901006, 60901007 }, {}, {}, {} } };
            break;
        case 10902:
            targets        = { 9, 0, 0, 0 };
            level          = 40;
            firstMarker    = 60902009;
            rewardGil      = 320;
            rewardExp      = 2200;
            sourceIdsByAim = { { { 60902000, 60902001, 60902002, 60902003, 60902004, 60902005, 60902006, 60902007, 60902008 }, {}, {}, {} } };
            break;
        case 10904:
            targets        = { 3, 4, 2, 0 };
            level          = 40;
            firstMarker    = 60904009;
            sourceIdsByAim = { { { 60904000, 60904001, 60904002 }, { 60904003, 60904004, 60904005, 60904006 }, { 60904007, 60904008 }, {} } };
            break;
        case 10921:
            targets        = { 3, 9, 0, 0 };
            level          = 40;
            firstMarker    = 60921012;
            rewardGil      = 320;
            rewardExp      = 2200;
            sourceIdsByAim = { { { 60921000, 60921004, 60921008 }, { 60921001, 60921002, 60921003, 60921005, 60921006, 60921007, 60921009, 60921010, 60921011 }, {}, {} } };
            break;
        case 10922:
            targets        = { 7, 1, 0, 0 };
            level          = 40;
            firstMarker    = 60922008;
            rewardGil      = 320;
            rewardExp      = 2200;
            sourceIdsByAim = { { { 60922000, 60922001, 60922002, 60922003, 60922004, 60922005, 60922006 }, { 60922007 }, {}, {} } };
            break;
        case 10924:
            targets        = { 6, 8, 10, 0 };
            level          = 40;
            firstMarker    = 60924010;
            sourceIdsByAim = { { { 60924000, 60924001, 60924002, 60924003, 60924004, 60924005 }, { 60924006, 60924007 }, { 60924008, 60924009 }, {} } };
            break;
        case 10925:
            targets        = { 4, 0, 0, 0 };
            level          = 40;
            firstMarker    = 60925008;
            rewardGil      = 280;
            rewardExp      = 1800;
            sourceIdsByAim = { { { 60925000, 60925001, 60925002, 60925003, 60925004, 60925005, 60925006, 60925007 }, {}, {}, {} } };
            break;
        case 11421:
            targets        = { 3, 6, 0, 0 };
            level          = 30;
            firstMarker    = 61421009;
            rewardGil      = 240;
            rewardExp      = 1650;
            sourceIdsByAim = { { { 61421000, 61421003, 61421006 }, { 61421001, 61421002, 61421004, 61421005, 61421007, 61421008 }, {}, {} } };
            break;
        case 11424:
            targets        = { 3, 6, 3, 0 };
            level          = 30;
            firstMarker    = 61424012;
            sourceIdsByAim = { { { 61424000, 61424001, 61424002 }, { 61424003, 61424004, 61424005, 61424006, 61424007, 61424008 }, { 61424009, 61424010, 61424011 }, {} } };
            break;
        case 11425:
            targets        = { 2, 4, 2, 0 };
            level          = 30;
            firstMarker    = 61425008;
            sourceIdsByAim = { { { 61425000, 61425001 }, { 61425002, 61425003, 61425004, 61425005 }, { 61425006, 61425007 }, {} } };
            break;
        case 11681:
            targets        = { 10, 0, 0, 0 };
            level          = 30;
            firstMarker    = 61681010;
            rewardGil      = 240;
            rewardExp      = 1650;
            sourceIdsByAim = { { { 61681000, 61681001, 61681002, 61681003, 61681004, 61681005, 61681006, 61681007, 61681008, 61681009 }, {}, {}, {} } };
            break;
        case 11682:
            targets        = { 9, 1, 0, 0 };
            level          = 30;
            firstMarker    = 61682010;
            rewardGil      = 240;
            rewardExp      = 1650;
            sourceIdsByAim = { { { 61682000, 61682001, 61682002, 61682003, 61682004, 61682005, 61682006, 61682007, 61682008 }, { 61682009 }, {}, {} } };
            break;
        case 11684:
            targets        = { 6, 2, 0, 0 };
            level          = 30;
            firstMarker    = 61684008;
            rewardGil      = 240;
            rewardExp      = 1650;
            sourceIdsByAim = { { { 61684000, 61684001, 61684002, 61684003, 61684004, 61684005 }, { 61684006, 61684007 }, {}, {} } };
            break;
        case 11685:
            targets        = { 2, 0, 2, 0 };
            level          = 30;
            firstMarker    = 61685006;
            rewardGil      = 210;
            rewardExp      = 1350;
            sourceIdsByAim = { { { 61685000, 61685002, 61685004 }, {}, { 61685001, 61685003, 61685005 }, {} } };
            break;
        case 11701:
            targets        = { 5, 0, 0, 0 };
            level          = 40;
            firstMarker    = 61701005;
            rewardGil      = 280;
            rewardExp      = 1800;
            sourceIdsByAim = { { { 61701000, 61701001, 61701002, 61701003, 61701004 }, {}, {}, {} } };
            break;
        case 11704:
            targets        = { 3, 4, 0, 0 };
            level          = 40;
            firstMarker    = 61704004;
            rewardGil      = 320;
            rewardExp      = 2200;
            sourceIdsByAim = { { { 61704000, 61704001, 61704002 }, { 61704003 }, {}, {} } };
            break;
        case 11705:
            targets        = { 2, 0, 2, 0 };
            level          = 40;
            firstMarker    = 61705008;
            rewardGil      = 280;
            rewardExp      = 1800;
            sourceIdsByAim = { { { 61705000, 61705002, 61705004, 61705006 }, {}, { 61705001, 61705003, 61705005, 61705007 }, {} } };
            break;
        case 11721:
            targets        = { 4, 4, 0, 0 };
            level          = 40;
            firstMarker    = 61721008;
            rewardGil      = 320;
            rewardExp      = 2200;
            sourceIdsByAim = { { { 61721000, 61721002, 61721004, 61721006 }, { 61721001, 61721003, 61721005, 61721007 }, {}, {} } };
            break;
        case 11722:
            targets        = { 8, 0, 0, 0 };
            level          = 40;
            firstMarker    = 61722008;
            rewardGil      = 320;
            rewardExp      = 2200;
            sourceIdsByAim = { { { 61722000, 61722001, 61722002, 61722003, 61722004, 61722005, 61722006, 61722007 }, {}, {}, {} } };
            break;
        case 11724:
            targets        = { 6, 8, 0, 0 };
            level          = 40;
            firstMarker    = 61724008;
            rewardGil      = 320;
            rewardExp      = 2200;
            sourceIdsByAim = { { { 61724000, 61724001, 61724002, 61724003, 61724004, 61724005 }, { 61724006, 61724007 }, {}, {} } };
            break;
        case 11725:
            targets        = { 2, 0, 2, 0 };
            level          = 40;
            firstMarker    = 61725008;
            rewardGil      = 280;
            rewardExp      = 1800;
            sourceIdsByAim = { { { 61725000, 61725002, 61725004, 61725006 }, {}, { 61725001, 61725003, 61725005, 61725007 }, {} } };
            break;
        case 12221:
            targets        = { 10, 0, 0, 0 };
            level          = 30;
            firstMarker    = 62221010;
            rewardGil      = 240;
            rewardExp      = 1650;
            sourceIdsByAim = { { { 62221000, 62221001, 62221002, 62221003, 62221004, 62221005, 62221006, 62221007, 62221008, 62221009 }, {}, {}, {} } };
            break;
        case 12224:
            targets        = { 6, 8, 0, 0 };
            level          = 30;
            firstMarker    = 62224008;
            rewardGil      = 240;
            rewardExp      = 1650;
            sourceIdsByAim = { { { 62224000, 62224001, 62224002, 62224003, 62224004, 62224005 }, { 62224006, 62224007 }, {}, {} } };
            break;
        case 12225:
            targets        = { 6, 7, 0, 0 };
            level          = 30;
            firstMarker    = 62225007;
            rewardGil      = 240;
            rewardExp      = 1650;
            sourceIdsByAim = { { { 62225000, 62225001, 62225002, 62225003, 62225004, 62225005 }, { 62225006 }, {}, {} } };
            break;
        case 12481:
            targets        = { 5, 5, 0, 0 };
            level          = 30;
            firstMarker    = 62481010;
            rewardGil      = 240;
            rewardExp      = 1650;
            sourceIdsByAim = { { { 62481000, 62481002, 62481004, 62481006, 62481008 }, { 62481001, 62481003, 62481005, 62481007, 62481009 }, {}, {} } };
            break;
        case 12482:
            targets        = { 9, 1, 1, 0 };
            level          = 30;
            firstMarker    = 62482011;
            rewardGil      = 240;
            rewardExp      = 1650;
            sourceIdsByAim = { { { 62482000, 62482001, 62482002, 62482003, 62482004, 62482005, 62482006, 62482007, 62482008 }, { 62482009 }, { 62482010 }, {} } };
            break;
        case 12484:
            targets        = { 6, 8, 0, 0 };
            level          = 30;
            firstMarker    = 62484008;
            rewardGil      = 240;
            rewardExp      = 1650;
            sourceIdsByAim = { { { 62484000, 62484001, 62484002, 62484003, 62484004, 62484005 }, { 62484006, 62484007 }, {}, {} } };
            break;
        case 12485:
            targets        = { 1, 0, 1, 0 };
            level          = 30;
            firstMarker    = 62485006;
            rewardGil      = 150;
            rewardExp      = 750;
            sourceIdsByAim = { { { 62485000, 62485002, 62485004 }, {}, { 62485001, 62485003, 62485005 }, {} } };
            break;
        case 12501:
            targets        = { 6, 0, 0, 0 };
            level          = 40;
            firstMarker    = 62501006;
            rewardGil      = 320;
            rewardExp      = 2200;
            sourceIdsByAim = { { { 62501000, 62501001, 62501002, 62501003, 62501004, 62501005 }, {}, {}, {} } };
            break;
        case 12502:
            targets        = { 7, 1, 0, 0 };
            level          = 40;
            firstMarker    = 62502008;
            rewardGil      = 320;
            rewardExp      = 2200;
            sourceIdsByAim = { { { 62502000, 62502001, 62502002, 62502003, 62502004, 62502005, 62502006 }, { 62502007 }, {}, {} } };
            break;
        case 12504:
            targets        = { 6, 8, 0, 0 };
            level          = 40;
            firstMarker    = 62504008;
            rewardGil      = 320;
            rewardExp      = 2200;
            sourceIdsByAim = { { { 62504000, 62504001, 62504002, 62504003, 62504004, 62504005 }, { 62504006, 62504007 }, {}, {} } };
            break;
        case 12505:
            targets        = { 4, 0, 0, 0 };
            level          = 40;
            firstMarker    = 62505008;
            rewardGil      = 280;
            rewardExp      = 1800;
            sourceIdsByAim = { { { 62505000, 62505001, 62505002, 62505003, 62505004, 62505005, 62505006, 62505007 }, {}, {}, {} } };
            break;
        case 12521:
            targets        = { 5, 0, 0, 0 };
            level          = 40;
            firstMarker    = 62521005;
            rewardGil      = 280;
            rewardExp      = 1800;
            sourceIdsByAim = { { { 62521000, 62521001, 62521002, 62521003, 62521004 }, {}, {}, {} } };
            break;
        case 12524:
            targets        = { 4, 5, 6, 0 };
            level          = 40;
            firstMarker    = 62524006;
            sourceIdsByAim = { { { 62524000, 62524001, 62524002, 62524003 }, { 62524004 }, { 62524005 }, {} } };
            break;
        case 13021:
            targets        = { 8, 0, 0, 0 };
            level          = 30;
            firstMarker    = 63021008;
            rewardGil      = 240;
            rewardExp      = 1650;
            sourceIdsByAim = { { { 63021000, 63021001, 63021002, 63021003, 63021004, 63021005, 63021006, 63021007 }, {}, {}, {} } };
            break;
        case 13024:
            targets        = { 3, 5, 0, 0 };
            level          = 30;
            firstMarker    = 63024005;
            rewardGil      = 240;
            rewardExp      = 1650;
            sourceIdsByAim = { { { 63024000, 63024001, 63024002 }, { 63024003, 63024004 }, {}, {} } };
            break;
        case 13025:
            targets        = { 1, 3, 0, 0 };
            level          = 30;
            firstMarker    = 63025003;
            rewardGil      = 210;
            rewardExp      = 1350;
            sourceIdsByAim = { { { 63025000 }, { 63025001, 63025002 }, {}, {} } };
            break;
        case 13026:
            targets        = { 2, 0, 0, 0 };
            level          = 30;
            firstMarker    = 63026003;
            rewardGil      = 150;
            rewardExp      = 750;
            sourceIdsByAim = { { { 63026000, 63026001, 63026002 }, {}, {}, {} } };
            break;
        case 10905:
            targets        = { 4, 0, 0, 0 };
            level          = 40;
            firstMarker    = 60905008;
            sourceIdsByAim = { { { 60905000, 60905001, 60905002, 60905003, 60905004, 60905005, 60905006, 60905007 }, {}, {}, {} } };
            break;
        case 10909:
            targets        = { 3, 0, 0, 0 };
            level          = 40;
            firstMarker    = 60909003;
            sourceIdsByAim = { { { 60909000, 60909001, 60909002 }, {}, {}, {} } };
            break;
        case 10929:
            targets        = { 3, 0, 0, 0 };
            level          = 40;
            firstMarker    = 60929003;
            sourceIdsByAim = { { { 60929000, 60929001, 60929002 }, {}, {}, {} } };
            break;
        case 11426:
            targets        = { 4, 0, 0, 0 };
            level          = 30;
            firstMarker    = 61426006;
            sourceIdsByAim = { { { 61426000, 61426001, 61426002, 61426003, 61426004, 61426005 }, {}, {}, {} } };
            break;
        case 11707:
            targets        = { 1, 0, 0, 0 };
            level          = 40;
            firstMarker    = 61707001;
            sourceIdsByAim = { { { 61707000 }, {}, {}, {} } };
            break;
        case 11708:
            targets        = { 2, 0, 0, 0 };
            level          = 40;
            firstMarker    = 61708002;
            sourceIdsByAim = { { { 61708000, 61708001 }, {}, {}, {} } };
            break;
        case 11709:
            targets        = { 9, 0, 0, 0 };
            level          = 40;
            firstMarker    = 61709009;
            sourceIdsByAim = { { { 61709000, 61709001, 61709002, 61709003, 61709004, 61709005, 61709006, 61709007, 61709008 }, {}, {}, {} } };
            break;
        case 11727:
            targets        = { 1, 0, 0, 0 };
            level          = 40;
            firstMarker    = 61727001;
            sourceIdsByAim = { { { 61727000 }, {}, {}, {} } };
            break;
        case 11728:
            targets        = { 2, 0, 0, 0 };
            level          = 40;
            firstMarker    = 61728002;
            sourceIdsByAim = { { { 61728000, 61728001 }, {}, {}, {} } };
            break;
        case 11729:
            targets        = { 3, 0, 0, 0 };
            level          = 40;
            firstMarker    = 61729003;
            sourceIdsByAim = { { { 61729000, 61729001, 61729002 }, {}, {}, {} } };
            break;
        case 12226:
            targets        = { 2, 0, 0, 0 };
            level          = 30;
            firstMarker    = 62226003;
            sourceIdsByAim = { { { 62226000, 62226001, 62226002 }, {}, {}, {} } };
            break;
        case 12509:
            targets        = { 3, 0, 0, 0 };
            level          = 40;
            firstMarker    = 62509003;
            sourceIdsByAim = { { { 62509000, 62509001, 62509002 }, {}, {}, {} } };
            break;
        case 12525:
            targets        = { 4, 0, 0, 0 };
            level          = 40;
            firstMarker    = 62525008;
            sourceIdsByAim = { { { 62525000, 62525001, 62525002, 62525003, 62525004, 62525005, 62525006, 62525007 }, {}, {}, {} } };
            break;
        case 12529:
            targets        = { 2, 0, 0, 0 };
            level          = 40;
            firstMarker    = 62529002;
            sourceIdsByAim = { { { 62529000, 62529001 }, {}, {}, {} } };
            break;
        case 10906:
            targets        = { 0, 0, 0, 0 };
            level          = 40;
            firstMarker    = 60906000;
            sourceIdsByAim = { { {}, {}, {}, {} } };
            break;
        case 10907:
            targets        = { 1, 0, 0, 0 };
            level          = 40;
            firstMarker    = 60907001;
            sourceIdsByAim = { { { 60907000 }, {}, {}, {} } };
            break;
        case 10908:
            targets        = { 0, 0, 0, 0 };
            level          = 40;
            firstMarker    = 60908000;
            sourceIdsByAim = { { {}, {}, {}, {} } };
            break;
        case 10927:
            targets        = { 2, 0, 0, 0 };
            level          = 40;
            firstMarker    = 60927002;
            sourceIdsByAim = { { { 60927000, 60927001 }, {}, {}, {} } };
            break;
        case 10928:
            targets        = { 0, 0, 0, 0 };
            level          = 40;
            firstMarker    = 60928000;
            sourceIdsByAim = { { {}, {}, {}, {} } };
            break;
        case 12507:
            targets        = { 0, 0, 0, 0 };
            level          = 40;
            firstMarker    = 62507000;
            sourceIdsByAim = { { {}, {}, {}, {} } };
            break;
        case 12508:
            targets        = { 1, 1, 0, 0 };
            level          = 40;
            firstMarker    = 62508002;
            sourceIdsByAim = { { { 62508000 }, { 62508001 }, {}, {} } };
            break;
        case 12527:
            targets        = { 0, 0, 0, 0 };
            level          = 40;
            firstMarker    = 62527000;
            sourceIdsByAim = { { {}, {}, {}, {} } };
            break;
        case 12528:
            targets        = { 2, 0, 0, 0 };
            level          = 40;
            firstMarker    = 62528002;
            sourceIdsByAim = { { { 62528000, 62528001 }, {}, {}, {} } };
            break;
    }
    return { bloodshore, campTranquil, emeraldMoss, skullValley, horizon, drybone, blackBrush, bentbranch, zoneId, sourceIdsByAim, targets, level, firstMarker, secondAimTarget, rewardGil, rewardExp };
}

void CheckGuildleveBattleCatalog(
    const bahamut::map::MapStaticData&               data,
    const std::uint16_t                              guildleveId,
    const std::uint32_t                              zoneId,
    const std::array<std::uint8_t, 4>&               targets,
    const std::uint16_t                              level,
    const std::uint32_t                              firstMarker,
    const std::array<std::vector<std::uint32_t>, 4>& sourceIdsByAim)
{
    INFO(guildleveId);
    const auto row = std::find_if(data.guildleves.begin(), data.guildleves.end(), [guildleveId](const auto& entry)
                                  {
                                      return entry.guildleveId == guildleveId;
                                  });
    REQUIRE(row != data.guildleves.end());
    CHECK(row->level == level);
    const std::array<std::int8_t, 4> actualTargets{ row->aim1, row->aim2, row->aim3, row->aim4 };
    CHECK(std::equal(actualTargets.begin(), actualTargets.end(), targets.begin()));
    REQUIRE(row->placement);
    const auto& placement = *row->placement;
    const auto  areaName  = "SimpleContentGL" + std::to_string(guildleveId);
    CHECK(placement.contentAreaName == areaName);
    REQUIRE((placement.targetActorClassesByAim || placement.targetActorClasses));
    if (placement.targetBattleNpcIdsByAim)
    {
        CHECK(*placement.targetBattleNpcIdsByAim == sourceIdsByAim);
    }
    // Revealed-pair decoys are extra hostile spawn points outside the roster.
    if (placement.reveal)
    {
        for (const auto& pair : placement.reveal->pairs)
        {
            for (const auto id : pair.decoys)
            {
                const auto* decoy = data.mobSpawnPoints.Find(zoneId, areaName, id);
                REQUIRE(decoy);
                CHECK(decoy->isHostile);
            }
        }
    }
    for (std::size_t aim = 0; aim < sourceIdsByAim.size(); ++aim)
    {
        for (const auto id : sourceIdsByAim[aim])
        {
            const auto* source = data.mobSpawnPoints.Find(zoneId, areaName, id);
            REQUIRE(source);
            // An ally stands with the player. Every other roster member is hostile.
            const bool ally = placement.allies && std::any_of(placement.allies->begin(), placement.allies->end(), [id](const auto& entry)
                                                              {
                                                                  return entry.battleNpcId == id;
                                                              });
            CHECK(source->isHostile != ally);
            const auto& classes = placement.targetActorClassesByAim ? (*placement.targetActorClassesByAim)[aim] : *placement.targetActorClasses;
            CHECK(std::find(classes.begin(), classes.end(), source->actorClassId) != classes.end());
        }
    }
    for (std::size_t index = 0; index < placement.markers.size(); ++index)
    {
        const auto& marker = placement.markers[index];
        CHECK(marker.index == index);
        CHECK(marker.zoneId == zoneId);
        CHECK(marker.anchorBattleNpcId == firstMarker + index);
        CHECK(marker.radius == 15.0);
        const auto* source = data.mobSpawnPoints.Find(zoneId, areaName, firstMarker + static_cast<std::uint32_t>(index));
        REQUIRE(source);
        CHECK_FALSE(source->isHostile);
        CHECK(source->actorClassId == 1290003);
        // Spawn decoding projects coordinates to float before storing them as doubles.
        CHECK(source->position.x == static_cast<float>(marker.x));
        CHECK(source->position.y == static_cast<float>(marker.y));
        CHECK(source->position.z == static_cast<float>(marker.z));
    }
}

static bool HasSendFrom(const bahamut::test::EventCallResult& call, const bahamut::protocol::MapServerOpcode opcode, const std::uint32_t sourceId)
{
    return std::any_of(call.clientSends.begin(), call.clientSends.end(), [opcode, sourceId](const bahamut::test::ClientSendView& send)
                       {
                           return send.sourceId == sourceId && send.opcode == static_cast<std::uint16_t>(opcode);
                       });
}

// Answers the area Director's kick the way the client does. The run has no zone-in to carry the
// Director, so it must reach the client ahead of the kick that names it; the reply is read back
// from the kick itself.
static std::uint32_t AnswerAreaDirectorKick(bahamut::test::TestPlayer& player, const bahamut::test::EventCallResult& resumed)
{
    using bahamut::protocol::MapServerOpcode;
    const auto kick = std::find_if(resumed.clientSends.begin(), resumed.clientSends.end(), [](const bahamut::test::ClientSendView& send)
                                   {
                                       return send.opcode == static_cast<std::uint16_t>(MapServerOpcode::KickEvent);
                                   });
    REQUIRE(kick != resumed.clientSends.end());
    REQUIRE(kick->payload.size() > 0x30);
    const std::uint32_t areaDirector = ReadUInt32At(kick->payload, 4);
    REQUIRE(areaDirector != 0);
    // A true flag stages a Notice target that this event never clears.
    CHECK(kick->payload[0x30] == 0x04);
    CHECK(areaDirector == player.FindDirector("Guildleve/GuildleveContentArea"));
    // The server script name has no client class, so the spawn must name one the client has.
    CHECK(std::any_of(resumed.clientSends.begin(), kick, [areaDirector](const bahamut::test::ClientSendView& send)
                      {
                          constexpr std::string_view kClientClass = "/Director/Quest/QuestDirectorMan0g001";
                          return send.sourceId == areaDirector &&
                                 send.opcode == static_cast<std::uint16_t>(MapServerOpcode::ActorInstantiate) &&
                                 std::search(send.payload.begin(), send.payload.end(), kClientClass.begin(), kClientClass.end()) != send.payload.end();
                      }));
    CHECK(std::none_of(resumed.clientSends.begin(), kick, [areaDirector](const bahamut::test::ClientSendView& send)
                       {
                           return send.sourceId == areaDirector && send.opcode == static_cast<std::uint16_t>(MapServerOpcode::SetEventStatus);
                       }));
    for (const auto opcode : { MapServerOpcode::AddActor, MapServerOpcode::ActorInstantiate })
    {
        CHECK(std::any_of(resumed.clientSends.begin(), kick, [areaDirector, opcode](const bahamut::test::ClientSendView& send)
                          {
                              return send.sourceId == areaDirector && send.opcode == static_cast<std::uint16_t>(opcode);
                          }));
    }
    const auto        nameEnd = std::find(kick->payload.begin() + 0x10, kick->payload.begin() + 0x30, std::uint8_t{ 0 });
    const std::string eventName(kick->payload.begin() + 0x10, nameEnd);
    CHECK(eventName == "noticeEvent");
    REQUIRE(player.StartEvent(areaDirector, eventName, kick->payload[8]).succeeded);
    return areaDirector;
}

// The hostile actors a run shows that are still alive.
std::vector<bahamut::map::MapContentActorState> LiveHostiles(bahamut::test::TestApplication& app, const std::uint32_t sessionId)
{
    std::vector<bahamut::map::MapContentActorState> live;
    const auto*                                     session = app.Runtime().Sessions().GetSession(sessionId);
    if (session == nullptr || session->contentAreas.empty())
    {
        return live;
    }
    for (const auto& actor : session->contentAreas.front().spawnedActors)
    {
        const auto* mob = app.Runtime().Mobs().Get(actor.actorId);
        if (actor.isHostile && mob != nullptr && mob->Hp() > 0)
        {
            live.push_back(actor);
        }
    }
    return live;
}

// One second of run time, then the content beat that releases stages and reveals pairs.
void ContentBeat(bahamut::test::TestPlayer& player)
{
    player.TickEventCoroutines(1000);
    player.TickContentUpdate();
}

// Kills what a directed run shows, one beat per round, until the journal reaches its targets.
void DriveDirectedClear(bahamut::test::TestApplication& app, bahamut::test::TestPlayer& player, const std::uint32_t sessionId, const std::array<std::uint8_t, 4>& targets)
{
    const auto* session = app.Runtime().Sessions().GetSession(sessionId);
    REQUIRE(session);
    for (int round = 0; round < 60; ++round)
    {
        // The beat first, so every spawn has been seen alive before it dies.
        ContentBeat(player);
        if (session->character->regionalGuildleves.front().aimCurrent == targets)
        {
            return;
        }
        for (const auto& actor : LiveHostiles(app, sessionId))
        {
            app.DamageMob(actor.actorId, sessionId, 65535);
        }
    }
    FAIL("directed run did not reach its targets");
}

// Hits each decoy of a revealed-pair roster, then runs the beat that swaps in the real enemies.
void RevealDecoys(bahamut::test::TestApplication& app, bahamut::test::TestPlayer& player, const std::uint32_t sessionId, const bahamut::map::data::guildleves::Placement& placement)
{
    ContentBeat(player);
    for (const auto& actor : LiveHostiles(app, sessionId))
    {
        if (bahamut::map::data::guildleves::IsRevealDecoy(placement, actor.battleNpcId))
        {
            app.DamageMob(actor.actorId, sessionId, 65535);
        }
    }
    ContentBeat(player);
}

// Hostile members a run shows before its first beat: the first stage, or the roster with its
// revealed members swapped for their decoys.
std::size_t InitialHostileCount(const bahamut::map::data::guildleves::Placement& placement, const std::size_t rosterSize)
{
    if (placement.stages)
    {
        return placement.stages->front().size();
    }
    std::size_t count = rosterSize;
    if (placement.reveal)
    {
        for (const auto& pair : placement.reveal->pairs)
        {
            count = count + pair.decoys.size() - pair.revealed.size();
        }
    }
    return count;
}

void ExerciseGuildleveCampEntry(const std::uint16_t guildleveId, const bool probeRewardElapsed = false, const bool claimAtCamp = false)
{
    const auto [bloodshore, campTranquil, emeraldMoss, skullValley, horizon, drybone, blackBrush, bentbranch, zoneId, sourceIdsByAim, targets, level, firstMarker, secondAimTarget, rewardGil, rewardExp] = ExpectedGuildleveCampEntry(guildleveId);
    const auto                     targetCount                                                                                                                                                            = std::accumulate(targets.begin(), targets.end(), std::size_t{ 0 });
    const auto                     areaName                                                                                                                                                               = "SimpleContentGL" + std::to_string(guildleveId);
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    const auto&                    staticData = *bahamut::test::ProductionMapStaticData();
    const auto                     leveRow    = std::find_if(staticData.guildleves.begin(), staticData.guildleves.end(), [guildleveId](const auto& entry)
                                                             {
                                          return entry.guildleveId == guildleveId;
                                                             });
    REQUIRE(leveRow != staticData.guildleves.end());
    REQUIRE(leveRow->placement);
    // Staged and revealed runs show only part of their roster at first and finish through
    // content beats.
    const bool        directed     = leveRow->placement->stages || leveRow->placement->reveal;
    const std::size_t rosterSize   = leveRow->placement->targetBattleNpcIdsByAim ? std::accumulate(leveRow->placement->targetBattleNpcIdsByAim->begin(), leveRow->placement->targetBattleNpcIdsByAim->end(), std::size_t{ 0 }, [](const auto total, const auto& ids)
                                                                                                   {
                                                                                                     return total + ids.size();
                                                                                                   })
                                                                                 : targetCount;
    const std::size_t shownTargets = InitialHostileCount(*leveRow->placement, rosterSize);
    for (const std::uint32_t id : { 0x100U, 0x200U })
    {
        bahamut::test::PlayerSpec spec;
        spec.sessionId      = id;
        spec.name           = id == 0x100 ? "Leve First" : "Leve Second";
        spec.zoneId         = zoneId;
        spec.position       = campTranquil ? (id == 0x100 ? bahamut::map::CharacterPosition{ 734.000, -12.000, 1126.000, 0.000 } : bahamut::map::CharacterPosition{ 991.000, -11.000, 600.000, 0.000 }) : bloodshore ? (id == 0x100 ? bahamut::map::CharacterPosition{ 1123.290, 45.700, -928.690, 0.000 } : bahamut::map::CharacterPosition{ 1628.000, 62.000, -449.000, 0.000 })
                                                                                                                                                                                                      : emeraldMoss  ? (id == 0x100 ? bahamut::map::CharacterPosition{ -1052.000, 20.600, -1760.000, 0.000 } : bahamut::map::CharacterPosition{ -885.977, 34.565, -2187.336, -0.523 })
                                                                                                                                                                                                      : drybone      ? (id == 0x100 ? bahamut::map::CharacterPosition{ 1249.810, 264.000, -544.045, 0.000 } : bahamut::map::CharacterPosition{ 2015.000, 248.000, 64.000, 0.000 })
                                                                                                                                                                                                      : horizon      ? (id == 0x100 ? bahamut::map::CharacterPosition{ -1314.650, 56.021, -145.546, 0.000 } : bahamut::map::CharacterPosition{ -866.000, 89.000, 376.000, 0.000 })
                                                                                                                                                                                                      : skullValley  ? (id == 0x100 ? bahamut::map::CharacterPosition{ -991.880, 61.710, -1120.790, 0.000 } : bahamut::map::CharacterPosition{ -636.000, 48.800, -1287.000, 0.000 })
                                                                                                                                                                                                      : bentbranch   ? (id == 0x100 ? bahamut::map::CharacterPosition{ 288.000, 4.000, -543.928, 0.000 } : bahamut::map::CharacterPosition{ -94.070, 4.000, -543.160, 0.000 })
                                                                                                                                                                                                      : blackBrush   ? (id == 0x100 ? bahamut::map::CharacterPosition{ 35.806, 200.000, -479.864, 0.000 } : bahamut::map::CharacterPosition{ 639.000, 185.000, 122.000, 0.000 })
                                                                                                                                                                                                      : id == 0x100  ? bahamut::map::CharacterPosition{ 29.970, 45.830, -35.470, 0.000 }
                                                                                                                                                                                                                     : bahamut::map::CharacterPosition{ 582.470, 54.520, -1.200, 0.000 };
        spec.mainSkill      = 3;
        spec.mainSkillLevel = level;
        spec.gmLevel        = 3;
        bahamut::test::TestRegionalGuildleveSpec accepted;
        accepted.guildleveId = guildleveId;
        accepted.aimTargets  = targets;
        spec.regionalGuildleves.push_back(accepted);
        auto character                                 = bahamut::test::MakeTestCharacter(spec);
        character.regionalGuildleves.front().rewardGil = rewardGil;
        character.regionalGuildleves.front().rewardExp = rewardExp;
        app.RegisterCharacter(std::move(character));
    }
    bahamut::test::TestPlayer first(app, 0x100), second(app, 0x200);
    const auto                camp = bahamut::test::ProductionScriptActorId(zoneId, campTranquil ? "Camp_Tranquil_Aetheryte" : bloodshore ? "Camp_Bloodshore_Aetheryte"
                                                                                                                           : emeraldMoss  ? "Camp_Emeraldmoss_Aetheryte"
                                                                                                                           : drybone      ? "Camp_Drybone_Aetheryte"
                                                                                                                           : horizon      ? "Camp_Horizon_Aetheryte"
                                                                                                                           : skullValley  ? "Camp_Skullvalley_Aetheryte"
                                                                                                                           : bentbranch   ? "Camp_Bentbranch_Aetheryte"
                                                                                                                           : blackBrush   ? "Camp_Blackbrush_Aetheryte"
                                                                                                                                          : "Camp_Beardedrock_Aetheryte");
    REQUIRE(camp != 0);
    auto enter = [&](bahamut::test::TestPlayer& player, std::uint32_t id)
    {
        REQUIRE(player.Login().succeeded);
        // The run starts in the zone the client has already finished loading; the owner's duty
        // stream and the zone's actor presentation both wait for that zone-in.
        REQUIRE(CompleteZoneIn(app.Runtime(), id));
        const auto entryActor = id == 0x100 ? camp : bahamut::test::ProductionScriptActorId(zoneId, campTranquil ? "Silentarbor_Aetherytegate" : bloodshore ? "Tigerhelm_Aetherytegate"
                                                                                                                                             : emeraldMoss  ? "Treespeak_Aetherytegate"
                                                                                                                                             : drybone      ? "Sandgate_Aetherytegate"
                                                                                                                                             : horizon      ? "Nophicaswells_Aetherytegate"
                                                                                                                                             : skullValley  ? "Woadwhisper_Aetherytegate"
                                                                                                                                             : bentbranch   ? "Humblehearth_Aetherytegate"
                                                                                                                                             : blackBrush   ? "Cactusbasin_Aetherytegate"
                                                                                                                                                            : "Cedarwood_Aetherytegate");
        REQUIRE(entryActor != 0);
        player.SeedStreamedActor(entryActor);
        REQUIRE(player.StartEvent(entryActor, "talkDefault", 2).succeeded);
        REQUIRE(player.UpdateEvent(entryActor, 2, { 0x00, 0xff, 0xff, 0xff, 0xff, 0x0f }).succeeded);
        REQUIRE(player.UpdateEvent(entryActor, 2, { 0x00, 0, 0, 0, 0, 0x00, 0, 0, static_cast<std::uint8_t>(guildleveId >> 8), static_cast<std::uint8_t>(guildleveId & 0xff), 0x0f }).succeeded);
        REQUIRE(player.UpdateEvent(entryActor, 2, { 0x00, 0, 0, 0, 0, 0x03, 0x0f }).succeeded);
        REQUIRE(player.UpdateEvent(entryActor, 2, { 0x00, 0, 0, 0, 3, 0x0f }).succeeded);
        REQUIRE(player.UpdateEvent(entryActor, 2, { 0x00, 0, 0, 0, 3, 0x0f }).succeeded);
        const auto master = player.FindDirector("Guildleve/PrivateGLBattleSweepNormal");
        REQUIRE(master != 0);
        CHECK(player.CurrentPrivateAreaType() == 0);
        CHECK(player.CurrentPrivateAreaType() == 0);
        const auto resumed = player.AdvanceEventTime(3.0);
        INFO(resumed.errorName);
        REQUIRE(resumed.succeeded);
        // The run stays in the player's zone: no private area, no instance stamp.
        CHECK(player.CurrentPrivateAreaName().empty());
        const auto* entered = app.Runtime().Sessions().GetSession(id);
        REQUIRE(entered);
        CHECK(entered->zoneId == zoneId);
        CHECK(entered->character->currentContentInstanceId == 0);
        REQUIRE(entered->contentAreas.size() == 1);
        CHECK(entered->contentAreas.front().inPlace);
        CHECK(entered->contentAreas.front().areaName == areaName);
        REQUIRE(AnswerAreaDirectorKick(player, resumed) != 0);
        return master;
    };
    const auto firstMaster   = enter(first, 0x100);
    const auto secondMaster  = enter(second, 0x200);
    auto*      firstSession  = app.Runtime().Sessions().GetSession(0x100);
    auto*      secondSession = app.Runtime().Sessions().GetSession(0x200);
    REQUIRE(firstSession);
    REQUIRE(secondSession);
    REQUIRE(firstSession->contentAreas.size() == 1);
    REQUIRE(secondSession->contentAreas.size() == 1);
    const auto firstArea  = firstSession->contentAreas.front();
    const auto secondArea = secondSession->contentAreas.front();
    CHECK(firstArea.guildleveDirectorActorId == firstMaster);
    CHECK(secondArea.guildleveDirectorActorId == secondMaster);
    CHECK(firstArea.guildleveAttemptCount == 1);
    CHECK(firstArea.guildleveId == guildleveId);
    CHECK(firstArea.directorActorId != firstMaster);
    CHECK(bahamut::map::ContentInstanceIdOf(firstArea) != bahamut::map::ContentInstanceIdOf(secondArea));
    REQUIRE(firstArea.spawnedActors.size() == shownTargets + 3);
    REQUIRE(secondArea.spawnedActors.size() == shownTargets + 3);
    // The owner holds every leve mob's spawn data at any distance.
    for (const auto& actor : firstArea.spawnedActors)
    {
        CHECK(app.Runtime().Mobs().Get(actor.actorId) != nullptr);
        CHECK(std::find(firstSession->streamedActorIds.begin(), firstSession->streamedActorIds.end(), actor.actorId) != firstSession->streamedActorIds.end());
    }
    for (const auto& actor : firstArea.spawnedActors)
    {
        CHECK(std::none_of(secondArea.spawnedActors.begin(), secondArea.spawnedActors.end(), [&actor](const auto& other)
                           {
                               return other.actorId == actor.actorId;
                           }));
        if (!actor.isHostile)
        {
            REQUIRE(actor.eventConditions);
            REQUIRE(actor.eventConditions->pushWithCircleEventConditions.size() == 1);
            const auto& circle = actor.eventConditions->pushWithCircleEventConditions.front();
            CHECK(circle.conditionName == "guildleveArea" + std::to_string(actor.battleNpcId - firstMarker));
            CHECK(circle.radius == 15.0F);
            CHECK(circle.outwards);
            CHECK(circle.silent);
            CHECK(circle.isEnabled);
        }
    }
    REQUIRE(first.DriveSignal("battleComplete").succeeded);
    CHECK(first.CurrentPrivateAreaType() == 0);
    CHECK(firstSession->character->regionalGuildleves.front().state == bahamut::map::CharacterRegionalGuildleve::AttemptState::Active);
    constexpr std::uint32_t kBackdatedSeconds = 7;
    std::uint32_t           backdatedStart    = 0;
    if (probeRewardElapsed || claimAtCamp)
    {
        // Age the run so the elapsed seconds differ from zero and from any absolute timestamp.
        backdatedStart = firstSession->character->regionalGuildleves.front().startTime - kBackdatedSeconds;
        REQUIRE(bahamut::db::PreparedStmt("UPDATE chara_quest_guildleve_regional SET start_time=? WHERE character_id=? AND guildleve_id=?", backdatedStart, 0x100U, guildleveId));
        firstSession->character->regionalGuildleves.front().startTime = backdatedStart;
        const auto backdatedMaster                                    = std::find_if(firstSession->directors.begin(), firstSession->directors.end(), [firstMaster](const auto& row)
                                                                                     {
                                                      return row.actorId == firstMaster;
                                                                                     });
        REQUIRE(backdatedMaster != firstSession->directors.end());
        REQUIRE(backdatedMaster->guildleve);
        backdatedMaster->guildleve->startTime = backdatedStart;
    }
    std::vector<bahamut::map::MapContentActorState> ownedTargets;
    for (const auto& actor : firstArea.spawnedActors)
    {
        if (actor.isHostile)
        {
            ownedTargets.push_back(actor);
        }
    }
    REQUIRE(ownedTargets.size() == shownTargets);
    if (secondAimTarget != 0 && !directed)
    {
        std::rotate(ownedTargets.begin(), ownedTargets.end() - 1, ownedTargets.end());
    }
    const auto* targetMob = app.Runtime().Mobs().Get(ownedTargets.front().actorId);
    REQUIRE(targetMob);
    const auto hpBefore = targetMob->Hp();
    REQUIRE(second.Engage(ownedTargets.front().actorId).succeeded);
    REQUIRE(second.AdvanceActionTick(5000).succeeded);
    // The mob is public, but only its owner and party credit it.
    CHECK(targetMob->Hp() == hpBefore);
    const std::array<std::uint8_t, 4> zeroAims{};
    CHECK(firstSession->character->regionalGuildleves.front().aimCurrent == zeroAims);

    class LostClearReply final : public bahamut::db::Database
    {
    public:
        LostClearReply()
        : real_(&bahamut::db::GetDatabase())
        {
        }

        std::unique_ptr<bahamut::db::ResultSet> Execute(const std::string& query, const std::vector<bahamut::db::BoundValue>& parameters) override
        {
            auto result = real_->Execute(query, parameters);
            if (query == "START TRANSACTION" || query == "ROLLBACK")
            {
                progressWritten_ = false;
            }
            if (query == std::string(bahamut::map::kSaveCharacterRegionalGuildleveSql) && parameters.size() == 20 && result)
            {
                if (const auto* state = std::get_if<std::uint8_t>(&parameters[2]); state && *state == 1)
                {
                    progressWritten_ = true;
                }
            }
            if (query == "COMMIT")
            {
                const bool clearSaved = progressWritten_ && result;
                progressWritten_      = false;
                if (clearSaved && onProgressCommit)
                {
                    onProgressCommit();
                }
                if (clearSaved && loseCommit)
                {
                    loseCommit = false;
                    lostReply  = true;
                    bahamut::db::detail::SetLastErrorNumber(2013);
                    return nullptr;
                }
            }
            return result;
        }

        std::string GetVersion() override
        {
            return real_->GetVersion();
        }

        std::string GetDriverVersion() override
        {
            return real_->GetDriverVersion();
        }

        std::function<void()> onProgressCommit;
        bool                  loseCommit = false;
        bool                  lostReply  = false;

    private:
        bahamut::db::Database* real_;
        bool                   progressWritten_ = false;
    } database;

    bool saveReentryBlocked       = false;
    bool nestedOwnedDeathCaptured = false;
    database.onProgressCommit     = [&]
    {
        CHECK(firstSession->guildleveTerminalSaving);
        CHECK_FALSE(app.Runtime().ProcessSessionEnd(bahamut::ipc::SessionEnd{ 0x100, MakeDestination(0) }).Succeeded());
        CHECK(first.FindDirector("Guildleve/PrivateGLBattleSweepNormal") == firstMaster);
        saveReentryBlocked = true;
        if (guildleveId == 4 && !nestedOwnedDeathCaptured)
        {
            nestedOwnedDeathCaptured = true;
            app.DamageMob(ownedTargets[1].actorId, 0x100, 65535);
            const auto nested = std::find_if(firstSession->contentAreas.front().spawnedActors.begin(), firstSession->contentAreas.front().spawnedActors.end(), [&](const auto& actor)
                                             {
                                                 return actor.actorId == ownedTargets[1].actorId;
                                             });
            REQUIRE(nested != firstSession->contentAreas.front().spawnedActors.end());
            CHECK(nested->guildleveItemPending);
            CHECK(nested->guildleveClearObservedTimeUtc != 0);
            CHECK_FALSE(nested->isDefeated);
        }
    };
    std::array<std::uint8_t, 4> expected{};
    {
        bahamut::db::testing::ScopedDatabaseInstall install(&database);
        if (directed)
        {
            DriveDirectedClear(app, first, 0x100, targets);
        }
        for (std::size_t index = 0; !directed && index < ownedTargets.size(); ++index)
        {
            const auto& actor = ownedTargets[index];
            auto        aim   = actor.battleNpcId == secondAimTarget ? 1U : 0U;
            if (campTranquil || bloodshore || emeraldMoss || drybone || horizon || skullValley || blackBrush || bentbranch)
            {
                const auto group = std::find_if(sourceIdsByAim.begin(), sourceIdsByAim.end(), [&](const auto& ids)
                                                {
                                                    return std::find(ids.begin(), ids.end(), actor.battleNpcId) != ids.end();
                                                });
                REQUIRE(group != sourceIdsByAim.end());
                aim = static_cast<unsigned>(std::distance(sourceIdsByAim.begin(), group));
            }
            database.loseCommit = guildleveId == 3 && index + 1 == ownedTargets.size();
            if (guildleveId == 4 && index == 1)
            {
                first.TickContentUpdate();
            }
            else
            {
                app.DamageMob(actor.actorId, 0x100, 65535);
            }
            ++expected[aim];
            if (!database.lostReply)
            {
                CHECK(firstSession->character->regionalGuildleves.front().aimCurrent == expected);
                app.DamageMob(actor.actorId, 0x100, 65535);
                CHECK(firstSession->character->regionalGuildleves.front().aimCurrent == expected);
            }
            if (guildleveId == 4 && index == 0)
            {
                const auto nested = std::find_if(firstSession->contentAreas.front().spawnedActors.begin(), firstSession->contentAreas.front().spawnedActors.end(), [&](const auto& entry)
                                                 {
                                                     return entry.actorId == ownedTargets[1].actorId;
                                                 });
                REQUIRE(nested != firstSession->contentAreas.front().spawnedActors.end());
                CHECK(nested->guildleveItemPending);
                CHECK_FALSE(nested->isDefeated);
            }
            CHECK(secondSession->character->regionalGuildleves.front().aimCurrent == zeroAims);
        }
    }
    CHECK(saveReentryBlocked);
    CHECK_FALSE(firstSession->guildleveTerminalSaving);
    CHECK(nestedOwnedDeathCaptured == (guildleveId == 4));
    if (guildleveId == 3)
    {
        CHECK(database.lostReply);
        CHECK_FALSE(database.loseCommit);
        CHECK(firstSession->character->regionalGuildleves.front().state == bahamut::map::CharacterRegionalGuildleve::AttemptState::Active);
        auto pending = std::find_if(firstSession->contentAreas.front().spawnedActors.begin(), firstSession->contentAreas.front().spawnedActors.end(), [](const auto& actor)
                                    {
                                        return actor.guildleveItemPending;
                                    });
        REQUIRE(pending != firstSession->contentAreas.front().spawnedActors.end());
        const auto observed = pending->guildleveClearObservedTimeUtc;
        CHECK(observed >= firstSession->character->regionalGuildleves.front().startTime);
        const auto saved = bahamut::db::PreparedStmt("SELECT aim_num_now1,aim_num_now2,aim_num_now3,aim_num_now4 FROM chara_quest_guildleve_regional WHERE character_id=? AND guildleve_id=?", 0x100U, guildleveId);
        REQUIRE(saved);
        REQUIRE(saved->Next());
        for (std::size_t aim = 0; aim < 4; ++aim)
        {
            CHECK(saved->Get<std::uint8_t>("aim_num_now" + std::to_string(aim + 1)) == targets[aim]);
        }
        app.Runtime().TickContentUpdate(pending->guildleveItemRetryAtMillis);
        CHECK(firstSession->character->regionalGuildleves.front().completionTime == observed);
        CHECK(firstSession->character->regionalGuildleves.front().aimCurrent == targets);
    }
    first.TickContentUpdate();
    CHECK(firstSession->character->regionalGuildleves.front().state == bahamut::map::CharacterRegionalGuildleve::AttemptState::Completed);
    CHECK(first.CurrentPrivateAreaType() == 0);
    const auto& completedArea = firstSession->contentAreas.front();
    CHECK_FALSE(completedArea.isFinished);
    const auto warp = std::find_if(completedArea.spawnedActors.begin(), completedArea.spawnedActors.end(), [](const auto& actor)
                                   {
                                       return actor.actorClassId == 1200040;
                                   });
    REQUIRE(warp != completedArea.spawnedActors.end());
    const auto warpId = warp->actorId;
    CHECK(warp->classPath == "/chara/npc/object/GuildleveWarpPoint");
    REQUIRE(warp->eventConditions);
    const auto& warpConditions = *warp->eventConditions;
    REQUIRE(warpConditions.talkEventConditions.size() == 1);
    CHECK(warpConditions.talkEventConditions.front().conditionName == "talkDefault");
    CHECK(warpConditions.talkEventConditions.front().priority == 4);
    CHECK(warpConditions.talkEventConditions.front().nonBlocking == 0);
    CHECK(warpConditions.noticeEventConditions.size() == 2);
    REQUIRE(warpConditions.pushWithCircleEventConditions.size() == 2);
    CHECK(warpConditions.pushWithCircleEventConditions[0].radius == 5.0F);
    REQUIRE(warpConditions.pushWithCircleEventConditions[0].height.has_value());
    CHECK(*warpConditions.pushWithCircleEventConditions[0].height == 30.0F);
    CHECK_FALSE(warpConditions.pushWithCircleEventConditions[0].outwards);
    CHECK(warpConditions.pushWithCircleEventConditions[1].radius == 5.0F);
    REQUIRE(warpConditions.pushWithCircleEventConditions[1].height.has_value());
    CHECK(*warpConditions.pushWithCircleEventConditions[1].height == 30.0F);
    CHECK(warpConditions.pushWithCircleEventConditions[1].outwards);
    CHECK(warp->position.x == firstSession->character->position.x);
    CHECK(warp->position.y == firstSession->character->position.y);
    CHECK(warp->position.z == firstSession->character->position.z);
    CHECK_FALSE(firstSession->character->regionalGuildleves.front().rewardClaimed);
    const auto& position = firstSession->character->position;
    const auto  move     = BuildPositionUpdatePacket(0x100, static_cast<float>(position.x), static_cast<float>(position.y), static_cast<float>(position.z), static_cast<float>(position.rotation), 2);
    REQUIRE(move);
    // The open-world run has no zone-in spawn. The content beat that spawns the result point streams it to
    // its owner and queues that burst; the same-position move then finds it already streamed.
    auto       warpSends = app.Runtime().DrainPendingSessionSends(0x100);
    const auto replay    = ProcessClientPacket(app.Runtime(), *move);
    REQUIRE(replay.Succeeded());
    warpSends.insert(warpSends.end(), replay.clientSends.begin(), replay.clientSends.end());
    CHECK(ContainsAddActorFromSource(warpSends, warpId));
    CHECK(std::any_of(warpSends.begin(), warpSends.end(), [&](const auto& packet)
                      {
                          return packet.header.sourceId == warpId && HasOpcode(packet, bahamut::protocol::MapServerOpcode::ActorInstantiate) &&
                                 PayloadMatchesString(packet, 0x24, "GuildleveWarpPoint");
                      }));
    CHECK(std::any_of(warpSends.begin(), warpSends.end(), [&](const auto& packet)
                      {
                          return packet.header.sourceId == warpId && HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetTalkEventCondition) &&
                                 PayloadMatchesString(packet, 0x02, "talkDefault");
                      }));
    CHECK(std::find(firstSession->streamedActorIds.begin(), firstSession->streamedActorIds.end(), warpId) != firstSession->streamedActorIds.end());
    CHECK(std::find(secondSession->streamedActorIds.begin(), secondSession->streamedActorIds.end(), warpId) == secondSession->streamedActorIds.end());
    if (probeRewardElapsed)
    {
        const auto completionTime = firstSession->character->regionalGuildleves.front().completionTime;
        REQUIRE(firstSession->character->regionalGuildleves.front().state == bahamut::map::CharacterRegionalGuildleve::AttemptState::Completed);
        REQUIRE(completionTime > backdatedStart);
        const auto expectedElapsed = completionTime - backdatedStart;
        CHECK(expectedElapsed >= kBackdatedSeconds);
        const auto savedGil = firstSession->character->regionalGuildleves.front().rewardGil;
        CHECK(savedGil != rewardGil);
        const auto reward = first.StartEvent(warpId, "talkDefault", 2);
        INFO(reward.errorName);
        REQUIRE(reward.succeeded);
        CHECK(firstSession->character->regionalGuildleves.front().rewardClaimed);
        // The saved absolute completion time is unchanged by the presentation.
        CHECK(firstSession->character->regionalGuildleves.front().completionTime == completionTime);
        const auto call = std::find_if(reward.clientSends.begin(), reward.clientSends.end(), [](const auto& packet)
                                       {
                                           if (packet.opcode != static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::RunEventFunction) || packet.payload.size() < 0x49U)
                                           {
                                               return false;
                                           }
                                           const auto name  = packet.payload.begin() + 0x29;
                                           const auto limit = std::find(name, name + 0x20, std::uint8_t{ 0 });
                                           return std::string(name, limit) == "eventGuildleveReward";
                                       });
        REQUIRE(call != reward.clientSends.end());
        const auto decoded = bahamut::map::DecodeLuaParams(std::span<const std::uint8_t>(call->payload).subspan(0x49));
        REQUIRE(decoded.Succeeded());
        REQUIRE(decoded.arguments.size() >= 12);
        CHECK(decoded.arguments[0].numberValue == static_cast<double>(guildleveId));
        CHECK(decoded.arguments[1].numberValue == static_cast<double>(expectedElapsed));
        CHECK(decoded.arguments[1].numberValue != static_cast<double>(completionTime));
        // The levequest gil rides the gil item. The shown parts add up to the saved final gil.
        CHECK(decoded.arguments[7].numberValue == 1000001.0);
        CHECK(decoded.arguments[2].numberValue + decoded.arguments[3].numberValue + decoded.arguments[5].numberValue + decoded.arguments[8].numberValue ==
              static_cast<double>(savedGil));
        return;
    }
    if (claimAtCamp)
    {
        const auto saved = firstSession->character->regionalGuildleves.front().rewardGil;
        REQUIRE(saved != 0);
        const auto gil = [&]
        {
            const auto*   currency = FindCharacterItemPackage(*firstSession->character, bahamut::map::kCharacterItemPackageCurrencyCrystals);
            std::uint32_t total    = 0;
            for (const auto& item : currency ? currency->items : decltype(currency->items){})
            {
                total += item.itemId == 1000001 ? item.quantity : 0U;
            }
            return total;
        };
        const auto gilBefore = gil();
        first.SeedStreamedActor(camp);
        const auto talk = first.StartEvent(camp, "talkDefault", 2);
        INFO(talk.errorName);
        REQUIRE(talk.succeeded);
        CHECK(firstSession->character->regionalGuildleves.front().rewardClaimed);
        CHECK(gil() == gilBefore + saved);
        // The claim line follows the inventory update and names the gil paid.
        const auto isClaimLine = [](const auto& packet)
        {
            const auto view = bahamut::test::ReadGameMessage(packet);
            return view && view->textId == 33931;
        };
        CHECK(bahamut::test::CountGameMessages(talk.clientSends, 33931) == 1);
        CHECK_FALSE(bahamut::test::HasGameMessage(talk.clientSends, 25031));
        const auto claimLine = std::find_if(talk.clientSends.begin(), talk.clientSends.end(), isClaimLine);
        REQUIRE(claimLine != talk.clientSends.end());
        CHECK(std::any_of(talk.clientSends.begin(), claimLine, [](const auto& packet)
                          {
                              return packet.opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::InventoryEndChange);
                          }));
        CHECK(std::none_of(claimLine, talk.clientSends.end(), [](const auto& packet)
                           {
                               return packet.opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::InventoryBeginChange);
                           }));
        const auto lineArgs = bahamut::map::DecodeLuaParams(std::span<const std::uint8_t>(claimLine->payload).subspan(bahamut::test::ReadGameMessage(*claimLine)->paramsOffset));
        REQUIRE(lineArgs.Succeeded());
        REQUIRE(lineArgs.arguments.size() == 1);
        CHECK(lineArgs.arguments[0].numberValue == static_cast<double>(saved));
        // The camp claim shows the saved clear time, not 0:00.
        const auto shown = std::find_if(talk.clientSends.begin(), talk.clientSends.end(), [](const auto& packet)
                                        {
                                            if (packet.opcode != static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::RunEventFunction) || packet.payload.size() < 0x49U)
                                            {
                                                return false;
                                            }
                                            const auto name  = packet.payload.begin() + 0x29;
                                            const auto limit = std::find(name, name + 0x20, std::uint8_t{ 0 });
                                            return std::string(name, limit) == "eventGLReward";
                                        });
        REQUIRE(shown != talk.clientSends.end());
        const auto shownArgs = bahamut::map::DecodeLuaParams(std::span<const std::uint8_t>(shown->payload).subspan(0x49));
        REQUIRE(shownArgs.Succeeded());
        REQUIRE(shownArgs.arguments.size() >= 2);
        CHECK(shownArgs.arguments[1].numberValue >= static_cast<double>(kBackdatedSeconds));
        // Closing the reward window ends the run.
        REQUIRE(first.UpdateEvent(camp, 2, { 0x0f }).succeeded);
        CHECK(first.FindDirector("Guildleve/PrivateGLBattleSweepNormal") == 0);
        CHECK(std::all_of(firstSession->contentAreas.begin(), firstSession->contentAreas.end(), [](const auto& area)
                          {
                              return area.isFinished;
                          }));
        const auto again = first.StartEvent(camp, "talkDefault", 2);
        REQUIRE(again.succeeded);
        CHECK_FALSE(bahamut::test::HasGameMessage(again.clientSends, 33931));
        CHECK(gil() == gilBefore + saved);
        return;
    }
    SECTION("live result cancellation and camp return")
    {
        const auto secondInstance = secondSession->character->currentContentInstanceId;
        const auto secondAims     = secondSession->character->regionalGuildleves.front().aimCurrent;
        second.SeedStreamedActor(warpId);
        // An orphan event may be consumed successfully; it must have no owned effect.
        const auto foreignWarp = second.StartEvent(warpId, "talkDefault", 2);
        INFO(foreignWarp.errorName);
        CHECK_FALSE(secondSession->character->regionalGuildleves.front().rewardClaimed);
        CHECK(secondSession->character->regionalGuildleves.front().state == bahamut::map::CharacterRegionalGuildleve::AttemptState::Active);
        CHECK(secondSession->character->regionalGuildleves.front().aimCurrent == secondAims);
        CHECK(secondSession->character->currentContentInstanceId == secondInstance);
        CHECK(second.FindDirector("Guildleve/PrivateGLBattleSweepNormal") == secondMaster);
        CHECK_FALSE(firstSession->character->regionalGuildleves.front().rewardClaimed);
        REQUIRE(first.StartEvent(warpId, "talkDefault", 2).succeeded);
        CHECK(firstSession->character->regionalGuildleves.front().rewardClaimed);
        REQUIRE(first.UpdateEvent(warpId, 2, { 0x0f }).succeeded);
        REQUIRE(first.UpdateEvent(warpId, 2, { 0x0f }).succeeded);
        CHECK(first.CurrentPrivateAreaType() == 0);
        CHECK(first.FindDirector("Guildleve/PrivateGLBattleSweepNormal") == firstMaster);
        // A claimed run keeps its menu and its result point at the camp.
        first.SeedStreamedActor(camp);
        REQUIRE(first.StartEvent(camp, "talkDefault", 2).succeeded);
        REQUIRE(first.UpdateEvent(camp, 2, { 0x0f }).succeeded);
        CHECK(first.FindDirector("Guildleve/PrivateGLBattleSweepNormal") == firstMaster);
        REQUIRE(first.StartEvent(warpId, "talkDefault", 2).succeeded);
        REQUIRE(app.Runtime().SetActorHp(0x100, 1).Succeeded());
        REQUIRE(app.Runtime().SetActorMp(0x100, 0).Succeeded());
        const auto left = first.UpdateEvent(warpId, 2, { 0x00, 0, 0, 0, 3, 0x0f });
        REQUIRE(left.succeeded);
        CHECK(bahamut::test::CountGameMessages(left.clientSends, 50028) == 1);
        CHECK(firstSession->character->parameters.hp == firstSession->character->parameters.hpMax);
        CHECK(firstSession->character->parameters.mp == firstSession->character->parameters.mpMax);
        CHECK(first.CurrentPrivateAreaType() == 0);
        CHECK(first.FindDirector("Guildleve/PrivateGLBattleSweepNormal") == 0);
        const auto& landing = firstSession->character->position;
        const auto  dx      = landing.x - (campTranquil ? 734.000 : bloodshore ? 1123.290
                                                                : emeraldMoss  ? -1052.000
                                                                : drybone      ? 1250.900
                                                                : horizon      ? -1313.910
                                                                : skullValley  ? -991.880
                                                                : bentbranch   ? 288.000
                                                                : blackBrush   ? 33.000
                                                                               : 29.970);
        const auto  dz      = landing.z - (campTranquil ? 1126.000 : bloodshore ? -928.690
                                                                 : emeraldMoss  ? -1760.000
                                                                 : drybone      ? -544.200
                                                                 : horizon      ? -145.597
                                                                 : skullValley  ? -1120.790
                                                                 : bentbranch   ? -543.928
                                                                 : blackBrush   ? -482.000
                                                                                : -35.470);
        CHECK(dx * dx + dz * dz >= 9.0);
        CHECK(dx * dx + dz * dz <= 25.0);
        CHECK(landing.y == (campTranquil ? -12.000 : bloodshore ? 45.700
                                                 : emeraldMoss  ? 20.000
                                                 : drybone      ? 264.000
                                                 : horizon      ? 56.023
                                                 : skullValley  ? 61.710
                                                 : bentbranch   ? 4.000
                                                 : blackBrush   ? 200.100
                                                                : 45.830));
    }
    SECTION("saved unclaimed result recovers at the public camp after relog")
    {
        REQUIRE(app.Runtime().ProcessSessionEnd(bahamut::ipc::SessionEnd{ 0x100, MakeDestination(0) }).Succeeded());
        REQUIRE(first.Login().succeeded);
        REQUIRE(CompleteZoneIn(app.Runtime(), 0x100));
        firstSession = app.Runtime().Sessions().GetSession(0x100);
        REQUIRE(firstSession);
        CHECK(first.CurrentPrivateAreaType() == 0);
        CHECK(first.FindDirector("Guildleve/PrivateGLBattleSweepNormal") == 0);
        first.SeedStreamedActor(camp);
        REQUIRE(first.StartEvent(camp, "talkDefault", 2).succeeded);
        CHECK(firstSession->character->regionalGuildleves.front().rewardClaimed);
        REQUIRE(first.UpdateEvent(camp, 2, { 0x0f }).succeeded);
        REQUIRE(first.UpdateEvent(camp, 2, { 0x0f }).succeeded);
        CHECK(first.CurrentPrivateAreaType() == 0);
    }
    CHECK(second.CurrentPrivateAreaType() == 0);
    second.SeedStreamedActor(camp);
    REQUIRE(second.StartEvent(camp, "talkDefault", 2).succeeded);
    REQUIRE(second.UpdateEvent(camp, 2, { 0x00, 0, 0, 0, 6, 0x0f }).succeeded);
    CHECK(secondSession->character->regionalGuildleves.front().state == bahamut::map::CharacterRegionalGuildleve::AttemptState::Failed);
    CHECK(second.CurrentPrivateAreaType() == 0);
    CHECK(second.FindDirector("Guildleve/PrivateGLBattleSweepNormal") == 0);
    second.TickContentUpdate();
    CHECK(second.CurrentPrivateAreaType() == 0);
    CHECK(second.FindDirector("Guildleve/PrivateGLBattleSweepNormal") == 0);
}

// True when one sent packet carries both byte properties of an objective row.
template <typename Packets>
bool SendsGuildleveRow(const Packets& packets, const std::size_t slot, const std::uint8_t count, const std::uint8_t uiState)
{
    const auto holds = [](const auto& payload, const std::uint32_t property, const std::uint8_t value)
    {
        std::array<std::uint8_t, 6> record{ 1, 0, 0, 0, 0, value };
        for (std::size_t index = 0; index < 4; ++index)
        {
            record[index + 1] = static_cast<std::uint8_t>(property >> (index * 8));
        }
        return std::search(payload.begin(), payload.end(), record.begin(), record.end()) != payload.end();
    };
    return std::any_of(packets.begin(), packets.end(), [&](const auto& packet)
                       {
                           return holds(packet.payload, bahamut::protocol::map::kGuildleveAimNumNowProperties[slot], count) &&
                                  holds(packet.payload, bahamut::protocol::map::kGuildleveUiStateProperties[slot], uiState);
                       });
}

// Starting a regional Guildleve leaves the owner in the zone; its enemies are
// public dynamic actors that despawn with the run.
void ExerciseGuildleveInPlaceRun(const std::uint16_t guildleveId, const int ending)
{
    const auto                     expected = ExpectedGuildleveCampEntry(guildleveId);
    const auto                     zoneId   = expected.zoneId;
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    for (const std::uint32_t id : { 0x100U, 0x200U, 0x300U })
    {
        bahamut::test::PlayerSpec spec;
        spec.sessionId      = id;
        spec.name           = id == 0x100 ? "Leve Owner" : id == 0x200 ? "Leve Near"
                                                                       : "Leve Far";
        spec.zoneId         = zoneId;
        spec.position       = id == 0x300 ? bahamut::map::CharacterPosition{ 582.470, 54.520, -1.200, 0.000 } : bahamut::map::CharacterPosition{ 29.970, 45.830, -35.470, 0.000 };
        spec.mainSkill      = 3;
        spec.mainSkillLevel = expected.level;
        spec.gmLevel        = 3;
        if (id == 0x100)
        {
            bahamut::test::TestRegionalGuildleveSpec accepted;
            accepted.guildleveId = guildleveId;
            accepted.aimTargets  = expected.targets;
            spec.regionalGuildleves.push_back(accepted);
        }
        auto character = bahamut::test::MakeTestCharacter(spec);
        if (id == 0x100)
        {
            character.regionalGuildleves.front().rewardGil = expected.rewardGil;
            character.regionalGuildleves.front().rewardExp = expected.rewardExp;
        }
        app.RegisterCharacter(std::move(character));
    }
    bahamut::test::TestPlayer owner(app, 0x100), near(app, 0x200), far(app, 0x300);
    REQUIRE(near.Login().succeeded);
    REQUIRE(far.Login().succeeded);
    REQUIRE(owner.Login().succeeded);
    // Presentation reaches only clients that finished their zone-in.
    REQUIRE(CompleteZoneIn(app.Runtime(), 0x100));
    REQUIRE(CompleteZoneIn(app.Runtime(), 0x200));
    REQUIRE(CompleteZoneIn(app.Runtime(), 0x300));
    const auto camp = bahamut::test::ProductionScriptActorId(zoneId, "Camp_Beardedrock_Aetheryte");
    REQUIRE(camp != 0);
    owner.SeedStreamedActor(camp);
    REQUIRE(owner.StartEvent(camp, "talkDefault", 2).succeeded);
    REQUIRE(owner.UpdateEvent(camp, 2, { 0x00, 0xff, 0xff, 0xff, 0xff, 0x0f }).succeeded);
    REQUIRE(owner.UpdateEvent(camp, 2, { 0x00, 0, 0, 0, 0, 0x00, 0, 0, static_cast<std::uint8_t>(guildleveId >> 8), static_cast<std::uint8_t>(guildleveId & 0xff), 0x0f }).succeeded);
    REQUIRE(owner.UpdateEvent(camp, 2, { 0x00, 0, 0, 0, 0, 0x03, 0x0f }).succeeded);
    REQUIRE(owner.UpdateEvent(camp, 2, { 0x00, 0, 0, 0, 3, 0x0f }).succeeded);
    REQUIRE(owner.UpdateEvent(camp, 2, { 0x00, 0, 0, 0, 3, 0x0f }).succeeded);
    const auto master = owner.FindDirector("Guildleve/PrivateGLBattleSweepNormal");
    REQUIRE(master != 0);
    const auto started = owner.AdvanceEventTime(3.0);
    REQUIRE(started.succeeded);
    auto startSends = owner.DrainPendingSessionSends().clientSends;
    startSends.insert(startSends.end(), started.clientSends.begin(), started.clientSends.end());
    // Kill rows are shown from the start and a row without a target stays off.
    for (std::size_t slot = 0; slot < expected.targets.size(); ++slot)
    {
        CHECK(SendsGuildleveRow(startSends, slot, 0, expected.targets[slot] != 0 ? 1 : 0));
    }

    auto* ownerSession = app.Runtime().Sessions().GetSession(0x100);
    auto* nearSession  = app.Runtime().Sessions().GetSession(0x200);
    auto* farSession   = app.Runtime().Sessions().GetSession(0x300);
    REQUIRE(ownerSession);
    REQUIRE(nearSession);
    REQUIRE(farSession);

    // No zone change and no private area; the Director and its sync stay with the owner.
    CHECK(ownerSession->zoneId == zoneId);
    CHECK(ownerSession->character->currentZoneId == zoneId);
    CHECK_FALSE(ownerSession->character->currentPrivateArea.has_value());
    CHECK(ownerSession->character->currentContentInstanceId == 0);
    CHECK(owner.FindDirector("Guildleve/PrivateGLBattleSweepNormal") == master);
    CHECK(ownerSession->character->regionalGuildleves.front().state == bahamut::map::CharacterRegionalGuildleve::AttemptState::Active);
    REQUIRE(ownerSession->contentAreas.size() == 1);
    const auto area = ownerSession->contentAreas.front();
    CHECK(area.inPlace);

    // The reference spawns leve enemies as normal actors of the zone: duty members hold every
    // spawn at any distance, and anyone else receives them when they come into range.
    std::vector<std::uint32_t> hostileIds;
    for (const auto& actor : area.spawnedActors)
    {
        REQUIRE(app.Runtime().Mobs().Get(actor.actorId) != nullptr);
        CHECK(std::find(ownerSession->streamedActorIds.begin(), ownerSession->streamedActorIds.end(), actor.actorId) != ownerSession->streamedActorIds.end());
        CHECK(std::find(farSession->streamedActorIds.begin(), farSession->streamedActorIds.end(), actor.actorId) == farSession->streamedActorIds.end());
        if (actor.isHostile)
        {
            hostileIds.push_back(actor.actorId);
        }
    }
    REQUIRE_FALSE(hostileIds.empty());
    const auto* targetMob = app.Runtime().Mobs().Get(hostileIds.front());
    REQUIRE(targetMob);
    nearSession->character->position = targetMob->position;
    const auto nearMove              = BuildPositionUpdatePacket(0x200, static_cast<float>(targetMob->position.x), static_cast<float>(targetMob->position.y), static_cast<float>(targetMob->position.z), 0.0F, 2);
    REQUIRE(nearMove);
    REQUIRE(ProcessClientPacket(app.Runtime(), *nearMove).Succeeded());
    // The far bystander receives the spawn, with the duty icon, once it comes into range.
    farSession->character->position = targetMob->position;
    const auto farMove              = BuildPositionUpdatePacket(0x300, static_cast<float>(targetMob->position.x), static_cast<float>(targetMob->position.y), static_cast<float>(targetMob->position.z), 0.0F, 2);
    REQUIRE(farMove);
    const auto farReplay = ProcessClientPacket(app.Runtime(), *farMove);
    REQUIRE(farReplay.Succeeded());
    CHECK(std::any_of(farReplay.clientSends.begin(), farReplay.clientSends.end(), [&](const auto& packet)
                      {
                          return packet.header.sourceId == hostileIds.front() && HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorIcon) &&
                                 ReadUInt32At(packet.payload, 0) == 1U;
                      }));
    CHECK(std::find(nearSession->streamedActorIds.begin(), nearSession->streamedActorIds.end(), hostileIds.front()) != nearSession->streamedActorIds.end());

    // Visible to the zone, but only the run's party may engage the enemies.
    const bahamut::map::TargetFilter hostileAlive{ bahamut::map::TargetRelation::Hostile, bahamut::map::TargetLife::Alive };
    const bahamut::map::TargetFind   ownerFind(app.Runtime().Sessions(), app.Runtime().Mobs(), ownerSession->ActorId());
    const bahamut::map::TargetFind   outsiderFind(app.Runtime().Sessions(), app.Runtime().Mobs(), nearSession->ActorId());
    CHECK(ownerFind.FindSingleTarget(hostileIds.front(), hostileAlive).has_value());
    CHECK_FALSE(outsiderFind.FindSingleTarget(hostileIds.front(), hostileAlive).has_value());

    // Kills in the public zone progress the run.
    REQUIRE(owner.DriveSignal("battleComplete").succeeded);
    const auto total = std::accumulate(expected.targets.begin(), expected.targets.end(), std::size_t{ 0 });
    REQUIRE(hostileIds.size() == total);
    static_cast<void>(owner.DrainPendingSessionSends());
    const auto  firstKill = app.Runtime().DamageMob(hostileIds.front(), 0x100, 65535);
    const auto& journal   = ownerSession->character->regionalGuildleves.front();
    CHECK(std::accumulate(journal.aimCurrent.begin(), journal.aimCurrent.end(), 0) == 1);
    const auto killedSlot = static_cast<std::size_t>(std::find(journal.aimCurrent.begin(), journal.aimCurrent.end(), 1) - journal.aimCurrent.begin());
    REQUIRE(killedSlot < journal.aimCurrent.size());
    const std::uint8_t firstState = expected.targets[killedSlot] == 1 ? 2 : 1;
    CHECK((SendsGuildleveRow(firstKill.clientSends, killedSlot, 1, firstState) ||
           SendsGuildleveRow(owner.DrainPendingSessionSends().clientSends, killedSlot, 1, firstState)));
    if (ending == 0)
    {
        std::vector<bahamut::protocol::SubPacket> killSends;
        for (std::size_t index = 1; index < hostileIds.size(); ++index)
        {
            auto killed = app.Runtime().DamageMob(hostileIds[index], 0x100, 65535);
            std::move(killed.clientSends.begin(), killed.clientSends.end(), std::back_inserter(killSends));
        }
        owner.TickContentUpdate();
        CHECK(journal.state == bahamut::map::CharacterRegionalGuildleve::AttemptState::Completed);
        // The completion raises the attention banner and the log line once.
        const auto ticked = owner.DrainPendingSessionSends().clientSends;
        for (std::size_t slot = 0; slot < expected.targets.size(); ++slot)
        {
            if (expected.targets[slot] != 0)
            {
                CHECK((SendsGuildleveRow(killSends, slot, expected.targets[slot], 2) || SendsGuildleveRow(ticked, slot, expected.targets[slot], 2)));
            }
        }
        CHECK(bahamut::test::CountGameMessages(killSends, 50023) + bahamut::test::CountGameMessages(ticked, 50023) == 1);
        const auto isBanner = [](const std::uint16_t opcode, const auto& payload)
        {
            const std::string_view bytes(reinterpret_cast<const char*>(payload.data()), payload.size());
            return opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::UserData) && bytes.find("attention") != std::string_view::npos;
        };
        CHECK(std::count_if(killSends.begin(), killSends.end(), [&](const auto& packet)
                            {
                                return isBanner(packet.GameOpcode().value_or(0), packet.payload);
                            }) +
                  std::count_if(ticked.begin(), ticked.end(), [&](const auto& packet)
                                {
                                    return isBanner(packet.opcode, packet.payload);
                                }) ==
              1);
        CHECK(ownerSession->zoneId == zoneId);
        CHECK_FALSE(ownerSession->character->currentPrivateArea.has_value());
    }
    else if (ending == 1)
    {
        // Abandoning at the camp fails the run; the next content beat ends it.
        owner.SeedStreamedActor(camp);
        REQUIRE(owner.StartEvent(camp, "talkDefault", 2).succeeded);
        REQUIRE(owner.UpdateEvent(camp, 2, { 0x00, 0, 0, 0, 6, 0x0f }).succeeded);
        owner.TickContentUpdate();
        CHECK(ownerSession->currentContentGroupId == 0);
    }
    else
    {
        // Logging out suspends the run: its enemies leave the zone, and the rows wait for the owner.
        REQUIRE(app.Runtime().ProcessSessionEnd(bahamut::ipc::SessionEnd{ 0x100, MakeDestination(0) }).Succeeded());
    }
    // However the run is cut short, its enemies leave the zone for bystanders.
    for (const auto actorId : hostileIds)
    {
        if (ending == 0)
        {
            break;
        }
        CHECK((app.Runtime().Mobs().Get(actorId) != nullptr) == (ending == 2));
        CHECK(std::find(nearSession->streamedActorIds.begin(), nearSession->streamedActorIds.end(), actorId) == nearSession->streamedActorIds.end());
    }
    if (ending == 2)
    {
        // The relog zone-in sends the held count and row state again.
        const auto relog = owner.Login();
        REQUIRE(relog.succeeded);
        CHECK(SendsGuildleveRow(relog.zoneInClientSends, killedSlot, 1, firstState));
    }
}

} // namespace

TEST_CASE("Guildleve in-place run shows mobs by range and completes on kills", "[map][guildleve][map-runtime-content]")
{
    ExerciseGuildleveInPlaceRun(std::uint16_t{ 2 }, 0);
}

TEST_CASE("Guildleve in-place run clears its mobs when abandoned", "[map][guildleve][map-runtime-content]")
{
    ExerciseGuildleveInPlaceRun(std::uint16_t{ 2 }, 1);
}

TEST_CASE("Guildleve in-place run withdraws its mobs from the zone when the owner logs out", "[map][guildleve][map-runtime-content]")
{
    ExerciseGuildleveInPlaceRun(std::uint16_t{ 2 }, 2);
}

TEST_CASE("Guildleve camp catalog joins each listed clear roster", "[map][guildleve][database][map-runtime-content]")
{
    const auto&                              data = *bahamut::test::ProductionMapStaticData();
    constexpr std::array<std::uint16_t, 219> guildleveIds{ 2, 3, 4, 10801, 10802, 10821, 10822, 10825, 10826, 10827, 10828, 10829, 10830, 10831, 10832, 10833, 10834, 10835, 11601, 11621, 11622, 11625, 11626, 11627, 11628, 11602, 11629, 11630, 11631, 11632, 11633, 11634, 11635, 12401, 12402, 12421, 12422, 12425, 12426, 12427, 12428, 12429, 12430, 12431, 12432, 12433, 12434, 12435, 10881, 10882, 10884, 10885, 10886, 10887, 10888, 11661, 11662, 11665, 11666, 11667, 11669, 11670, 11671, 11672, 11673, 11674, 11675, 11641, 11642, 11644, 11645, 11646, 11647, 11648, 11649, 11650, 11651, 11652, 11653, 11654, 11655, 12441, 12442, 12444, 12445, 12446, 12447, 12448, 12449, 12450, 12451, 12452, 12453, 12454, 12455, 10861, 10862, 10865, 10866, 10867, 10869, 10870, 10871, 10872, 10873, 10874, 10875, 12461, 12462, 12465, 12466, 12467, 12469, 12470, 12471, 12472, 12473, 12474, 12475, 1001, 1002, 1003, 1004, 1005, 1007, 1008, 1009, 1010, 1012, 1013, 1014, 1015, 1016, 1017, 1018, 1019, 1020, 1101, 1102, 1103, 1104, 1105, 1106, 1107, 1108, 1109, 1110, 1115, 1116, 1117, 1118, 1119, 10841, 10842, 10844, 10845, 10901, 10902, 10904, 10921, 10922, 10924, 10925, 11421, 11424, 11425, 11681, 11682, 11684, 11685, 11701, 11704, 11705, 11721, 11722, 11724, 11725, 12221, 12224, 12225, 12481, 12482, 12484, 12485, 12501, 12502, 12504, 12505, 12521, 12524, 13021, 13024, 13025, 13026, 10909, 11709, 10929, 11729, 11707, 11708, 11727, 11728, 12509, 12529, 1113, 1114, 10905, 12525, 11426, 12226, 10906, 10907, 10908, 10927, 10928, 12507, 12508, 12527, 12528 };
    for (const auto guildleveId : guildleveIds)
    {
        const auto expected = ExpectedGuildleveCampEntry(guildleveId);
        auto       sources  = expected.sourceIdsByAim;
        const auto count    = std::accumulate(expected.targets.begin(), expected.targets.end(), std::uint32_t{ 0 });
        if (std::all_of(sources.begin(), sources.end(), [](const auto& group)
                        {
                            return group.empty();
                        }))
        {
            for (auto id = expected.firstMarker - count; id < expected.firstMarker; ++id)
            {
                sources[id == expected.secondAimTarget ? 1 : 0].push_back(id);
            }
        }
        CheckGuildleveBattleCatalog(data, guildleveId, expected.zoneId, expected.targets, expected.level, expected.firstMarker, sources);
    }
}

TEST_CASE("Guildleve camp entry consumes an owned private roster (id 2)", "[map][guildleve][lua][database][map-runtime-content]")
{
    ExerciseGuildleveCampEntry(std::uint16_t{ 2 });
}

TEST_CASE("Guildleve warp point reward sends elapsed seconds (id 2)", "[map][guildleve][lua][database][map-runtime-content]")
{
    ExerciseGuildleveCampEntry(std::uint16_t{ 2 }, true);
}

TEST_CASE("Guildleve finished run pays at the camp aetheryte (id 2)", "[map][guildleve][lua][database][map-runtime-content]")
{
    ExerciseGuildleveCampEntry(std::uint16_t{ 2 }, false, true);
}

TEST_CASE("Guildleve camp entry consumes an owned private roster (id 3)", "[map][guildleve][lua][database][map-runtime-content]")
{
    ExerciseGuildleveCampEntry(std::uint16_t{ 3 });
}

TEST_CASE("Guildleve camp entry consumes an owned private roster (id 4)", "[map][guildleve][lua][database][map-runtime-content]")
{
    ExerciseGuildleveCampEntry(std::uint16_t{ 4 });
}

TEST_CASE("Guildleve camp entry consumes an owned private roster (id 11601)", "[map][guildleve][lua][database][map-runtime-content]")
{
    ExerciseGuildleveCampEntry(std::uint16_t{ 11601 });
}

TEST_CASE("Guildleve camp entry consumes an owned private roster (id 12401)", "[map][guildleve][lua][database][map-runtime-content]")
{
    ExerciseGuildleveCampEntry(std::uint16_t{ 12401 });
}

TEST_CASE("Guildleve camp entry consumes an owned private roster (id 10881)", "[map][guildleve][lua][database][map-runtime-content]")
{
    ExerciseGuildleveCampEntry(std::uint16_t{ 10881 });
}

TEST_CASE("Guildleve camp entry consumes an owned private roster (id 11661)", "[map][guildleve][lua][database][map-runtime-content]")
{
    ExerciseGuildleveCampEntry(std::uint16_t{ 11661 });
}

TEST_CASE("Guildleve camp entry consumes an owned private roster (id 11665)", "[map][guildleve][lua][database][map-runtime-content]")
{
    ExerciseGuildleveCampEntry(std::uint16_t{ 11665 });
}

TEST_CASE("Guildleve camp entry consumes an owned private roster (id 11666)", "[map][guildleve][lua][database][map-runtime-content]")
{
    ExerciseGuildleveCampEntry(std::uint16_t{ 11666 });
}

TEST_CASE("Guildleve camp entry consumes an owned private roster (id 11641)", "[map][guildleve][lua][database][map-runtime-content]")
{
    ExerciseGuildleveCampEntry(std::uint16_t{ 11641 });
}

TEST_CASE("Guildleve camp entry consumes an owned private roster (id 12441)", "[map][guildleve][lua][database][map-runtime-content]")
{
    ExerciseGuildleveCampEntry(std::uint16_t{ 12441 });
}

TEST_CASE("Guildleve camp entry consumes an owned private roster (id 10861)", "[map][guildleve][lua][database][map-runtime-content]")
{
    ExerciseGuildleveCampEntry(std::uint16_t{ 10861 });
}

TEST_CASE("Guildleve camp entry consumes an owned private roster (id 10862)", "[map][guildleve][lua][database][map-runtime-content]")
{
    ExerciseGuildleveCampEntry(std::uint16_t{ 10862 });
}

TEST_CASE("Guildleve camp entry consumes an owned private roster (id 10869)", "[map][guildleve][lua][database][map-runtime-content]")
{
    ExerciseGuildleveCampEntry(std::uint16_t{ 10869 });
}

TEST_CASE("Guildleve camp entry consumes an owned private roster (id 12461)", "[map][guildleve][lua][database][map-runtime-content]")
{
    ExerciseGuildleveCampEntry(std::uint16_t{ 12461 });
}

TEST_CASE("Guildleve camp entry consumes an owned private roster (id 12465)", "[map][guildleve][lua][database][map-runtime-content]")
{
    ExerciseGuildleveCampEntry(std::uint16_t{ 12465 });
}

struct GuildleveItemRosterExpectation
{
    bool          emeraldMoss;
    bool          campTranquil;
    bool          skullValley;
    bool          horizon;
    bool          mixed;
    std::uint32_t rosterSize;
    bool          blackBrush;
    bool          bentbranch;
    std::uint32_t zoneId;
    std::uint32_t itemId;
    std::uint32_t outputCount;
    std::uint32_t markerBase;
    std::uint8_t  aimTarget;
    std::string   areaName;
    std::uint32_t firstBattleNpcId;
    std::uint32_t targetClassId;
    std::uint32_t rewardGil;
    std::uint32_t rewardExp;
    std::uint32_t mixedItemBattleNpcId;
    std::uint32_t mixedClearBattleNpcId;
};

GuildleveItemRosterExpectation ExpectedGuildleveItemRoster(const std::uint16_t guildleveId)
{
    const bool emeraldMoss  = guildleveId == 12443;
    const bool campTranquil = guildleveId == 12463 || guildleveId == 12464 || guildleveId == 12468;
    const bool skullValley  = guildleveId == 10883;
    const bool horizon      = guildleveId == 11663 || guildleveId == 11664 || guildleveId == 11668;
    const bool mixed        = guildleveId == 10868 || guildleveId == 11668 || guildleveId == 12468;
    // Roster size of the mixed shape: one item NPC plus clear-only NPCs filling aim 1.
    const std::uint32_t rosterSize           = guildleveId == 12468 ? 4U : 2U;
    const bool          blackBrush           = guildleveId == 11623 || guildleveId == 11624;
    const bool          bentbranch           = guildleveId == 12423 || guildleveId == 12424;
    const std::uint32_t zoneId               = campTranquil ? 154U : emeraldMoss ? 152U
                                                                 : horizon       ? 172U
                                                                 : skullValley   ? 129U
                                                                 : bentbranch    ? 150U
                                                                 : blackBrush    ? 170U
                                                                 : mixed         ? 130U
                                                                                 : 128U;
    const std::uint32_t itemId               = guildleveId == 12463 ? 12000079U : guildleveId == 12464 ? 12000130U
                                                                              : emeraldMoss            ? 12000050U
                                                                              : guildleveId == 11663   ? 12000087U
                                                                              : guildleveId == 11664   ? 12000134U
                                                                              : guildleveId == 11668   ? 12000117U
                                                                              : skullValley            ? 12000043U
                                                                              : guildleveId == 12423   ? 12000101U
                                                                              : guildleveId == 12424   ? 12000127U
                                                                              : guildleveId == 11623   ? 12000108U
                                                                              : guildleveId == 11624   ? 12000050U
                                                                              : mixed                  ? 12000101U
                                                                              : guildleveId == 10824   ? 12000049U
                                                                                                       : 12000042U;
    const std::uint32_t outputCount          = guildleveId == 12463 ? 5U : guildleveId == 12464 ? 32U
                                                                       : emeraldMoss            ? 3U
                                                                       : guildleveId == 11663   ? 5U
                                                                       : guildleveId == 11664   ? 20U
                                                                       : guildleveId == 11668   ? 1U
                                                                       : skullValley            ? 4U
                                                                       : guildleveId == 12423   ? 3U
                                                                       : guildleveId == 12424   ? 20U
                                                                       : guildleveId == 11623   ? 4U
                                                                       : guildleveId == 11624   ? 24U
                                                                       : mixed                  ? 1U
                                                                       : guildleveId == 10824   ? 20U
                                                                                                : 3U;
    const std::uint32_t markerBase           = guildleveId == 12463 ? 62463005U : guildleveId == 12464 ? 62464032U
                                                                              : emeraldMoss            ? 62443003U
                                                                              : guildleveId == 11663   ? 61663005U
                                                                              : guildleveId == 11664   ? 61664020U
                                                                              : guildleveId == 11668   ? 61668002U
                                                                              : skullValley            ? 60883004U
                                                                              : guildleveId == 12423   ? 62423003U
                                                                              : guildleveId == 12424   ? 62424020U
                                                                              : guildleveId == 11623   ? 61623004U
                                                                              : guildleveId == 11624   ? 61624024U
                                                                              : guildleveId == 12468   ? 62468004U
                                                                              : mixed                  ? 60868002U
                                                                              : guildleveId == 10824   ? 60824020U
                                                                                                       : 60823003U;
    const std::uint8_t  aimTarget            = guildleveId == 12463 ? 5U : guildleveId == 12464 ? 32U
                                                                       : emeraldMoss            ? 3U
                                                                       : guildleveId == 11663   ? 5U
                                                                       : guildleveId == 11664   ? 20U
                                                                       : guildleveId == 11668   ? 2U
                                                                       : skullValley            ? 2U
                                                                       : guildleveId == 12423   ? 3U
                                                                       : guildleveId == 12424   ? 20U
                                                                       : guildleveId == 11623   ? 4U
                                                                       : guildleveId == 11624   ? 24U
                                                                       : mixed                  ? static_cast<std::uint8_t>(rosterSize)
                                                                       : guildleveId == 10824   ? 20U
                                                                                                : 3U;
    const std::string   areaName             = "SimpleContentGL" + std::to_string(guildleveId);
    const std::uint32_t firstBattleNpcId     = guildleveId == 12463 ? 62463000U : guildleveId == 12464 ? 62464000U
                                                                              : emeraldMoss            ? 62443000U
                                                                              : guildleveId == 11663   ? 61663000U
                                                                              : guildleveId == 11664   ? 61664000U
                                                                              : guildleveId == 11668   ? 61668000U
                                                                              : skullValley            ? 60883000U
                                                                              : guildleveId == 12423   ? 62423000U
                                                                              : guildleveId == 12424   ? 62424000U
                                                                              : guildleveId == 11623   ? 61623000U
                                                                              : guildleveId == 11624   ? 61624000U
                                                                              : guildleveId == 10824   ? 60824000U
                                                                                                       : 60823000U;
    const std::uint32_t targetClassId        = guildleveId == 12463 ? 2200105U : guildleveId == 12464 ? 2205303U
                                                                             : emeraldMoss            ? 2206202U
                                                                             : guildleveId == 11663   ? 2200901U
                                                                             : guildleveId == 11664   ? 2201901U
                                                                             : guildleveId == 11668   ? 2202603U
                                                                             : skullValley            ? 2200101U
                                                                             : guildleveId == 12423   ? 2205801U
                                                                             : guildleveId == 12424   ? 2205901U
                                                                             : guildleveId == 11623   ? 2204301U
                                                                             : guildleveId == 11624   ? 2102127U
                                                                             : guildleveId == 10824   ? 2206201U
                                                                                                      : 2204001U;
    const std::uint32_t rewardGil            = guildleveId == 12463 ? 140U : guildleveId == 12464 ? 160U
                                                                         : emeraldMoss            ? 50U
                                                                         : guildleveId == 11663   ? 140U
                                                                         : guildleveId == 11664   ? 160U
                                                                         : guildleveId == 11668   ? 100U
                                                                         : skullValley            ? 70U
                                                                         : guildleveId == 12423   ? 50U
                                                                         : guildleveId == 12424   ? 80U
                                                                         : guildleveId == 11623   ? 70U
                                                                         : guildleveId == 11624   ? 80U
                                                                         : guildleveId == 12468   ? 140U
                                                                         : mixed                  ? 100U
                                                                         : guildleveId == 10824   ? 80U
                                                                                                  : 50U;
    const std::uint32_t rewardExp            = guildleveId == 12463 ? 900U : guildleveId == 12464 ? 1100U
                                                                         : emeraldMoss            ? 250U
                                                                         : guildleveId == 11663   ? 900U
                                                                         : guildleveId == 11664   ? 1100U
                                                                         : guildleveId == 11668   ? 500U
                                                                         : skullValley            ? 450U
                                                                         : guildleveId == 12423   ? 250U
                                                                         : guildleveId == 12424   ? 550U
                                                                         : guildleveId == 11623   ? 450U
                                                                         : guildleveId == 11624   ? 550U
                                                                         : guildleveId == 12468   ? 900U
                                                                         : mixed                  ? 500U
                                                                         : guildleveId == 10824   ? 550U
                                                                                                  : 250U;
    const std::uint32_t mixedItemBattleNpcId = guildleveId == 12468 ? 62468000U : guildleveId == 11668 ? 61668000U
                                                                                                       : 60868000U;
    // The last clear-only NPC; earlier ones are mixedItemBattleNpcId + 1 .. mixedClearBattleNpcId - 1.
    const std::uint32_t mixedClearBattleNpcId = mixedItemBattleNpcId + rosterSize - 1U;
    return { emeraldMoss, campTranquil, skullValley, horizon, mixed, rosterSize, blackBrush, bentbranch, zoneId, itemId, outputCount, markerBase, aimTarget, areaName, firstBattleNpcId, targetClassId, rewardGil, rewardExp, mixedItemBattleNpcId, mixedClearBattleNpcId };
}

void ExerciseGuildleveItemRoster(const std::uint16_t guildleveId, const bool burstRetry = false)
{
    const bool loseFinalReply = GENERATE(false, true);
    INFO(guildleveId);
    INFO(loseFinalReply);
    const auto [emeraldMoss, campTranquil, skullValley, horizon, mixed, rosterSize, blackBrush, bentbranch, zoneId, itemId, outputCount, markerBase, aimTarget, areaName, firstBattleNpcId, targetClassId, rewardGil, rewardExp, mixedItemBattleNpcId, mixedClearBattleNpcId] = ExpectedGuildleveItemRoster(guildleveId);
    const auto&                    data                                                                                                                                                                                                                                       = *bahamut::test::ProductionMapStaticData();
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    for (const std::uint32_t id : { 0x100U, 0x200U })
    {
        bahamut::test::PlayerSpec spec;
        spec.sessionId      = id;
        spec.name           = id == 0x100 ? "Leve First" : "Leve Second";
        spec.zoneId         = zoneId;
        spec.position       = campTranquil ? bahamut::map::CharacterPosition{ 734.000, -12.000, 1126.000, 0.000 } : emeraldMoss ? bahamut::map::CharacterPosition{ -1052.000, 20.600, -1760.000, 0.000 }
                                                                                                                : horizon       ? bahamut::map::CharacterPosition{ -1314.650, 56.021, -145.546, 0.000 }
                                                                                                                : skullValley   ? bahamut::map::CharacterPosition{ -991.880, 61.710, -1120.790, 0.000 }
                                                                                                                : bentbranch    ? bahamut::map::CharacterPosition{ 288.000, 4.000, -543.928, 0.000 }
                                                                                                                : blackBrush    ? bahamut::map::CharacterPosition{ 35.806, 200.000, -479.864, 0.000 }
                                                                                                                : mixed         ? bahamut::map::CharacterPosition{ 1123.290, 45.700, -928.690, 0.000 }
                                                                                                                                : bahamut::map::CharacterPosition{ 29.970, 45.830, -35.470, 0.000 };
        spec.mainSkill      = 3;
        spec.mainSkillLevel = campTranquil ? 20 : emeraldMoss ? 10
                                              : horizon       ? 20
                                              : skullValley   ? 10
                                              : mixed         ? 20
                                                              : 1;
        spec.gmLevel        = 3;
        bahamut::test::TestRegionalGuildleveSpec accepted;
        accepted.guildleveId = guildleveId;
        accepted.aimTargets  = { aimTarget, static_cast<std::uint8_t>(skullValley ? 2 : 0), 0, 0 };
        spec.regionalGuildleves.push_back(accepted);
        auto character                                 = bahamut::test::MakeTestCharacter(spec);
        character.regionalGuildleves.front().rewardGil = rewardGil;
        character.regionalGuildleves.front().rewardExp = rewardExp;
        app.RegisterCharacter(std::move(character));
    }
    bahamut::test::TestPlayer first(app, 0x100), second(app, 0x200);
    const auto                camp = bahamut::test::ProductionScriptActorId(zoneId, campTranquil ? "Camp_Tranquil_Aetheryte" : emeraldMoss ? "Camp_Emeraldmoss_Aetheryte"
                                                                                                                           : horizon       ? "Camp_Horizon_Aetheryte"
                                                                                                                           : skullValley   ? "Camp_Skullvalley_Aetheryte"
                                                                                                                           : bentbranch    ? "Camp_Bentbranch_Aetheryte"
                                                                                                                           : blackBrush    ? "Camp_Blackbrush_Aetheryte"
                                                                                                                           : mixed         ? "Camp_Bloodshore_Aetheryte"
                                                                                                                                           : "Camp_Beardedrock_Aetheryte");
    REQUIRE(camp != 0);
    // Item hunts run on the Gather Director; the mixed rosters keep the sweep one.
    const std::string directorName = mixed ? "Guildleve/PrivateGLBattleSweepNormal" : "Guildleve/PrivateGLBattleGatherNormal";
    auto              enter        = [&](bahamut::test::TestPlayer& player, std::uint32_t id)
    {
        REQUIRE(player.Login().succeeded);
        // The run starts in the zone the client has already finished loading; the owner's duty
        // stream and the zone's actor presentation both wait for that zone-in.
        REQUIRE(CompleteZoneIn(app.Runtime(), id));
        player.SeedStreamedActor(camp);
        REQUIRE(player.StartEvent(camp, "talkDefault", 2).succeeded);
        REQUIRE(player.UpdateEvent(camp, 2, { 0x00, 0xff, 0xff, 0xff, 0xff, 0x0f }).succeeded);
        REQUIRE(player.UpdateEvent(camp, 2, { 0x00, 0, 0, 0, 0, 0x00, 0, 0, static_cast<std::uint8_t>(guildleveId >> 8), static_cast<std::uint8_t>(guildleveId), 0x0f }).succeeded);
        REQUIRE(player.UpdateEvent(camp, 2, { 0x00, 0, 0, 0, 0, 0x03, 0x0f }).succeeded);
        REQUIRE(player.UpdateEvent(camp, 2, { 0x00, 0, 0, 0, 3, 0x0f }).succeeded);
        REQUIRE(player.UpdateEvent(camp, 2, { 0x00, 0, 0, 0, 3, 0x0f }).succeeded);
        const auto master = player.FindDirector(directorName);
        REQUIRE(master != 0);
        CHECK(player.CurrentPrivateAreaType() == 0);
        CHECK(player.CurrentPrivateAreaType() == 0);
        const auto resumed = player.AdvanceEventTime(3.0);
        INFO(resumed.errorName);
        REQUIRE(resumed.succeeded);
        // The run stays in the player's zone: no private area, no instance stamp.
        CHECK(player.CurrentPrivateAreaName().empty());
        const auto* entered = app.Runtime().Sessions().GetSession(id);
        REQUIRE(entered);
        CHECK(entered->zoneId == zoneId);
        CHECK(entered->character->currentContentInstanceId == 0);
        REQUIRE(entered->contentAreas.size() == 1);
        CHECK(entered->contentAreas.front().inPlace);
        CHECK(entered->contentAreas.front().areaName == areaName);
        auto startSends = player.DrainPendingSessionSends().clientSends;
        startSends.insert(startSends.end(), resumed.clientSends.begin(), resumed.clientSends.end());
        // The counted row shows from the start; a mixed roster's item row stays off.
        CHECK(SendsGuildleveRow(startSends, 0, 0, 1));
        CHECK(SendsGuildleveRow(startSends, 3, 0, 0));
        REQUIRE(AnswerAreaDirectorKick(player, resumed) != 0);
        return master;
    };
    const auto firstMaster   = enter(first, 0x100);
    const auto secondMaster  = enter(second, 0x200);
    auto*      firstSession  = app.Runtime().Sessions().GetSession(0x100);
    auto*      secondSession = app.Runtime().Sessions().GetSession(0x200);
    REQUIRE(firstSession);
    REQUIRE(secondSession);
    REQUIRE(firstSession->contentAreas.size() == 1);
    REQUIRE(secondSession->contentAreas.size() == 1);
    auto       firstArea  = firstSession->contentAreas.front();
    const auto secondArea = secondSession->contentAreas.front();
    CHECK(firstArea.guildleveDirectorActorId == firstMaster);
    CHECK(secondArea.guildleveDirectorActorId == secondMaster);
    CHECK(firstArea.guildleveAttemptCount == 1);
    CHECK(firstArea.guildleveId == guildleveId);
    CHECK(firstArea.directorActorId != firstMaster);
    CHECK(bahamut::map::ContentInstanceIdOf(firstArea) != bahamut::map::ContentInstanceIdOf(secondArea));
    REQUIRE(firstArea.spawnedActors.size() == (mixed ? rosterSize + 3U : outputCount + 3U));
    REQUIRE(secondArea.spawnedActors.size() == (mixed ? rosterSize + 3U : outputCount + 3U));
    for (const auto& actor : firstArea.spawnedActors)
    {
        CHECK(std::none_of(secondArea.spawnedActors.begin(), secondArea.spawnedActors.end(), [&actor](const auto& other)
                           {
                               return other.actorId == actor.actorId;
                           }));
        if (actor.isHostile && !mixed)
        {
            CHECK(actor.battleNpcId >= firstBattleNpcId);
            CHECK(actor.battleNpcId < firstBattleNpcId + outputCount);
            CHECK(actor.actorClassId == (skullValley && actor.battleNpcId >= 60883002U ? 2204102U : targetClassId));
        }
        if (!actor.isHostile)
        {
            REQUIRE(actor.eventConditions);
            REQUIRE(actor.eventConditions->pushWithCircleEventConditions.size() == 1);
            const auto& circle = actor.eventConditions->pushWithCircleEventConditions.front();
            CHECK(circle.conditionName == "guildleveArea" + std::to_string(actor.battleNpcId - markerBase));
            CHECK(circle.radius == 15.0F);
            CHECK(circle.outwards);
            CHECK(circle.silent);
            CHECK(circle.isEnabled);
        }
    }
    REQUIRE(first.DriveSignal("battleComplete").succeeded);
    CHECK(first.CurrentPrivateAreaType() == 0);
    CHECK(firstSession->character->regionalGuildleves.front().state == bahamut::map::CharacterRegionalGuildleve::AttemptState::Active);
    if (mixed)
    {
        // Every pair of the mixed rosters hides a real enemy. Hitting the decoys shows them.
        const auto row = std::find_if(data.guildleves.begin(), data.guildleves.end(), [guildleveId](const auto& entry)
                                      {
                                          return entry.guildleveId == guildleveId;
                                      });
        REQUIRE(row != data.guildleves.end());
        REQUIRE(row->placement);
        RevealDecoys(app, first, 0x100, *row->placement);
        firstArea = firstSession->contentAreas.front();
    }
    if (burstRetry)
    {
        // Every receipt fails at death, so all roster members come due on the same tick.
        class FailingReceipts final : public bahamut::db::Database
        {
        public:
            FailingReceipts()
            : real_(&bahamut::db::GetDatabase())
            {
            }

            std::unique_ptr<bahamut::db::ResultSet> Execute(const std::string& query, const std::vector<bahamut::db::BoundValue>& parameters) override
            {
                if (query == std::string(bahamut::map::kRecordGuildleveRosterItemSql))
                {
                    ++receiptTransactions;
                    if (failReceipts)
                    {
                        return nullptr;
                    }
                }
                return real_->Execute(query, parameters);
            }

            std::string GetVersion() override
            {
                return real_->GetVersion();
            }

            std::string GetDriverVersion() override
            {
                return real_->GetDriverVersion();
            }

            std::size_t receiptTransactions = 0;
            bool        failReceipts        = true;

        private:
            bahamut::db::Database* real_;
        } database;

        bahamut::db::testing::ScopedDatabaseInstall     install(&database);
        std::vector<bahamut::map::MapContentActorState> hostiles;
        for (const auto& actor : firstArea.spawnedActors)
        {
            if (actor.isHostile)
            {
                hostiles.push_back(actor);
            }
        }
        REQUIRE(hostiles.size() == outputCount);
        for (const auto& actor : hostiles)
        {
            app.DamageMob(actor.actorId, 0x100, 65535);
        }
        CHECK(database.receiptTransactions == hostiles.size());
        CHECK(firstSession->character->regionalGuildleves.front().aimCurrent == std::array<std::uint8_t, 4>{});
        std::uint64_t dueAt        = 0;
        std::size_t   pendingCount = 0;
        for (const auto& actor : firstSession->contentAreas.front().spawnedActors)
        {
            if (actor.guildleveItemPending)
            {
                ++pendingCount;
                dueAt = std::max(dueAt, actor.guildleveItemRetryAtMillis);
            }
        }
        REQUIRE(pendingCount == hostiles.size());
        database.failReceipts  = false;
        std::size_t maxPerTick = 0;
        std::size_t ticks      = 0;
        for (; ticks < hostiles.size() * 2 && firstSession->character->regionalGuildleves.front().aimCurrent[0] < aimTarget; ++ticks)
        {
            const auto before = database.receiptTransactions;
            app.Runtime().TickContentUpdate(dueAt + ticks);
            maxPerTick = std::max(maxPerTick, database.receiptTransactions - before);
        }
        CHECK(maxPerTick == 1);
        CHECK(ticks == hostiles.size());
        CHECK(firstSession->character->regionalGuildleves.front().aimCurrent == std::array<std::uint8_t, 4>{ aimTarget, 0, 0, 0 });
        app.Runtime().TickContentUpdate(dueAt + ticks);
        CHECK(firstSession->character->regionalGuildleves.front().state == bahamut::map::CharacterRegionalGuildleve::AttemptState::Completed);
        return;
    }

    std::uint32_t savedAt = 0;
    if (loseFinalReply)
    {
        class LostProgressReply final : public bahamut::db::Database
        {
        public:
            LostProgressReply()
            : real_(&bahamut::db::GetDatabase())
            {
            }

            ~LostProgressReply() override
            {
                static_cast<void>(real_->Execute("SET timestamp = 0", {}));
            }

            std::unique_ptr<bahamut::db::ResultSet> Execute(const std::string& query, const std::vector<bahamut::db::BoundValue>& parameters) override
            {
                auto result = real_->Execute(query, parameters);
                if (query == "START TRANSACTION" || query == "ROLLBACK")
                {
                    progressRecorded_ = false;
                }
                if ((query == std::string(bahamut::map::kRecordGuildleveRosterItemSql) ||
                     query == std::string(bahamut::map::kAdvanceGuildleveMixedClearSql)) &&
                    result && result->RowsAffected() == 1)
                {
                    progressRecorded_ = true;
                }
                if (query == "COMMIT")
                {
                    // Kill EXP saves first; lose only the transaction that wrote owned progress.
                    const bool loseProgress = loseCommit && progressRecorded_ && result;
                    progressRecorded_       = false;
                    if (loseProgress)
                    {
                        loseCommit        = false;
                        lostProgressReply = true;
                        bahamut::db::detail::SetLastErrorNumber(2013);
                        return nullptr;
                    }
                }
                return result;
            }

            std::string GetVersion() override
            {
                return real_->GetVersion();
            }

            std::string GetDriverVersion() override
            {
                return real_->GetDriverVersion();
            }

            bool loseCommit        = false;
            bool lostProgressReply = false;

        private:
            bahamut::db::Database* real_;
            bool                   progressRecorded_ = false;
        } database;

        if (mixed)
        {
            const auto item  = std::find_if(firstArea.spawnedActors.begin(), firstArea.spawnedActors.end(), [mixedItemBattleNpcId](const auto& actor)
                                            {
                                               return actor.battleNpcId == mixedItemBattleNpcId;
                                            });
            const auto clear = std::find_if(firstArea.spawnedActors.begin(), firstArea.spawnedActors.end(), [mixedClearBattleNpcId](const auto& actor)
                                            {
                                                return actor.battleNpcId == mixedClearBattleNpcId;
                                            });
            REQUIRE(item != firstArea.spawnedActors.end());
            REQUIRE(clear != firstArea.spawnedActors.end());
            app.DamageMob(item->actorId, 0x100, 65535);
            CHECK(firstSession->character->regionalGuildleves.front().aimCurrent[0] == 1);
            for (std::uint32_t middle = mixedItemBattleNpcId + 1U; middle < mixedClearBattleNpcId; ++middle)
            {
                const auto other = std::find_if(firstArea.spawnedActors.begin(), firstArea.spawnedActors.end(), [middle](const auto& actor)
                                                {
                                                    return actor.battleNpcId == middle;
                                                });
                REQUIRE(other != firstArea.spawnedActors.end());
                app.DamageMob(other->actorId, 0x100, 65535);
                CHECK(firstSession->character->regionalGuildleves.front().aimCurrent[0] == 1U + (middle - mixedItemBattleNpcId));
            }
            database.loseCommit = true;
            {
                bahamut::db::testing::ScopedDatabaseInstall install(&database);
                app.DamageMob(clear->actorId, 0x100, 65535);
            }
            CHECK_FALSE(database.loseCommit);
            CHECK(database.lostProgressReply);
            CHECK(firstSession->guildleveItemReloadPending);
            CHECK(firstSession->character->regionalGuildleves.front().state == bahamut::map::CharacterRegionalGuildleve::AttemptState::Active);
            CHECK(firstSession->character->regionalGuildleves.front().aimCurrent[0] == rosterSize - 1U);
            const auto pending = std::find_if(firstSession->contentAreas.front().spawnedActors.begin(), firstSession->contentAreas.front().spawnedActors.end(), [mixedClearBattleNpcId](const auto& row)
                                              {
                                                  return row.guildleveItemPending && row.battleNpcId == mixedClearBattleNpcId;
                                              });
            REQUIRE(pending != firstSession->contentAreas.front().spawnedActors.end());
            const auto observedAt = pending->guildleveClearObservedTimeUtc;
            const auto catalog    = bahamut::db::PreparedStmt("SELECT time_limit FROM guildleve WHERE id=?", guildleveId);
            REQUIRE(catalog);
            REQUIRE(catalog->Next());
            const auto deadline = firstSession->character->regionalGuildleves.front().startTime + catalog->Get<std::uint32_t>("time_limit") * 60U;
            REQUIRE(observedAt != 0);
            CHECK(observedAt <= deadline);
            const auto receipt = bahamut::db::PreparedStmt("SELECT UNIX_TIMESTAMP(acquired_at) AS acquired_at FROM chara_quest_guildleve_item_acquisition WHERE character_id=? AND guildleve_id=? AND attempt_count=? AND battle_npc_id=?", 0x100U, guildleveId, std::uint16_t{ 1 }, mixedItemBattleNpcId);
            REQUIRE(receipt);
            REQUIRE(receipt->Next());
            const auto acquiredAt = receipt->Get<std::uint32_t>("acquired_at");
            CHECK(acquiredAt <= deadline);
            // The connector retry clock advances; the owned event time remains frozen.
            REQUIRE(bahamut::db::PreparedStmt("SET timestamp = ?", deadline + 1U));
            app.Runtime().TickContentUpdate(pending->guildleveItemRetryAtMillis);
            CHECK_FALSE(firstSession->guildleveItemReloadPending);
            CHECK(firstSession->character->regionalGuildleves.front().state == bahamut::map::CharacterRegionalGuildleve::AttemptState::Completed);
            CHECK(firstSession->character->regionalGuildleves.front().completionTime == std::max(observedAt, acquiredAt));
            REQUIRE(bahamut::db::PreparedStmt("SET timestamp = 0"));
        }
        else
        {
            const auto clock = bahamut::db::PreparedStmt("SELECT UNIX_TIMESTAMP() AS now_utc,time_limit FROM guildleve WHERE id=?", guildleveId);
            REQUIRE(clock);
            REQUIRE(clock->Next());
            const auto deadline = clock->Get<std::uint32_t>("now_utc");
            const auto duration = clock->Get<std::uint32_t>("time_limit") * 60U;
            REQUIRE(deadline > duration);
            const auto start = deadline - duration;
            REQUIRE(bahamut::db::PreparedStmt("UPDATE chara_quest_guildleve_regional SET start_time=? WHERE character_id=? AND guildleve_id=?", start, 0x100U, guildleveId));
            firstSession->character->regionalGuildleves.front().startTime = start;
            const auto master                                             = std::find_if(firstSession->directors.begin(), firstSession->directors.end(), [firstMaster](const auto& row)
                                                                                         {
                                                 return row.actorId == firstMaster;
                                                                                         });
            REQUIRE(master != firstSession->directors.end());
            master->guildleve->startTime = start;
            // Persist actual receipts before the deadline; the Lua clock has crossed it.
            REQUIRE(bahamut::db::PreparedStmt("SET timestamp = ?", deadline - 1));
            {
                bahamut::db::testing::ScopedDatabaseInstall install(&database);
                unsigned int                                target = 0;
                for (const auto& actor : firstArea.spawnedActors)
                {
                    if (!actor.isHostile)
                    {
                        continue;
                    }
                    database.loseCommit = ++target == outputCount;
                    app.DamageMob(actor.actorId, 0x100, 65535);
                }
            }
            CHECK_FALSE(database.loseCommit);
            CHECK(database.lostProgressReply);
            CHECK(firstSession->guildleveItemReloadPending);
            if (skullValley)
            {
                CHECK((firstSession->character->regionalGuildleves.front().aimCurrent == std::array<std::uint8_t, 4>{ 2, 1, 0, 0 }));
            }
            else
            {
                CHECK(firstSession->character->regionalGuildleves.front().aimCurrent[0] == outputCount - 1U);
            }
            CHECK(firstSession->character->regionalGuildleves.front().state == bahamut::map::CharacterRegionalGuildleve::AttemptState::Active);
            const auto receipt = bahamut::db::PreparedStmt("SELECT MAX(UNIX_TIMESTAMP(acquired_at)) AS acquired_at FROM chara_quest_guildleve_item_acquisition WHERE character_id=? AND guildleve_id=? AND attempt_count=?", 0x100U, guildleveId, std::uint16_t{ 1 });
            REQUIRE(receipt);
            REQUIRE(receipt->Next());
            savedAt = receipt->Get<std::uint32_t>("acquired_at");
            CHECK(savedAt < deadline);
            REQUIRE(bahamut::db::PreparedStmt("SET timestamp = 0"));
            const auto pending = std::find_if(firstSession->contentAreas.front().spawnedActors.begin(), firstSession->contentAreas.front().spawnedActors.end(), [](const auto& row)
                                              {
                                                  return row.guildleveItemPending;
                                              });
            REQUIRE(pending != firstSession->contentAreas.front().spawnedActors.end());
            app.Runtime().TickContentUpdate(pending->guildleveItemRetryAtMillis);
            CHECK_FALSE(firstSession->guildleveItemReloadPending);
            CHECK(firstSession->character->regionalGuildleves.front().state == bahamut::map::CharacterRegionalGuildleve::AttemptState::Completed);
            CHECK(firstSession->character->regionalGuildleves.front().completionTime == savedAt);
        }
    }
    else
    {
        if (mixed)
        {
            // Clear-only kills before the item is held must not progress.
            for (std::uint32_t clearId = mixedItemBattleNpcId + 1U; clearId <= mixedClearBattleNpcId; ++clearId)
            {
                const auto clear = std::find_if(firstArea.spawnedActors.begin(), firstArea.spawnedActors.end(), [clearId](const auto& actor)
                                                {
                                                    return actor.battleNpcId == clearId;
                                                });
                REQUIRE(clear != firstArea.spawnedActors.end());
                app.DamageMob(clear->actorId, 0x100, 65535);
                CHECK(firstSession->character->regionalGuildleves.front().aimCurrent[0] == 0);
                CHECK_FALSE(firstSession->guildleveItemReloadPending);
            }
            const auto item = std::find_if(firstArea.spawnedActors.begin(), firstArea.spawnedActors.end(), [mixedItemBattleNpcId](const auto& actor)
                                           {
                                               return actor.battleNpcId == mixedItemBattleNpcId;
                                           });
            REQUIRE(item != firstArea.spawnedActors.end());
            app.DamageMob(item->actorId, 0x100, 65535);
        }
        else
        {
            static_cast<void>(first.DrainPendingSessionSends());
            std::vector<bahamut::protocol::SubPacket> killSends;
            for (const auto& actor : firstArea.spawnedActors)
            {
                if (actor.isHostile)
                {
                    auto killed = app.Runtime().DamageMob(actor.actorId, 0x100, 65535);
                    std::move(killed.clientSends.begin(), killed.clientSends.end(), std::back_inserter(killSends));
                }
            }
            // Each saved acquisition reports its item once.
            CHECK(bahamut::test::CountGameMessages(killSends, 50043) + bahamut::test::CountGameMessages(first.DrainPendingSessionSends().clientSends, 50043) == outputCount);
        }
    }
    auto findNormal = [](const bahamut::map::CharacterCore& character) -> const bahamut::map::CharacterItemPackage*
    {
        const auto package = std::find_if(character.itemPackages.begin(), character.itemPackages.end(), [](const auto& row)
                                          {
                                              return row.packageId == bahamut::map::kCharacterItemPackageNormal;
                                          });
        return package == character.itemPackages.end() ? nullptr : &*package;
    };
    const auto* firstNormal = findNormal(*firstSession->character);
    REQUIRE(firstNormal);
    CHECK(std::count_if(firstNormal->items.begin(), firstNormal->items.end(), [itemId, skullValley](const auto& item)
                        {
                            return (item.itemId == itemId || (skullValley && item.itemId == 12000044U)) && item.quantity == 1 && item.quality == 0;
                        }) == outputCount);
    CHECK(firstSession->character->regionalGuildleves.front().aimCurrent[0] == (mixed && !loseFinalReply ? 1 : aimTarget));
    CHECK(secondSession->character->regionalGuildleves.front().aimCurrent[0] == 0);
    if (skullValley)
    {
        CHECK((firstSession->character->regionalGuildleves.front().aimCurrent == std::array<std::uint8_t, 4>{ 2, 2, 0, 0 }));
        for (const auto expectedItem : { 12000043U, 12000044U })
        {
            CHECK(std::count_if(firstNormal->items.begin(), firstNormal->items.end(), [expectedItem](const auto& inventoryItem)
                                {
                                    return inventoryItem.itemId == expectedItem && inventoryItem.quantity == 1 && inventoryItem.quality == 0;
                                }) == 2);
        }
        CHECK((secondSession->character->regionalGuildleves.front().aimCurrent == std::array<std::uint8_t, 4>{ 0, 0, 0, 0 }));
    }
    const auto receipts = bahamut::db::PreparedStmt("SELECT COUNT(*) AS count FROM chara_quest_guildleve_item_acquisition WHERE character_id=? AND guildleve_id=? AND attempt_count=?", 0x100U, guildleveId, std::uint16_t{ 1 });
    REQUIRE(receipts);
    REQUIRE(receipts->Next());
    CHECK(receipts->Get<std::uint32_t>("count") == outputCount);
    const auto outputRows = bahamut::db::PreparedStmt("SELECT battle_npc_id,aim_slot,item_instance_id,item_id,quantity FROM chara_quest_guildleve_item_acquisition WHERE character_id=? AND guildleve_id=? AND attempt_count=?", 0x100U, guildleveId, std::uint16_t{ 1 });
    REQUIRE(outputRows);
    std::vector<std::uint64_t> outputIds;
    while (outputRows->Next())
    {
        const auto outputId = outputRows->Get<std::uint64_t>("item_instance_id");
        REQUIRE(outputId != 0);
        const auto sourceBattleNpcId = outputRows->Get<std::uint32_t>("battle_npc_id");
        const auto receiptAim        = outputRows->Get<std::uint8_t>("aim_slot");
        const auto expectedItem      = skullValley && sourceBattleNpcId >= 60883002U ? 12000044U : itemId;
        if (skullValley)
        {
            CHECK(sourceBattleNpcId >= 60883000U);
            CHECK(sourceBattleNpcId < 60883004U);
            CHECK(receiptAim == (sourceBattleNpcId >= 60883002U ? 1U : 0U));
        }
        CHECK(outputRows->Get<std::uint32_t>("item_id") == expectedItem);
        CHECK(outputRows->Get<std::uint32_t>("quantity") == 1);
        CHECK(std::count_if(firstNormal->items.begin(), firstNormal->items.end(), [outputId](const auto& inventoryItem)
                            {
                                return inventoryItem.serverItemId == outputId;
                            }) == 1);
        CHECK(std::find(outputIds.begin(), outputIds.end(), outputId) == outputIds.end());
        outputIds.push_back(outputId);
    }
    CHECK(outputIds.size() == outputCount);
    const auto replayTarget = std::find_if(firstArea.spawnedActors.begin(), firstArea.spawnedActors.end(), [](const auto& actor)
                                           {
                                               return actor.isHostile;
                                           });
    REQUIRE(replayTarget != firstArea.spawnedActors.end());
    const auto progressBeforeReplay = firstSession->character->regionalGuildleves.front().aimCurrent;
    app.DamageMob(replayTarget->actorId, 0x100, 65535);
    CHECK(firstSession->character->regionalGuildleves.front().aimCurrent == progressBeforeReplay);
    // The retry is due by the wall clock, which can pass the test clock on a slow host.
    std::uint64_t retryAt = 0;
    if (mixed && !loseFinalReply)
    {
        first.TickEventCoroutines(6000);
        for (const auto& actor : firstSession->contentAreas.front().spawnedActors)
        {
            if (actor.guildleveItemPending)
            {
                retryAt = std::max(retryAt, actor.guildleveItemRetryAtMillis);
            }
        }
        REQUIRE(retryAt != 0);
    }
    const auto tickContent = [&]
    {
        if (retryAt != 0)
        {
            app.Runtime().TickContentUpdate(retryAt);
            return;
        }
        first.TickContentUpdate();
    };
    // Held clear-only kills retry one per tick.
    tickContent();
    for (std::uint32_t tick = 0; tick < aimTarget && firstSession->character->regionalGuildleves.front().aimCurrent[0] < aimTarget; ++tick)
    {
        tickContent();
    }
    firstNormal = findNormal(*firstSession->character);
    REQUIRE(firstNormal);
    CHECK(firstSession->character->regionalGuildleves.front().aimCurrent[0] == aimTarget);
    CHECK(firstSession->character->regionalGuildleves.front().state == bahamut::map::CharacterRegionalGuildleve::AttemptState::Completed);
    CHECK(first.CurrentPrivateAreaType() == 0);
    // Completion replaces the accepted quote with the final reward, which the claim then pays.
    const auto completedGil = firstSession->character->regionalGuildleves.front().rewardGil;
    const auto completedExp = firstSession->character->regionalGuildleves.front().rewardExp;
    CHECK(completedGil > rewardGil);
    const auto cleared = std::find_if(firstSession->directors.begin(), firstSession->directors.end(), [firstMaster](const auto& row)
                                      {
                                          return row.actorId == firstMaster;
                                      });
    REQUIRE(cleared != firstSession->directors.end());
    CHECK(cleared->guildleve->uiState[0] == 2);
    const auto& completedArea = firstSession->contentAreas.front();
    const auto  point         = std::find_if(completedArea.spawnedActors.begin(), completedArea.spawnedActors.end(), [](const auto& actor)
                                             {
                                        return actor.actorClassId == 1200040;
                                             });
    REQUIRE(point != completedArea.spawnedActors.end());
    const auto pointId  = point->actorId;
    const auto position = firstSession->character->position;
    const auto move     = BuildPositionUpdatePacket(0x100, static_cast<float>(position.x), static_cast<float>(position.y), static_cast<float>(position.z), static_cast<float>(position.rotation), 2);
    REQUIRE(move);
    // The open-world run has no zone-in spawn. The content beat that spawns the result point streams it to
    // its owner and queues that burst; the same-position move then finds it already streamed.
    auto       pointSends = app.Runtime().DrainPendingSessionSends(0x100);
    const auto replay     = ProcessClientPacket(app.Runtime(), *move);
    REQUIRE(replay.Succeeded());
    pointSends.insert(pointSends.end(), replay.clientSends.begin(), replay.clientSends.end());
    CHECK(ContainsAddActorFromSource(pointSends, pointId));
    CHECK(std::any_of(pointSends.begin(), pointSends.end(), [&](const auto& packet)
                      {
                          return packet.header.sourceId == pointId && HasOpcode(packet, bahamut::protocol::MapServerOpcode::ActorInstantiate) &&
                                 PayloadMatchesString(packet, 0x24, "GuildleveWarpPoint");
                      }));
    CHECK(std::any_of(pointSends.begin(), pointSends.end(), [&](const auto& packet)
                      {
                          return packet.header.sourceId == pointId && HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetTalkEventCondition) &&
                                 PayloadMatchesString(packet, 0x02, "talkDefault");
                      }));
    REQUIRE(first.StartEvent(pointId, "talkDefault", 2).succeeded);
    CHECK(firstSession->character->regionalGuildleves.front().rewardClaimed);
    CHECK(firstSession->character->regionalGuildleves.front().rewardGil == completedGil);
    CHECK(firstSession->character->regionalGuildleves.front().rewardExp == completedExp);
    firstNormal = findNormal(*firstSession->character);
    REQUIRE(firstNormal);
    CHECK(std::none_of(firstNormal->items.begin(), firstNormal->items.end(), [itemId, skullValley](const auto& item)
                       {
                           return item.itemId == itemId || (skullValley && item.itemId == 12000044U);
                       }));
    for (const auto outputId : outputIds)
    {
        CHECK(std::none_of(firstNormal->items.begin(), firstNormal->items.end(), [outputId](const auto& inventoryItem)
                           {
                               return inventoryItem.serverItemId == outputId;
                           }));
    }
    REQUIRE(first.UpdateEvent(pointId, 2, { 0x0f }).succeeded);
    REQUIRE(first.UpdateEvent(pointId, 2, { 0x00, 0, 0, 0, 4, 0x0f }).succeeded);
    CHECK(first.CurrentPrivateAreaType() == 0);
    CHECK(firstSession->character->position.x == static_cast<double>(static_cast<float>(position.x)));
    CHECK(firstSession->character->position.y == static_cast<double>(static_cast<float>(position.y)));
    CHECK(firstSession->character->position.z == static_cast<double>(static_cast<float>(position.z)));
    CHECK(first.FindDirector(directorName) == 0);
    // The finished in-place area despawned its point; the owner must not keep it as streamed.
    CHECK(std::find(firstSession->streamedActorIds.begin(), firstSession->streamedActorIds.end(), pointId) == firstSession->streamedActorIds.end());
    CHECK(second.CurrentPrivateAreaType() == 0);
    const auto secondTarget = std::find_if(secondArea.spawnedActors.begin(), secondArea.spawnedActors.end(), [mixed, mixedItemBattleNpcId](const auto& actor)
                                           {
                                               return actor.isHostile && (!mixed || actor.battleNpcId == mixedItemBattleNpcId);
                                           });
    REQUIRE(secondTarget != secondArea.spawnedActors.end());
    app.DamageMob(secondTarget->actorId, 0x200, 65535);
    CHECK(secondSession->character->regionalGuildleves.front().aimCurrent[0] == 1);
    second.SeedStreamedActor(camp);
    REQUIRE(second.StartEvent(camp, "talkDefault", 2).succeeded);
    REQUIRE(second.UpdateEvent(camp, 2, { 0x00, 0, 0, 0, 6, 0x0f }).succeeded);
    CHECK(secondSession->character->regionalGuildleves.front().state == bahamut::map::CharacterRegionalGuildleve::AttemptState::Failed);
    CHECK(second.CurrentPrivateAreaType() == 0);
    CHECK(second.FindDirector(directorName) == 0);
    second.TickContentUpdate();
    CHECK(second.CurrentPrivateAreaType() == 0);
    CHECK(second.FindDirector(directorName) == 0);
    const auto* secondNormal = findNormal(*secondSession->character);
    REQUIRE(secondNormal);
    CHECK(std::none_of(secondNormal->items.begin(), secondNormal->items.end(), [itemId, skullValley](const auto& item)
                       {
                           return item.itemId == itemId || (skullValley && item.itemId == 12000044U);
                       }));
    CHECK(std::count_if(firstNormal->items.begin(), firstNormal->items.end(), [itemId, skullValley](const auto& item)
                        {
                            return item.itemId == itemId || (skullValley && item.itemId == 12000044U);
                        }) == 0);
}

TEST_CASE("Guildleve item catalog joins every acquisition roster", "[map][guildleve][database][map-runtime-content]")
{
    const auto&                             data = *bahamut::test::ProductionMapStaticData();
    constexpr std::array<std::uint16_t, 15> guildleveIds{ 10823, 10824, 10868, 11623, 11624, 12423, 12424, 10883, 11663, 11664, 11668, 12468, 12443, 12463, 12464 };
    for (const auto guildleveId : guildleveIds)
    {
        INFO(guildleveId);
        const auto                                expected = ExpectedGuildleveItemRoster(guildleveId);
        const std::array<std::uint8_t, 4>         targets{ expected.aimTarget, static_cast<std::uint8_t>(expected.skullValley ? 2 : 0), 0, 0 };
        const std::uint16_t                       level = expected.campTranquil || expected.horizon || expected.mixed ? 20 : expected.emeraldMoss || expected.skullValley ? 10
                                                                                                                                                                          : 1;
        std::array<std::vector<std::uint32_t>, 4> sources;
        const auto                                first = expected.mixed ? expected.mixedItemBattleNpcId : expected.firstBattleNpcId;
        const auto                                count = expected.mixed ? expected.rosterSize : expected.outputCount;
        for (std::uint32_t index = 0; index < count; ++index)
        {
            const auto id = first + index;
            sources[expected.skullValley && index >= 2 ? 1 : 0].push_back(id);
            const auto* source = data.mobSpawnPoints.Find(expected.zoneId, expected.areaName, id);
            REQUIRE(source);
            CHECK(source->actorClassId == (expected.mixed ? 2202603U : expected.skullValley && index >= 2 ? 2204102U
                                                                                                          : expected.targetClassId));
        }
        CheckGuildleveBattleCatalog(data, guildleveId, expected.zoneId, targets, level, expected.markerBase, sources);
        const auto row = std::find_if(data.guildleves.begin(), data.guildleves.end(), [guildleveId](const auto& entry)
                                      {
                                          return entry.guildleveId == guildleveId;
                                      });
        REQUIRE(row != data.guildleves.end());
        CHECK(row->item1 == (expected.mixed ? 0U : expected.itemId));
        CHECK(row->item2 == (expected.skullValley ? 12000044U : 0U));
        CHECK(row->item3 == 0);
        CHECK(row->item4 == (expected.mixed ? expected.itemId : 0U));
        REQUIRE(row->placement);
        CHECK(row->placement->objectiveMode == (expected.mixed ? bahamut::map::data::guildleves::ObjectiveMode::KillAndCollect : bahamut::map::data::guildleves::ObjectiveMode::KillForItems));
        if (expected.mixed)
        {
            REQUIRE(row->placement->mixedItemDrops);
            const std::vector<bahamut::map::data::guildleves::MixedItemDrop> drops{ { 0, expected.mixedItemBattleNpcId, 0, expected.itemId, 1 } };
            CHECK(*row->placement->mixedItemDrops == drops);
            CHECK(sources[0].back() == expected.mixedClearBattleNpcId);
        }
    }
}

TEST_CASE("Guildleve item roster saves only its owned exact acquisitions (id 10823)", "[map][guildleve][lua][database][map-runtime-content]")
{
    ExerciseGuildleveItemRoster(std::uint16_t{ 10823 });
}

TEST_CASE("Guildleve item roster saves only its owned exact acquisitions (id 10868)", "[map][guildleve][lua][database][map-runtime-content]")
{
    ExerciseGuildleveItemRoster(std::uint16_t{ 10868 });
}

TEST_CASE("Guildleve item roster saves only its owned exact acquisitions (id 10883)", "[map][guildleve][lua][database][map-runtime-content]")
{
    ExerciseGuildleveItemRoster(std::uint16_t{ 10883 });
}

TEST_CASE("Guildleve item receipts run one per session per tick (id 11664)", "[map][guildleve][lua][database][map-runtime-content]")
{
    ExerciseGuildleveItemRoster(11664, true);
}

TEST_CASE("Guildleve item roster saves only its owned exact acquisitions (id 12468)", "[map][guildleve][lua][database][map-runtime-content]")
{
    ExerciseGuildleveItemRoster(std::uint16_t{ 12468 });
}

TEST_CASE("Guildleve accept publishes its id in the director initializer arguments (id 12468)", "[map][guildleve][lua][database][map-runtime-content]")
{
    constexpr std::uint16_t        guildleveId = 12468;
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::PlayerSpec      spec;
    spec.sessionId      = 0x100;
    spec.name           = "Leve First";
    spec.zoneId         = 154;
    spec.position       = bahamut::map::CharacterPosition{ 734.000, -12.000, 1126.000, 0.000 };
    spec.mainSkill      = 3;
    spec.mainSkillLevel = 20;
    spec.gmLevel        = 3;
    bahamut::test::TestRegionalGuildleveSpec accepted;
    accepted.guildleveId = guildleveId;
    spec.regionalGuildleves.push_back(accepted);
    app.RegisterCharacter(bahamut::test::MakeTestCharacter(spec));
    bahamut::test::TestPlayer player(app, 0x100);
    const auto                camp = bahamut::test::ProductionScriptActorId(154, "Camp_Tranquil_Aetheryte");
    REQUIRE(camp != 0);
    REQUIRE(player.Login().succeeded);
    player.SeedStreamedActor(camp);

    std::vector<bahamut::test::ClientSendView> sends;
    const auto                                 step = [&](const bahamut::test::EventCallResult& result)
    {
        REQUIRE(result.succeeded);
        sends.insert(sends.end(), result.clientSends.begin(), result.clientSends.end());
        sends.insert(sends.end(), result.zoneInClientSends.begin(), result.zoneInClientSends.end());
    };
    step(player.StartEvent(camp, "talkDefault", 2));
    step(player.UpdateEvent(camp, 2, { 0x00, 0xff, 0xff, 0xff, 0xff, 0x0f }));
    step(player.UpdateEvent(camp, 2, { 0x00, 0, 0, 0, 0, 0x00, 0, 0, static_cast<std::uint8_t>(guildleveId >> 8), static_cast<std::uint8_t>(guildleveId), 0x0f }));
    step(player.UpdateEvent(camp, 2, { 0x00, 0, 0, 0, 0, 0x03, 0x0f }));
    step(player.UpdateEvent(camp, 2, { 0x00, 0, 0, 0, 3, 0x0f }));
    step(player.UpdateEvent(camp, 2, { 0x00, 0, 0, 0, 3, 0x0f }));
    const auto master = player.FindDirector("Guildleve/PrivateGLBattleSweepNormal");
    REQUIRE(master != 0);

    const auto found = std::find_if(sends.begin(), sends.end(), [master](const auto& packet)
                                    {
                                        return packet.sourceId == master &&
                                               packet.opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::ActorInstantiate);
                                    });
    REQUIRE(found != sends.end());
    constexpr std::string_view path = "/Director/Guildleve/PrivateGLBattleSweepNormal";
    // Integers follow the path, its NUL and five Boolean controls, each as a tag byte and four big-endian bytes.
    const std::size_t first = 0x44 + 1 + path.size() + 1 + 5;
    // border_id 20004 (PROVISIONAL director id), the leve, aetheryte 1280066's location 6, zero markers, END.
    std::vector<std::uint8_t> expectedTail;
    for (const std::uint32_t value : { 20004U, 12468U, 6U, 0U, 0U, 0U })
    {
        bahamut::protocol::game::support::AppendLuaInt32(expectedTail, static_cast<std::int32_t>(value));
    }
    bahamut::protocol::game::support::AppendLuaEnd(expectedTail);
    REQUIRE(found->payload.size() >= first + expectedTail.size());
    CHECK(std::vector<std::uint8_t>(found->payload.begin() + first, found->payload.begin() + first + expectedTail.size()) == expectedTail);
}

TEST_CASE("Guildleve item roster saves only its owned exact acquisitions (id 12464)", "[map][guildleve][lua][database][map-runtime-content]")
{
    ExerciseGuildleveItemRoster(std::uint16_t{ 12464 });
}

// The accepted quote a seeded journal starts from. Completion replaces it.
static constexpr std::uint32_t kSeededQuoteGil = 100U;
static constexpr std::uint32_t kSeededQuoteExp = 500U;

TEST_CASE("Guildleve item collection uses its actual camp sources and terminal owners", "[map][guildleve][lua][database][map-runtime-content]")
{
    const bool                     complete = GENERATE(false, true);
    bahamut::test::TestApplication app{ bahamut::test::MapStaticDataWithCollectGuildleves() };
    const std::uint16_t            guildleveId = GENERATE(std::uint16_t{ 10863 }, std::uint16_t{ 11643 }, std::uint16_t{ 10864 });
    const bool                     drybone     = guildleveId == 11643;
    const std::uint32_t            campClassId = drybone ? 1280033U : 1280005U;
    const std::string              campName    = drybone ? "Camp_Drybone_Aetheryte" : "Camp_Bloodshore_Aetheryte";
    const auto                     catalog     = bahamut::db::PreparedStmt("SELECT level,aim_num1 FROM guildleve WHERE id=?", guildleveId);
    REQUIRE(catalog);
    REQUIRE(catalog->Next());
    const auto campRow = bahamut::db::PreparedStmt("SELECT zone_id,position_x AS x,position_y AS y,position_z AS z FROM actor_spawn_locations WHERE actor_class_id=? AND unique_id=?", campClassId, campName);
    REQUIRE(campRow);
    REQUIRE(campRow->Next());
    std::ifstream input(bahamut::test::CollectGuildlevePlacementPath(guildleveId));
    REQUIRE(input);
    const std::string text((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    const auto        placement = bahamut::map::data::guildleves::Decode(text);
    REQUIRE(placement.interactionSources);
    const auto&               sources = *placement.interactionSources;
    bahamut::test::PlayerSpec spec;
    spec.sessionId      = 0x100;
    spec.zoneId         = campRow->Get<std::uint32_t>("zone_id");
    spec.position       = { campRow->Get<double>("x"), campRow->Get<double>("y"), campRow->Get<double>("z"), 0 };
    spec.mainSkill      = 3;
    spec.mainSkillLevel = catalog->Get<std::uint16_t>("level");
    spec.gmLevel        = 3;
    bahamut::test::TestRegionalGuildleveSpec accepted;
    accepted.guildleveId = guildleveId;
    accepted.aimTargets  = { catalog->Get<std::uint8_t>("aim_num1"), 0, 0, 0 };
    spec.regionalGuildleves.push_back(accepted);
    auto character                                 = bahamut::test::MakeTestCharacter(spec);
    character.regionalGuildleves.front().rewardGil = kSeededQuoteGil;
    character.regionalGuildleves.front().rewardExp = kSeededQuoteExp;
    app.RegisterCharacter(std::move(character));
    bahamut::test::TestPlayer player(app, spec.sessionId);
    const auto                camp = bahamut::test::ProductionScriptActorId(spec.zoneId, campName);
    REQUIRE(camp != 0);
    REQUIRE(player.Login().succeeded);
    player.SeedStreamedActor(camp);
    REQUIRE(player.StartEvent(camp, "talkDefault", 2).succeeded);
    REQUIRE(player.UpdateEvent(camp, 2, { 0x00, 0xff, 0xff, 0xff, 0xff, 0x0f }).succeeded);
    REQUIRE(player.UpdateEvent(camp, 2, { 0x00, 0, 0, 0, 0, 0x00, 0, 0, static_cast<std::uint8_t>(guildleveId >> 8), static_cast<std::uint8_t>(guildleveId), 0x0f }).succeeded);
    REQUIRE(player.UpdateEvent(camp, 2, { 0x00, 0, 0, 0, 0, 0x03, 0x0f }).succeeded);
    REQUIRE(player.UpdateEvent(camp, 2, { 0x00, 0, 0, 0, 3, 0x0f }).succeeded);
    REQUIRE(player.UpdateEvent(camp, 2, { 0x00, 0, 0, 0, 3, 0x0f }).succeeded);
    const auto master = player.FindDirector("Guildleve/PrivateGLBattleGatherNormal");
    REQUIRE(master != 0);
    const auto resumed = player.AdvanceEventTime(3.0);
    REQUIRE(resumed.succeeded);
    auto startSends = player.DrainPendingSessionSends().clientSends;
    startSends.insert(startSends.end(), resumed.clientSends.begin(), resumed.clientSends.end());
    CHECK(SendsGuildleveRow(startSends, 0, 0, 1));
    REQUIRE(player.CurrentPrivateAreaName().empty());
    const auto director = AnswerAreaDirectorKick(player, resumed);
    REQUIRE(director != 0);
    auto* session = app.Runtime().Sessions().GetSession(spec.sessionId);
    REQUIRE(session);
    REQUIRE(session->contentAreas.size() == 1);
    auto moveToActor = [&](const bahamut::map::MapContentActorState& actor)
    {
        const auto actorId         = actor.actorId;
        const bool alreadyStreamed = std::find(session->streamedActorIds.begin(), session->streamedActorIds.end(), actorId) != session->streamedActorIds.end();
        const auto position        = actor.position;
        const auto move            = BuildPositionUpdatePacket(spec.sessionId, static_cast<float>(position.x), static_cast<float>(position.y), static_cast<float>(position.z), static_cast<float>(position.rotation), 2);
        REQUIRE(move);
        const auto replay = ProcessClientPacket(app.Runtime(), *move);
        INFO("collection replay runtime=" << bahamut::map::ToString(replay.error));
        REQUIRE(replay.Succeeded());
        CHECK(std::find(session->streamedActorIds.begin(), session->streamedActorIds.end(), actorId) != session->streamedActorIds.end());
        if (!alreadyStreamed)
        {
            CHECK(ContainsAddActorFromSource(replay.clientSends, actorId));
            CHECK(std::any_of(replay.clientSends.begin(), replay.clientSends.end(), [&](const auto& packet)
                              {
                                  return packet.header.sourceId == actorId && HasOpcode(packet, bahamut::protocol::MapServerOpcode::ActorInstantiate);
                              }));
            CHECK(std::any_of(replay.clientSends.begin(), replay.clientSends.end(), [&](const auto& packet)
                              {
                                  return packet.header.sourceId == actorId && HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetTalkEventCondition) &&
                                         PayloadMatchesString(packet, 0x02, "talkDefault");
                              }));
        }
    };
    std::vector<bahamut::test::ClientSendView> clicked;
    auto                                       click = [&](std::size_t stage)
    {
        const auto& source = sources[stage];
        const auto  actor  = std::find_if(session->contentAreas.front().spawnedActors.begin(), session->contentAreas.front().spawnedActors.end(), [&](const auto& row)
                                          {
                                            return row.uniqueId == source.uniqueId;
                                          });
        REQUIRE(actor != session->contentAreas.front().spawnedActors.end());
        CHECK(actor->classPath == "/chara/npc/populace/PopulaceStandard");
        REQUIRE(actor->eventConditions);
        REQUIRE(actor->eventConditions->talkEventConditions.size() == 1);
        CHECK(actor->eventConditions->talkEventConditions.front().priority == 1);
        CHECK(actor->eventConditions->talkEventConditions.front().nonBlocking == 0);
        moveToActor(*actor);
        const auto used = player.StartEvent(actor->actorId, "talkDefault", 2);
        REQUIRE(used.succeeded);
        clicked.insert(clicked.end(), used.clientSends.begin(), used.clientSends.end());
    };
    static_cast<void>(player.DrainPendingSessionSends());
    clicked.clear();
    click(0);
    click(0);
    CHECK(session->character->regionalGuildleves.front().aimCurrent[0] == 1);
    const auto queued = player.DrainPendingSessionSends().clientSends;
    CHECK((SendsGuildleveRow(clicked, 0, 1, 1) || SendsGuildleveRow(queued, 0, 1, 1)));
    if (complete)
    {
        for (std::size_t stage = 1; stage < sources.size(); ++stage)
        {
            click(stage);
        }
        CHECK(session->character->regionalGuildleves.front().state == bahamut::map::CharacterRegionalGuildleve::AttemptState::Completed);
        player.TickContentUpdate();
        const auto point = std::find_if(session->contentAreas.front().spawnedActors.begin(), session->contentAreas.front().spawnedActors.end(), [](const auto& row)
                                        {
                                            return row.actorClassId == 1200040;
                                        });
        REQUIRE(point != session->contentAreas.front().spawnedActors.end());
        const auto pointId = point->actorId;
        moveToActor(*point);
        REQUIRE(player.StartEvent(pointId, "talkDefault", 2).succeeded);
        CHECK(session->character->regionalGuildleves.front().rewardClaimed);
        REQUIRE(player.UpdateEvent(pointId, 2, { 0x0f }).succeeded);
        REQUIRE(player.UpdateEvent(pointId, 2, { 0x00, 0, 0, 0, 4, 0x0f }).succeeded);
    }
    else
    {
        player.SeedStreamedActor(camp);
        REQUIRE(player.StartEvent(camp, "talkDefault", 2).succeeded);
        REQUIRE(player.UpdateEvent(camp, 2, { 0x00, 0, 0, 0, 6, 0x0f }).succeeded);
        CHECK(session->character->regionalGuildleves.front().state == bahamut::map::CharacterRegionalGuildleve::AttemptState::Failed);
        CHECK(player.CurrentPrivateAreaType() == 0);
        player.TickContentUpdate();
    }
    CHECK(player.CurrentPrivateAreaType() == 0);
    // A completion saves the final reward over the seeded quote. A failure keeps the quote.
    CHECK((session->character->regionalGuildleves.front().rewardGil == kSeededQuoteGil) == !complete);
    if (!complete)
    {
        CHECK(session->character->regionalGuildleves.front().rewardExp == kSeededQuoteExp);
    }
    const auto receipts = bahamut::db::PreparedStmt("SELECT item_id,item_instance_id,quantity,consumed_at FROM chara_quest_guildleve_evidence WHERE character_id=? AND guildleve_id=? ORDER BY stage_index", spec.sessionId, guildleveId);
    REQUIRE(receipts);
    std::size_t count = 0;
    while (receipts->Next())
    {
        REQUIRE(count < sources.size());
        CHECK(receipts->Get<std::uint32_t>("item_id") == sources[count].itemId);
        CHECK(receipts->Get<std::uint64_t>("item_instance_id") != 0);
        CHECK(receipts->Get<std::uint32_t>("quantity") == sources[count].quantity);
        CHECK_FALSE(receipts->IsNull("consumed_at"));
        ++count;
    }
    CHECK(count == (complete ? sources.size() : 1));
}

// TeleportCommand (0xA0F05E9C) owns the main-menu Return and Teleport events.
static constexpr std::uint32_t kTeleportCommandActorId = 0xA0F05E9CU;
// The Bloodshore aetheryte id is also its camp actor class and the warp destination.
static constexpr std::uint32_t kBloodshoreAetheryteId = 1280005U;

static bahamut::map::data::guildleves::Placement LoadBloodshorePlacement(std::uint16_t guildleveId)
{
    std::ifstream input(bahamut::test::CollectGuildlevePlacementPath(guildleveId));
    REQUIRE(input);
    const std::string text((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    return bahamut::map::data::guildleves::Decode(text);
}

static bahamut::test::LoginResult LoginGuildleveFixture(bahamut::test::TestApplication& app, bahamut::test::TestPlayer& player)
{
    if (!app.Runtime().AdmissionBarrierEnabled())
    {
        return player.Login();
    }
    const bahamut::ipc::AdmissionId barrier{ player.SessionId(), 71 };
    const auto                      challenge = app.Runtime().QueryAdmission({ player.SessionId(), barrier });
    REQUIRE(challenge);
    const auto ready = app.Runtime().ConfirmAdmission({ player.SessionId(), barrier, challenge->incarnation, challenge->challenge });
    REQUIRE(ready);
    REQUIRE(ready->ready);
    const bahamut::ipc::AdmissionStatus admissionStatus{ ready->incarnation, ready->grant, 77 };
    const auto                          login = player.Login(admissionStatus);
    REQUIRE(login.succeeded);
    auto* initial = app.Runtime().Sessions().GetSession(player.SessionId());
    REQUIRE(initial);
    bahamut::ipc::SessionEnd end{ player.SessionId() };
    end.worldRegistrationGeneration = 77;
    end.admissionStatus             = initial->admissionStatus;
    REQUIRE(app.Runtime().ProcessSessionEnd(end).error == bahamut::map::MapRuntimeError::None);
    const bahamut::ipc::ZoneRequestId request{ player.SessionId(), 72 };
    REQUIRE(app.Runtime().ProcessSessionBegin({ player.SessionId(), false, 0, 77, {}, request, admissionStatus }).error == bahamut::map::MapRuntimeError::None);
    const auto               current = app.Runtime().Sessions().GetSession(player.SessionId())->admissionStatus;
    bahamut::ipc::WorldError terminal{ player.SessionId(), 0, 0, {}, request };
    terminal.admissionStatus            = current;
    terminal.destinationAdmissionStatus = current;
    static_cast<void>(app.Runtime().Movement().ProcessWorldError(terminal));
    REQUIRE(CompleteZoneIn(app.Runtime(), player.SessionId()));
    return login;
}

// Enters the real camp and content hooks. Returns the master Director.
static std::uint32_t EnterRegionalGuildleve(bahamut::test::TestApplication& app, bahamut::test::TestPlayer& player, std::uint16_t guildleveId, std::uint32_t campId = kBloodshoreAetheryteId, const std::string& campName = "Camp_Bloodshore_Aetheryte", const std::string& placementFolder = "eastern_la_noscea", bahamut::tests::harness::RecruitmentContentFixture* ipc = nullptr, bool beforeStart = false, bool beforeWarp = false)
{
    const auto catalog = bahamut::db::PreparedStmt("SELECT class_type,skill,level,aim_num1,aim_num2,aim_num3,aim_num4 FROM guildleve WHERE id=?", guildleveId);
    REQUIRE(catalog);
    REQUIRE(catalog->Next());
    const auto campRow = bahamut::db::PreparedStmt("SELECT zone_id,position_x AS x,position_y AS y,position_z AS z FROM actor_spawn_locations WHERE actor_class_id=? AND unique_id=?", campId, campName);
    REQUIRE(campRow);
    REQUIRE(campRow->Next());
    // The leve's own placement file must load.
    const auto placement = bahamut::map::data::guildleves::Decode(bahamut::map::data::ReadFile("data/guildleves/" + placementFolder + "/" + std::to_string(guildleveId) + ".yaml"));
    // A faction leve offers no star choice and always starts at one star.
    const bool                fixed      = placement.faction.has_value();
    const bool                fieldcraft = catalog->Get<std::uint32_t>("class_type") == 2;
    bahamut::test::PlayerSpec spec;
    spec.sessionId      = player.SessionId();
    spec.zoneId         = campRow->Get<std::uint32_t>("zone_id");
    spec.position       = { campRow->Get<double>("x"), campRow->Get<double>("y"), campRow->Get<double>("z"), 0 };
    spec.mainSkill      = fieldcraft ? catalog->Get<std::uint8_t>("skill") : 3;
    spec.mainSkillLevel = catalog->Get<std::uint16_t>("level");
    spec.gmLevel        = 3;
    bahamut::test::TestRegionalGuildleveSpec accepted;
    accepted.guildleveId = guildleveId;
    accepted.aimTargets  = { catalog->Get<std::uint8_t>("aim_num1"), catalog->Get<std::uint8_t>("aim_num2"), catalog->Get<std::uint8_t>("aim_num3"), catalog->Get<std::uint8_t>("aim_num4") };
    spec.regionalGuildleves.push_back(accepted);
    auto character                                 = bahamut::test::MakeTestCharacter(spec);
    character.regionalGuildleves.front().rewardGil = kSeededQuoteGil;
    character.regionalGuildleves.front().rewardExp = kSeededQuoteExp;
    app.RegisterCharacter(std::move(character));
    const auto camp = bahamut::test::ProductionScriptActorId(spec.zoneId, campName);
    REQUIRE(camp != 0);
    if (ipc)
    {
        static_cast<void>(ipc->Begin(player.SessionId(), spec.zoneId));
        REQUIRE(player.FinishLogin().succeeded);
    }
    else
    {
        REQUIRE(LoginGuildleveFixture(app, player).succeeded);
        // The run starts in a zone the client has already finished loading.
        const auto* loggedIn = app.Runtime().Sessions().GetSession(player.SessionId());
        REQUIRE(loggedIn);
        if (!loggedIn->zoneInComplete)
        {
            REQUIRE(CompleteZoneIn(app.Runtime(), player.SessionId()));
        }
    }
    player.SeedHomePoint(campId);
    player.SeedStreamedActor(camp);
    REQUIRE(player.StartEvent(camp, "talkDefault", 2).succeeded);
    REQUIRE(player.UpdateEvent(camp, 2, { 0x00, 0xff, 0xff, 0xff, 0xff, 0x0f }).succeeded);
    REQUIRE(player.UpdateEvent(camp, 2, { 0x00, 0, 0, 0, 0, 0x00, 0, 0, static_cast<std::uint8_t>(guildleveId >> 8), static_cast<std::uint8_t>(guildleveId & 0xff), 0x0f }).succeeded);
    REQUIRE(player.UpdateEvent(camp, 2, { 0x00, 0, 0, 0, 0, 0x03, 0x0f }).succeeded);
    if (!fixed)
    {
        REQUIRE(player.UpdateEvent(camp, 2, { 0x00, 0, 0, 0, 3, 0x0f }).succeeded);
    }
    if (beforeStart)
    {
        return 0;
    }
    REQUIRE(player.UpdateEvent(camp, 2, { 0x00, 0, 0, 0, static_cast<std::uint8_t>(fixed ? 1 : 3), 0x0f }).succeeded);
    // The Director class follows the leve's objective.
    std::uint32_t master = 0;
    for (const char* name : { "Guildleve/PrivateGLBattleSweepNormal", "Guildleve/PrivateGLBattleGatherNormal", "Guildleve/PrivateGLBattleOrbNormal", "Guildleve/PrivateGLBattleSurviveNormal", "Guildleve/PrivateGLBattleDetectNormal", "Guildleve/PrivateGLHarvestFindPoint", "Guildleve/PrivateGLBattleRoundNormal", "Guildleve/PrivateGLBattleHuntNormal", "Guildleve/PrivateGLBattleSweepEscort", "Guildleve/PrivateGLBattleSweepEpicInTime" })
    {
        if (master == 0)
        {
            master = player.FindDirector(name);
        }
    }
    REQUIRE(master != 0);
    if (beforeWarp)
    {
        return master;
    }
    const auto resumed = player.AdvanceEventTime(3.0);
    INFO(resumed.errorName);
    REQUIRE(resumed.succeeded);
    REQUIRE(player.CurrentPrivateAreaName().empty());
    REQUIRE(AnswerAreaDirectorKick(player, resumed) != 0);
    return master;
}

static std::uint32_t EnterBloodshoreGuildleve(bahamut::test::TestApplication& app, bahamut::test::TestPlayer& player, std::uint16_t guildleveId)
{
    return EnterRegionalGuildleve(app, player, guildleveId);
}

// Drives the real TeleportCommand through its confirmation: Return home, or Teleport to Bloodshore.
static bahamut::test::EventCallResult ConfirmTeleportCommand(bahamut::test::TestPlayer& player, bool returnHome)
{
    const auto actorId = player.SessionId();
    REQUIRE(player.StartEvent(actorId, "commandContent", 0, kTeleportCommandActorId, LuaNumberTail(returnHome ? 1 : 0)).succeeded);
    if (!returnHome)
    {
        // Region 1 lists Bloodshore in its fifth slot.
        REQUIRE(player.UpdateEvent(actorId, std::nullopt, LuaNumberTail(1)).succeeded);
        REQUIRE(player.UpdateEvent(actorId, std::nullopt, LuaNumberTail(5)).succeeded);
    }
    return player.UpdateEvent(actorId, std::nullopt, LuaNumberTail(1));
}

static bool SendsEndEvent(const bahamut::test::EventCallResult& result)
{
    const auto isEndEvent = [](const bahamut::test::ClientSendView& send)
    {
        return send.opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::EndEvent);
    };
    return std::any_of(result.clientSends.begin(), result.clientSends.end(), isEndEvent) ||
           std::any_of(result.zoneInClientSends.begin(), result.zoneInClientSends.end(), isEndEvent);
}

static std::uint8_t SavedAttemptState(std::uint32_t characterId, std::uint16_t guildleveId)
{
    const auto row = bahamut::db::PreparedStmt("SELECT attempt_state FROM chara_quest_guildleve_regional WHERE character_id=? AND guildleve_id=?", characterId, guildleveId);
    REQUIRE(row);
    REQUIRE(row->Next());
    return row->Get<std::uint8_t>("attempt_state");
}

// The completion EXP the owner's run pays a party member who helped without holding the leve.
static std::uint32_t HelperShareExp(const bahamut::map::MapSession& owner)
{
    using namespace bahamut::map;
    const auto master = std::find_if(owner.directors.begin(), owner.directors.end(), [](const auto& director)
                                     {
                                         return director.isOwned && director.guildleve.has_value();
                                     });
    REQUIRE(master != owner.directors.end());
    const auto  guildleveId = master->guildleve->guildleveId;
    const auto& entries     = bahamut::test::ProductionMapStaticData()->guildleves;
    const auto  entry       = std::find_if(entries.begin(), entries.end(), [guildleveId](const auto& row)
                                           {
                                        return row.guildleveId == guildleveId;
                                           });
    REQUIRE(entry != entries.end());
    const auto journal = std::find_if(owner.character->regionalGuildleves.begin(), owner.character->regionalGuildleves.end(), [guildleveId](const auto& row)
                                      {
                                          return row.guildleveId == guildleveId;
                                      });
    REQUIRE(journal != owner.character->regionalGuildleves.end());
    const auto* row = data::guildleves::FindRewardRow(data::guildleves::LoadRewardTable(), guildleveId);
    return data::guildleves::CompletionReward(*entry, row, static_cast<std::uint8_t>(journal->difficulty + 1), master->guildleve->elapsedSeconds, data::guildleves::RewardShare::Helper, 0).exp;
}

static std::uint32_t SavedReturnTimer(std::uint32_t characterId)
{
    const auto row = bahamut::db::PreparedStmt("SELECT return_timer FROM chara_timers WHERE character_id=?", characterId);
    REQUIRE(row);
    return row->Next() ? row->Get<std::uint32_t>("return_timer") : 0U;
}

static bool SentText(const bahamut::test::EventCallResult& result, std::string_view text)
{
    return std::any_of(result.clientSends.begin(), result.clientSends.end(), [&](const auto& packet)
                       {
                           return std::search(packet.payload.begin(), packet.payload.end(), text.begin(), text.end()) != packet.payload.end();
                       });
}

static std::uint16_t SavedAllowance(std::uint32_t characterId)
{
    const auto row = bahamut::db::PreparedStmt("SELECT allowance FROM chara_guildleve_allowance WHERE character_id=?", characterId);
    REQUIRE(row);
    REQUIRE(row->Next());
    return row->Get<std::uint16_t>("allowance");
}

static std::vector<std::uint32_t> LiveBattleNpcIds(bahamut::test::TestApplication& app, const std::uint32_t sessionId)
{
    std::vector<std::uint32_t> ids;
    for (const auto& actor : LiveHostiles(app, sessionId))
    {
        ids.push_back(actor.battleNpcId);
    }
    std::sort(ids.begin(), ids.end());
    return ids;
}

static void KillBattleNpc(bahamut::test::TestApplication& app, const std::uint32_t sessionId, const std::uint32_t battleNpcId)
{
    const auto live  = LiveHostiles(app, sessionId);
    const auto found = std::find_if(live.begin(), live.end(), [battleNpcId](const auto& actor)
                                    {
                                        return actor.battleNpcId == battleNpcId;
                                    });
    REQUIRE(found != live.end());
    app.DamageMob(found->actorId, sessionId, 65535);
}

static std::uint32_t LiveActorId(bahamut::test::TestApplication& app, const std::uint32_t sessionId, const std::uint32_t battleNpcId)
{
    for (const auto& actor : LiveHostiles(app, sessionId))
    {
        if (actor.battleNpcId == battleNpcId)
        {
            return actor.actorId;
        }
    }
    return 0;
}

// Abandons the running leve at its camp, the way the client's cancel does.
static void AbandonAtCamp(bahamut::test::TestPlayer& player, const std::uint32_t camp)
{
    player.SeedStreamedActor(camp);
    REQUIRE(player.StartEvent(camp, "talkDefault", 2).succeeded);
    REQUIRE(player.UpdateEvent(camp, 2, { 0x00, 0, 0, 0, 6, 0x0f }).succeeded);
}

TEST_CASE("Guildleve kill-for-item parties drop the leve item until the aim is met", "[map][guildleve][lua][database][map-runtime-content]")
{
    using State                                = bahamut::map::CharacterRegionalGuildleve::AttemptState;
    const std::uint16_t            guildleveId = GENERATE(std::uint16_t{ 10863 }, std::uint16_t{ 10864 }, std::uint16_t{ 11643 });
    const bool                     drybone     = guildleveId == 11643;
    const std::uint8_t             items       = guildleveId == 10863 ? std::uint8_t{ 3 } : guildleveId == 10864 ? std::uint8_t{ 5 }
                                                                                                                 : std::uint8_t{ 4 };
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      player(app, 0x100);
    static_cast<void>(EnterRegionalGuildleve(app, player, guildleveId, drybone ? 1280033U : kBloodshoreAetheryteId, drybone ? "Camp_Drybone_Aetheryte" : "Camp_Bloodshore_Aetheryte", drybone ? "eastern_thanalan" : "eastern_la_noscea"));
    const auto* session = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(session);
    // An item save replaces the character snapshot, so each read goes through the session.
    const auto journal = [&]() -> const auto&
    {
        return session->character->regionalGuildleves.front();
    };
    ContentBeat(player);
    std::size_t kills = 0;
    while (journal().state == State::Active)
    {
        const auto live = LiveBattleNpcIds(app, 0x100);
        REQUIRE_FALSE(live.empty());
        KillBattleNpc(app, 0x100, live.front());
        ContentBeat(player);
        ++kills;
    }
    CHECK(journal().state == State::Completed);
    CHECK(journal().aimCurrent[0] == items);
    // The leve items stack to one, so a kill yields at most one.
    CHECK(kills >= std::size_t{ items });
}

static const bahamut::map::MapDirectorState& HeldDirector(const bahamut::map::MapSession& session, const std::uint32_t actorId)
{
    const auto found = std::find_if(session.directors.begin(), session.directors.end(), [actorId](const auto& row)
                                    {
                                        return row.actorId == actorId;
                                    });
    REQUIRE(found != session.directors.end());
    REQUIRE(found->guildleve);
    return *found;
}

TEST_CASE("Escort Guildleve shows the ally row with its HP percent", "[map][guildleve][lua][database][map-runtime-content]")
{
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      player(app, 0x100);
    const auto                     master  = EnterRegionalGuildleve(app, player, 1117, 1280103, "Weepingvale_Aetherytegate", "coerthas_eastern_lowlands");
    const auto*                    session = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(session);
    const auto& director = HeldDirector(*session, master);
    CHECK(director.scriptPath == "Guildleve/PrivateGLBattleSweepEscort");
    CHECK((director.guildleve->uiState == std::array<std::uint8_t, 4>{ 1, 0, 0, 1 }));
    REQUIRE(director.guildleve->npcHp);
    CHECK(*director.guildleve->npcHp == 100);

    ContentBeat(player);
    std::uint32_t allyId = 0;
    for (const auto& actor : session->contentAreas.front().spawnedActors)
    {
        if (actor.battleNpcId == 64117001)
        {
            allyId = actor.actorId;
        }
    }
    REQUIRE(allyId != 0);
    auto& ally = app.Runtime().Mobs().GetOrCreate(allyId);
    ally.SetHp(ally.HpMax() / 2);
    ContentBeat(player);
    const auto damaged = *director.guildleve->npcHp;
    CHECK(damaged >= 49);
    CHECK(damaged <= 51);
    ally.SetHp(ally.HpMax());
    ContentBeat(player);
    CHECK(*director.guildleve->npcHp == 100);
}

TEST_CASE("Stolen tome Guildleve shows only its item row and credits it on the last kill", "[map][guildleve][lua][database][map-runtime-content]")
{
    using State = bahamut::map::CharacterRegionalGuildleve::AttemptState;
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      player(app, 0x100);
    const auto                     master  = EnterRegionalGuildleve(app, player, 1114, 1280012, "Tigerhelm_Aetherytegate");
    const auto*                    session = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(session);
    const auto& director = HeldDirector(*session, master);
    const auto& journal  = session->character->regionalGuildleves.front();
    CHECK(director.scriptPath == "Guildleve/PrivateGLBattleSweepEpicInTime");
    CHECK((director.guildleve->uiState == std::array<std::uint8_t, 4>{ 0, 0, 0, 1 }));

    ContentBeat(player);
    for (const std::uint32_t id : { 64114000U, 64114001U, 64114002U, 64114003U, 64114004U })
    {
        KillBattleNpc(app, 0x100, id);
    }
    CHECK(journal.aimCurrent[3] == 0);
    ContentBeat(player);
    KillBattleNpc(app, 0x100, 64114005);
    CHECK((journal.aimCurrent == std::array<std::uint8_t, 4>{ 5, 1, 0, 1 }));
    CHECK(director.guildleve->uiState[3] == 2);
    ContentBeat(player);
    CHECK(journal.state == State::Completed);
}

TEST_CASE("Staged Guildleve shows its next wave only after the shown wave falls", "[map][guildleve][lua][database][map-runtime-content]")
{
    using State = bahamut::map::CharacterRegionalGuildleve::AttemptState;
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      player(app, 0x100);
    static_cast<void>(EnterRegionalGuildleve(app, player, 10822, 1280002, "Camp_Beardedrock_Aetheryte", "lower_la_noscea"));
    const auto* session = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(session);
    const auto&                      journal = session->character->regionalGuildleves.front();
    const std::vector<std::uint32_t> firstWave{ 60822000, 60822001 };
    const std::vector<std::uint32_t> lastOfFirstWave{ 60822001 };
    const std::vector<std::uint32_t> secondWave{ 60822002, 60822003, 60822004 };
    ContentBeat(player);
    CHECK(LiveBattleNpcIds(app, 0x100) == firstWave);

    SECTION("each wave falls in order and the last one completes the run")
    {
        KillBattleNpc(app, 0x100, 60822000);
        CHECK(journal.aimCurrent[0] == 1);
        ContentBeat(player);
        CHECK(LiveBattleNpcIds(app, 0x100) == lastOfFirstWave);
        KillBattleNpc(app, 0x100, 60822001);
        CHECK(journal.aimCurrent[0] == 2);
        CHECK(journal.state == State::Active);
        ContentBeat(player);
        CHECK(LiveBattleNpcIds(app, 0x100) == secondWave);
        CHECK(journal.state == State::Active);
        for (const auto id : secondWave)
        {
            KillBattleNpc(app, 0x100, id);
        }
        CHECK(journal.aimCurrent[0] == 5);
        ContentBeat(player);
        CHECK(journal.state == State::Completed);
    }

    SECTION("an abandoned run never shows its later waves")
    {
        KillBattleNpc(app, 0x100, 60822000);
        KillBattleNpc(app, 0x100, 60822001);
        AbandonAtCamp(player, bahamut::test::ProductionScriptActorId(128, "Camp_Beardedrock_Aetheryte"));
        CHECK(journal.state == State::Failed);
        ContentBeat(player);
        ContentBeat(player);
        CHECK(journal.state == State::Failed);
        CHECK(LiveHostiles(app, 0x100).empty());
    }
}

// True when one sent packet names the work property.
template <typename Packets>
bool SendsProperty(const Packets& packets, const std::string_view name)
{
    const std::uint32_t               property = bahamut::hash::MurmurHash2(std::string(name));
    const std::array<std::uint8_t, 4> bytes{ static_cast<std::uint8_t>(property), static_cast<std::uint8_t>(property >> 8), static_cast<std::uint8_t>(property >> 16), static_cast<std::uint8_t>(property >> 24) };
    return std::any_of(packets.begin(), packets.end(), [&](const auto& packet)
                       {
                           return std::search(packet.payload.begin(), packet.payload.end(), bytes.begin(), bytes.end()) != packet.payload.end();
                       });
}

TEST_CASE("Detect and Survive Guildleves show their kill rows", "[map][guildleve][lua][database][map-runtime-content]")
{
    const bool                     survive = GENERATE(false, true);
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      player(app, 0x100);
    static_cast<void>(survive ? EnterRegionalGuildleve(app, player, 10927, 1280006, "Camp_Ironlake_Aetheryte", "upper_la_noscea")
                              : EnterRegionalGuildleve(app, player, 11426, 1280020, "Cassiopeia_Aetherytegate", "cassiopeia_hollow"));
    const auto* session = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(session);
    const auto held = std::find_if(session->directors.begin(), session->directors.end(), [](const auto& row)
                                   {
                                       return row.isOwned && row.guildleve.has_value();
                                   });
    REQUIRE(held != session->directors.end());
    CHECK(held->scriptPath == (survive ? "Guildleve/PrivateGLBattleSurviveNormal" : "Guildleve/PrivateGLBattleDetectNormal"));
    CHECK(held->guildleve->uiState[0] == 1);

    if (!survive)
    {
        return;
    }
    // Row five reads the full time, stopped, before the owner reaches the circle.
    static_cast<void>(player.DrainPendingSessionSends());
    ContentBeat(player);
    ContentBeat(player);
    const auto* current = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(current);
    const auto defense = std::find_if(current->directors.begin(), current->directors.end(), [](const auto& row)
                                      {
                                          return row.isOwned && row.guildleve.has_value();
                                      });
    REQUIRE(defense != current->directors.end());
    REQUIRE(defense->guildleve->defenseClock);
    CHECK(defense->guildleve->defenseClock->seconds == 400);
    CHECK(defense->guildleve->defenseClock->stopped);
    CHECK(defense->guildleve->defenseClock->startOffset < 60);

    // A zone-in carries the held clock again.
    REQUIRE(app.Runtime().ProcessSessionEnd(bahamut::ipc::SessionEnd{ 0x100, MakeDestination(0) }).Succeeded());
    const auto relog = player.Login();
    REQUIRE(relog.succeeded);
    CHECK(SendsProperty(relog.zoneInClientSends, "work.surviveTime"));
    CHECK(SendsProperty(relog.zoneInClientSends, "work.surviveStartTime"));
}

TEST_CASE("Round Guildleves send their fifth row counters", "[map][guildleve][lua][database][map-runtime-content]")
{
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      player(app, 0x100);
    static_cast<void>(EnterRegionalGuildleve(app, player, 11707, 1280039, "Halatali_Aetherytegate", "eastern_thanalan"));
    ContentBeat(player);
    ContentBeat(player);
    const auto* session = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(session);
    const auto held = std::find_if(session->directors.begin(), session->directors.end(), [](const auto& row)
                                   {
                                       return row.isOwned && row.guildleve.has_value();
                                   });
    REQUIRE(held != session->directors.end());
    CHECK(held->scriptPath == "Guildleve/PrivateGLBattleRoundNormal");
    CHECK_FALSE(held->guildleve->detectNumber);
    REQUIRE(held->guildleve->roundCount);
    CHECK(held->guildleve->roundCount->passed == 0);
    CHECK(held->guildleve->roundCount->total == 4);

    // A zone-in carries the held counter again.
    REQUIRE(app.Runtime().ProcessSessionEnd(bahamut::ipc::SessionEnd{ 0x100, MakeDestination(0) }).Succeeded());
    const auto relog = player.Login();
    REQUIRE(relog.succeeded);
    CHECK(SendsProperty(relog.zoneInClientSends, "work.roundNumberMax"));
}

// The hunts whose rosters took Bahamut-authored spawn rows.
TEST_CASE("Calibrated Guildleve rosters spawn in full and complete from their camps", "[map][guildleve][lua][database][map-runtime-content]")
{
    using State = bahamut::map::CharacterRegionalGuildleve::AttemptState;
    constexpr std::array<std::pair<std::uint16_t, std::uint16_t>, 15> ranges{ { { 10849, 10855 }, { 10910, 10915 }, { 10930, 10935 }, { 10941, 10943 }, { 10945, 10948 }, { 10961, 10963 }, { 10965, 10968 }, { 10981, 10988 }, { 11001, 11003 }, { 11005, 11008 }, { 11021, 11028 }, { 11041, 11048 }, { 11441, 11455 }, { 11730, 11735 }, { 12510, 12515 } } };
    std::uint32_t                                                     runs = 0;
    for (const auto& [first, last] : ranges)
    {
        for (std::uint16_t guildleveId = first; guildleveId <= last; ++guildleveId)
        {
            INFO(guildleveId);
            const auto& leves = bahamut::test::ProductionMapStaticData()->guildleves;
            const auto  entry = std::find_if(leves.begin(), leves.end(), [&](const auto& row)
                                             {
                                                return row.guildleveId == guildleveId;
                                             });
            if (entry != leves.end() && entry->placement && entry->placement->heldBack)
            {
                continue;
            }
            const auto camp = bahamut::db::PreparedStmt("SELECT spawn.actor_class_id,spawn.unique_id,spawn.zone_id,leve.aim_num1,leve.aim_num2,leve.aim_num3,leve.aim_num4 FROM guildleve leve JOIN actor_spawn_locations spawn ON spawn.actor_class_id=leve.aetheryte WHERE leve.id=?", guildleveId);
            REQUIRE(camp);
            REQUIRE(camp->Next());
            const std::array<std::uint8_t, 4> targets{ camp->Get<std::uint8_t>("aim_num1"), camp->Get<std::uint8_t>("aim_num2"), camp->Get<std::uint8_t>("aim_num3"), camp->Get<std::uint8_t>("aim_num4") };
            const std::uint32_t               zoneId = camp->Get<std::uint32_t>("zone_id");
            const std::string                 folder = zoneId == 128   ? "lower_la_noscea"
                                                       : zoneId == 129 ? "western_la_noscea"
                                                       : zoneId == 130 ? "eastern_la_noscea"
                                                       : zoneId == 131 ? "mistbeard_cove"
                                                       : zoneId == 135 ? "upper_la_noscea"
                                                       : zoneId == 151 ? "east_shroud"
                                                                       : "southern_thanalan";
            bahamut::test::TestApplication    app{ bahamut::test::ProductionMapStaticData() };
            bahamut::test::TestPlayer         player(app, 0x100);
            static_cast<void>(EnterRegionalGuildleve(app, player, guildleveId, camp->Get<std::uint32_t>("actor_class_id"), camp->Get<std::string>("unique_id"), folder));
            const auto* session = app.Runtime().Sessions().GetSession(0x100);
            REQUIRE(session);
            ContentBeat(player);
            const std::size_t roster = std::accumulate(targets.begin(), targets.end(), std::size_t{ 0 });
            CHECK(LiveBattleNpcIds(app, 0x100).size() == roster);
            DriveDirectedClear(app, player, 0x100, targets);
            ContentBeat(player);
            CHECK(session->character->regionalGuildleves.front().state == State::Completed);
            ++runs;
        }
    }
    CHECK(runs == 19);
}

TEST_CASE("Guildleve enemies aggro by sight under the normal level rule", "[map][guildleve][lua][database][map-runtime-content]")
{
    // Jellyfish pools list Sound, which would ignore a player who stands still.
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      player(app, 0x100);
    static_cast<void>(EnterRegionalGuildleve(app, player, 10849, 1280007, "Cedarwood_Aetherytegate", "lower_la_noscea"));
    ContentBeat(player);
    auto&      runtime = app.Runtime();
    auto*      session = runtime.Sessions().GetSession(0x100);
    const auto actorId = LiveActorId(app, 0x100, 60849000);
    REQUIRE(session);
    REQUIRE(actorId != 0);
    const auto* mob = runtime.Mobs().Get(actorId);
    REQUIRE(mob);
    const auto level = session->character->parameters.mainSkillLevel;
    // Puts the player alone on the enemy, the given yalms along its facing, negative behind it.
    const auto stand = [&](bahamut::map::MapSession& who, const double ahead)
    {
        who.character->position = mob->position;
        who.character->position.x += ahead * std::sin(mob->position.rotation);
        who.character->position.z += ahead * std::cos(mob->position.rotation);
    };
    const auto aggroed = [&](const std::uint64_t nowMillis)
    {
        static_cast<void>(runtime.TickMobAt(actorId, nowMillis));
        return runtime.Mobs().Get(actorId)->enmity.TopTarget().has_value();
    };
    // Each refusal is followed by the same enemy taking the player once the rule is lifted.
    const auto takesPlayer = [&](const std::uint64_t nowMillis)
    {
        session->character->parameters.mainSkillLevel = level;
        session->character->statusEffects.clear();
        stand(*session, 3.0);
        return aggroed(nowMillis);
    };
    stand(*session, 3.0);

    SECTION("a much higher enemy takes a player in its sight")
    {
        session->character->parameters.mainSkillLevel = 1;
        CHECK(aggroed(1000));
    }
    SECTION("not from behind")
    {
        stand(*session, -3.0);
        CHECK_FALSE(aggroed(1000));
        CHECK(takesPlayer(2000));
    }
    SECTION("not out of range")
    {
        stand(*session, mob->detectionRangeYalms + 2.0);
        CHECK_FALSE(aggroed(1000));
        CHECK(takesPlayer(2000));
    }
    SECTION("not a player more than ten levels above it")
    {
        session->character->parameters.mainSkillLevel = static_cast<std::uint8_t>(mob->level + 11);
        CHECK_FALSE(aggroed(1000));
        CHECK(takesPlayer(2000));
    }
    SECTION("not a player under Stealth")
    {
        REQUIRE(mob->level <= 50);
        session->character->statusEffects.push_back({ static_cast<std::uint32_t>(bahamut::StatusEffect::StealthIv), 0U, 0U, 0U, 0U, 0U });
        CHECK_FALSE(aggroed(1000));
        CHECK(takesPlayer(2000));
    }
    SECTION("not a player outside the run")
    {
        bahamut::test::PlayerSpec spec;
        spec.sessionId      = 0x101;
        spec.zoneId         = session->zoneId;
        spec.position       = { 0, 0, 0, 0 };
        spec.mainSkill      = 3;
        spec.mainSkillLevel = level;
        bahamut::test::TestPlayer outsider(app, spec.sessionId);
        app.RegisterCharacter(bahamut::test::MakeTestCharacter(spec));
        REQUIRE(LoginGuildleveFixture(app, outsider).succeeded);
        REQUIRE(CompleteZoneIn(runtime, spec.sessionId));
        session = runtime.Sessions().GetSession(0x100);
        stand(*runtime.Sessions().GetSession(spec.sessionId), 3.0);
        session->character->position.x += 200.0;
        CHECK_FALSE(aggroed(1000));
        CHECK(takesPlayer(2000));
    }
}

TEST_CASE("Guildleve enemies leash and reset as field monsters do and allies do not", "[map][guildleve][lua][database][map-runtime-content]")
{
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      player(app, 0x100);
    static_cast<void>(EnterRegionalGuildleve(app, player, 10849, 1280007, "Cedarwood_Aetherytegate", "lower_la_noscea"));
    ContentBeat(player);
    auto&      runtime = app.Runtime();
    auto*      session = runtime.Sessions().GetSession(0x100);
    const auto actorId = LiveActorId(app, 0x100, 60849000);
    const auto allyId  = LiveActorId(app, 0x100, 60849001);
    REQUIRE(session);
    REQUIRE(actorId != 0);
    REQUIRE(allyId != 0);
    auto& mob = runtime.Mobs().GetOrCreate(actorId);

    std::uint64_t now  = 1000;
    const auto    tick = [&](const std::uint32_t id)
    {
        now += 1000;
        static_cast<void>(runtime.TickMobAt(id, now));
        return runtime.Mobs().Get(id)->currentAIState;
    };
    // The fight stands the given yalms from the enemy's post.
    const auto drag = [&](const double yalms)
    {
        mob.position = mob.homePosition;
        mob.position.x += yalms;
        session->character->position = mob.position;
        session->character->position.x += 1.0;
    };
    const auto engage = [&]
    {
        session->character->position = mob.position;
        session->character->position.x += 3.0 * std::sin(mob.position.rotation);
        session->character->position.z += 3.0 * std::cos(mob.position.rotation);
        for (int beat = 0; beat < 3 && mob.currentAIState != bahamut::map::MobAIState::Engaged; ++beat)
        {
            static_cast<void>(tick(actorId));
        }
        REQUIRE(mob.currentAIState == bahamut::map::MobAIState::Engaged);
    };
    engage();

    SECTION("past the leash it walks home and recovers")
    {
        drag(40.0);
        CHECK(tick(actorId) == bahamut::map::MobAIState::Engaged);
        mob.hp = 1;
        drag(60.0);
        CHECK(tick(actorId) == bahamut::map::MobAIState::Returning);
        CHECK(mob.enmity.Size() == 0U);
        session->character->position.x += 200.0;
        for (int beat = 0; beat < 30 && tick(actorId) != bahamut::map::MobAIState::Idle; ++beat)
        {
        }
        CHECK(mob.currentAIState == bahamut::map::MobAIState::Idle);
        CHECK(mob.hp == mob.hpMax);
        CHECK(mob.position.x == Catch::Approx(mob.homePosition.x).margin(1.0));
    }
    SECTION("a fight that ends off its post sends it home")
    {
        drag(20.0);
        mob.enmity.Reset();
        session->character->position.x += 200.0;
        CHECK(tick(actorId) == bahamut::map::MobAIState::Returning);
    }
    SECTION("a target's fall sends it home")
    {
        drag(20.0);
        session->playerState = bahamut::map::PlayerLifeState::KO;
        CHECK(tick(actorId) == bahamut::map::MobAIState::Returning);
    }
    SECTION("an ally keeps its fight at any distance")
    {
        // The roster member takes a leve ally's standing.
        auto& ally      = runtime.Mobs().GetOrCreate(allyId);
        ally.isHostile  = false;
        ally.allegiance = bahamut::map::kPlayerTargetingAllegiance;
        ally.enmity.AddEnmity(actorId, 30.0);
        static_cast<void>(tick(allyId));
        static_cast<void>(tick(allyId));
        REQUIRE(ally.currentAIState == bahamut::map::MobAIState::Engaged);
        ally.position = ally.homePosition;
        ally.position.x += 60.0;
        mob.position = ally.position;
        mob.position.x += 1.0;
        CHECK(tick(allyId) == bahamut::map::MobAIState::Engaged);
        CHECK(ally.enmity.Size() == 1U);
    }
}

TEST_CASE("Runner Guildleve releases its stage when the runner flees or falls first", "[map][guildleve][lua][database][map-runtime-content]")
{
    using State = bahamut::map::CharacterRegionalGuildleve::AttemptState;
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      player(app, 0x100);
    static_cast<void>(EnterRegionalGuildleve(app, player, 10865));
    const auto* session = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(session);
    const auto&                      journal = session->character->regionalGuildleves.front();
    const std::vector<std::uint32_t> firstWave{ 60865000, 60865001 };
    const std::vector<std::uint32_t> runnerOnly{ 60865001 };
    const std::vector<std::uint32_t> lastOfFirstWave{ 60865000 };
    const std::vector<std::uint32_t> secondWave{ 60865002, 60865003 };
    const std::vector<std::uint32_t> thirdWave{ 60865006, 60865007 };
    ContentBeat(player);
    CHECK(LiveBattleNpcIds(app, 0x100) == firstWave);

    SECTION("the runner flees along its path, then the next wave and the runner fight")
    {
        KillBattleNpc(app, 0x100, 60865000);
        // Aims accumulate: one first-aim kill credits every aim.
        const std::array<std::uint8_t, 4> oneKill{ 1, 1, 1, 0 };
        CHECK(journal.aimCurrent == oneKill);
        int  beats    = 0;
        bool released = false;
        while (beats < 14 && !released)
        {
            ContentBeat(player);
            ++beats;
            const auto live = LiveBattleNpcIds(app, 0x100);
            released        = std::find(live.begin(), live.end(), 60865002U) != live.end();
            if (!released)
            {
                // While it runs the runner is the only live enemy and the next wave stays hidden.
                CHECK(live == runnerOnly);
            }
        }
        CHECK(released);
        CHECK(beats >= 2);
        const auto releasedIds = LiveBattleNpcIds(app, 0x100);
        CHECK(std::find(releasedIds.begin(), releasedIds.end(), 60865001U) != releasedIds.end());
        const auto runnerId = LiveActorId(app, 0x100, 60865001);
        REQUIRE(runnerId != 0);
        const auto position = app.GetMobPosition(runnerId);
        REQUIRE(position);
        // The route ends at its last point.
        CHECK(position->x == Catch::Approx(940.416).margin(3.0));
        CHECK(position->z == Catch::Approx(-1127.501).margin(3.0));
        {
            // Its post moved with it, and the script's engage holds past the leash.
            auto& runtime = app.Runtime();
            auto& runner  = runtime.Mobs().GetOrCreate(runnerId);
            CHECK(runner.homePosition.x == Catch::Approx(940.416).margin(3.0));
            CHECK(runner.homePosition.z == Catch::Approx(-1127.501).margin(3.0));
            auto* owner = runtime.Sessions().GetSession(0x100);
            runner.position.x += 60.0;
            owner->character->position = runner.position;
            owner->character->position.x += 1.0;
            for (std::uint64_t now = 100000; now <= 102000; now += 1000)
            {
                static_cast<void>(runtime.TickMobAt(runnerId, now));
                CHECK(runner.currentAIState != bahamut::map::MobAIState::Returning);
            }
            CHECK(runner.currentAIState == bahamut::map::MobAIState::Engaged);
        }
        for (const auto id : { 60865001U, 60865002U, 60865003U })
        {
            KillBattleNpc(app, 0x100, id);
        }
        const std::array<std::uint8_t, 4> secondStageDone{ 2, 4, 4, 0 };
        CHECK(journal.aimCurrent == secondStageDone);
        ContentBeat(player);
        CHECK(LiveBattleNpcIds(app, 0x100) == thirdWave);
        for (const auto id : thirdWave)
        {
            KillBattleNpc(app, 0x100, id);
        }
        ContentBeat(player);
        CHECK(journal.state == State::Completed);
    }

    SECTION("a runner that falls before it flees still releases the next wave")
    {
        KillBattleNpc(app, 0x100, 60865001);
        ContentBeat(player);
        CHECK(LiveBattleNpcIds(app, 0x100) == lastOfFirstWave);
        KillBattleNpc(app, 0x100, 60865000);
        ContentBeat(player);
        CHECK(LiveBattleNpcIds(app, 0x100) == secondWave);
        CHECK(journal.state == State::Active);
    }
}

TEST_CASE("Reveal Guildleve counts only the real enemies that replace its decoys", "[map][guildleve][lua][database][map-runtime-content]")
{
    using State = bahamut::map::CharacterRegionalGuildleve::AttemptState;
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      player(app, 0x100);
    static_cast<void>(EnterRegionalGuildleve(app, player, 10866));
    const auto* session = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(session);
    const auto&                journal = session->character->regionalGuildleves.front();
    std::vector<std::uint32_t> decoys;
    for (std::uint32_t id = 60866013; id <= 60866022; ++id)
    {
        decoys.push_back(id);
    }
    const std::vector<std::uint32_t> realIds{ 60866000, 60866001, 60866002, 60866003, 60866007, 60866008, 60866009, 60866010, 60866011, 60866012 };
    ContentBeat(player);
    CHECK(LiveBattleNpcIds(app, 0x100) == decoys);

    // Decoy kills credit nothing, however many fall.
    for (const auto id : decoys)
    {
        KillBattleNpc(app, 0x100, id);
    }
    const std::array<std::uint8_t, 4> none{};
    CHECK(journal.aimCurrent == none);
    CHECK(journal.state == State::Active);
    ContentBeat(player);
    // Two of the five pairs hide a real pair of enemies. The others reveal nothing.
    const auto shown = LiveBattleNpcIds(app, 0x100);
    CHECK(shown.size() == 4);
    for (const auto id : shown)
    {
        CHECK(std::find(realIds.begin(), realIds.end(), id) != realIds.end());
    }
    for (const auto id : shown)
    {
        KillBattleNpc(app, 0x100, id);
    }
    CHECK(journal.aimCurrent[0] == 4);
    ContentBeat(player);
    CHECK(journal.state == State::Completed);
}

TEST_CASE("The Necrologos hunt completes from its search points and released pairs", "[map][guildleve][lua][database][map-runtime-content]")
{
    using State                                = bahamut::map::CharacterRegionalGuildleve::AttemptState;
    constexpr std::uint16_t        guildleveId = 12487;
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      player(app, 0x100);
    const auto                     master  = EnterRegionalGuildleve(app, player, guildleveId, 1280067, "Humblehearth_Aetherytegate", "central_shroud");
    auto*                          session = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(session);
    const auto& journal = session->character->regionalGuildleves.front();
    // The accept stored no page-book count, so the start takes it from the definition.
    CHECK((journal.aimTargets == std::array<std::uint8_t, 4>{ 3, 3, 0, 2 }));
    const auto held = std::find_if(session->directors.begin(), session->directors.end(), [master](const auto& row)
                                   {
                                       return row.actorId == master;
                                   });
    REQUIRE(held != session->directors.end());
    CHECK(held->scriptPath == "Guildleve/PrivateGLBattleOrbNormal");
    CHECK((held->guildleve->uiState == std::array<std::uint8_t, 4>{ 1, 1, 0, 1 }));

    const auto searchPoints = [&]()
    {
        std::vector<bahamut::map::MapContentActorState> points;
        for (const auto& actor : session->contentAreas.front().spawnedActors)
        {
            if (actor.actorClassId == 1200036)
            {
                points.push_back(actor);
            }
        }
        return points;
    };
    ContentBeat(player);
    REQUIRE(searchPoints().size() == 6);
    const auto shown = searchPoints().front();
    CHECK(shown.classPath == "/chara/npc/object/GuildleveSearchPoint");
    REQUIRE(shown.eventConditions);
    REQUIRE(shown.eventConditions->pushWithCircleEventConditions.size() == 2);
    for (const auto& circle : shown.eventConditions->pushWithCircleEventConditions)
    {
        CHECK(circle.radius == 2.0F);
        REQUIRE(circle.height.has_value());
        CHECK(*circle.height == 30.0F);
    }

    // A miss calls its pair, which must fall before the point opens again.
    for (int round = 0; round < 200 && journal.state == State::Active; ++round)
    {
        for (const auto& point : searchPoints())
        {
            const auto move = BuildPositionUpdatePacket(0x100, static_cast<float>(point.position.x), static_cast<float>(point.position.y), static_cast<float>(point.position.z), 0.0F, 2);
            REQUIRE(move);
            REQUIRE(ProcessClientPacket(app.Runtime(), *move).Succeeded());
            player.SeedStreamedActor(point.actorId);
            REQUIRE(player.StartEvent(point.actorId, "talkDefault", 2).succeeded);
            break;
        }
        ContentBeat(player);
        for (const auto id : LiveBattleNpcIds(app, 0x100))
        {
            KillBattleNpc(app, 0x100, id);
        }
        ContentBeat(player);
    }
    CHECK((journal.aimCurrent == std::array<std::uint8_t, 4>{ 3, 3, 0, 2 }));
    CHECK(journal.state == State::Completed);
    CHECK(held->guildleve->uiState[3] == 2);
}

TEST_CASE("Hunt Guildleve credits one item per kill when its roster only just covers the aim", "[map][guildleve][lua][database][map-runtime-content]")
{
    using State = bahamut::map::CharacterRegionalGuildleve::AttemptState;
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      player(app, 0x100);
    static_cast<void>(EnterRegionalGuildleve(app, player, 10823, 1280002, "Camp_Beardedrock_Aetheryte", "lower_la_noscea"));
    const auto* session = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(session);
    const auto&                      journal = session->character->regionalGuildleves.front();
    const std::vector<std::uint32_t> roster{ 60823000, 60823001, 60823002 };
    ContentBeat(player);
    CHECK(LiveBattleNpcIds(app, 0x100) == roster);
    // The drop chance is 70 percent, but three mobs for three items leave no room for a miss.
    std::uint8_t expected = 0;
    for (const auto id : roster)
    {
        KillBattleNpc(app, 0x100, id);
        ++expected;
        CHECK(journal.aimCurrent[0] == expected);
    }
    ContentBeat(player);
    CHECK(journal.state == State::Completed);
    const auto receipts = bahamut::db::PreparedStmt("SELECT COUNT(*) AS count FROM chara_quest_guildleve_item_acquisition WHERE character_id=? AND guildleve_id=? AND attempt_count=?", 0x100U, std::uint16_t{ 10823 }, std::uint16_t{ 1 });
    REQUIRE(receipts);
    REQUIRE(receipts->Next());
    CHECK(receipts->Get<std::uint32_t>("count") == 3);
}

TEST_CASE("Hunt Guildleve credits one item per kill when its item does not stack", "[map][guildleve][lua][database][map-runtime-content]")
{
    using State = bahamut::map::CharacterRegionalGuildleve::AttemptState;
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      player(app, 0x100);
    static_cast<void>(EnterRegionalGuildleve(app, player, 10824, 1280002, "Camp_Beardedrock_Aetheryte", "lower_la_noscea"));
    const auto* session = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(session);
    const auto& journal = session->character->regionalGuildleves.front();
    ContentBeat(player);
    const auto roster = LiveBattleNpcIds(app, 0x100);
    REQUIRE(roster.size() == 20);
    // A nonstackable item grants one instance per kill, so the aim of twenty takes the whole
    // roster.
    std::uint32_t expected = 0;
    for (const auto id : roster)
    {
        KillBattleNpc(app, 0x100, id);
        ++expected;
        CHECK(journal.aimCurrent[0] == expected);
    }
    ContentBeat(player);
    CHECK(journal.state == State::Completed);
}

TEST_CASE("Hunt Guildleve kills roll their species' content drops for the owner beside the counted items", "[map][guildleve][loot][lua][database][map-runtime-content]")
{
    using State = bahamut::map::CharacterRegionalGuildleve::AttemptState;
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    auto&                          runtime = app.Runtime();
    // A material row for the Plague Rat class, set before the roster spawns.
    const auto drops = std::make_shared<const bahamut::map::data::mobs::LootDefinition>(
        bahamut::map::data::mobs::LootDefinition{ { { 10007005U, 1U, 100.0 } } });
    runtime.SetContentMobDrops({ { 2204001U, drops } });
    std::uint32_t draws = 0U;
    // Every roll misses, so the counted items are the only grants.
    runtime.SetNormalLootDraw([&draws]
                              {
                                  ++draws;
                                  return 100.0;
                              });
    bahamut::test::TestPlayer player(app, 0x100);
    static_cast<void>(EnterRegionalGuildleve(app, player, 10823, 1280002, "Camp_Beardedrock_Aetheryte", "lower_la_noscea"));
    const auto* session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session);
    // World's confirmation of the solo party lets the owner's kills capture stock loot.
    REQUIRE(runtime.Social().ProcessPartySync({ 0x100, 0x8000000000000100ULL, 0x100, { 0x100 } }).Succeeded());
    const auto&                      journal = session->character->regionalGuildleves.front();
    const std::vector<std::uint32_t> roster{ 60823000, 60823001, 60823002 };
    ContentBeat(player);
    REQUIRE(LiveBattleNpcIds(app, 0x100) == roster);
    std::uint32_t expected = 0;
    for (const auto id : roster)
    {
        const auto* mob = runtime.Mobs().Get(LiveActorId(app, 0x100, id));
        REQUIRE(mob);
        CHECK(mob->loot == drops);
        KillBattleNpc(app, 0x100, id);
        ++expected;
        CHECK(draws == expected);
        CHECK(journal.aimCurrent[0] == expected);
    }
    ContentBeat(player);
    CHECK(journal.state == State::Completed);
    const auto receipts = bahamut::db::PreparedStmt("SELECT COUNT(*) AS count FROM chara_quest_guildleve_item_acquisition WHERE character_id=? AND guildleve_id=? AND attempt_count=?", 0x100U, std::uint16_t{ 10823 }, std::uint16_t{ 1 });
    REQUIRE(receipts);
    REQUIRE(receipts->Next());
    CHECK(receipts->Get<std::uint32_t>("count") == 3);
}

TEST_CASE("Hunt Guildleve kill by an allied NPC drops its species' loot to the owner", "[map][guildleve][loot][lua][database][map-runtime-content]")
{
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    auto&                          runtime = app.Runtime();
    const auto                     drops   = std::make_shared<const bahamut::map::data::mobs::LootDefinition>(
        bahamut::map::data::mobs::LootDefinition{ { { 10007005U, 1U, 100.0 } } });
    runtime.SetContentMobDrops({ { 2204001U, drops } });
    std::uint32_t draws = 0U;
    // Every roll hits.
    runtime.SetNormalLootDraw([&draws]
                              {
                                  ++draws;
                                  return 0.0;
                              });
    bahamut::test::TestPlayer player(app, 0x100);
    static_cast<void>(EnterRegionalGuildleve(app, player, 10823, 1280002, "Camp_Beardedrock_Aetheryte", "lower_la_noscea"));
    const auto* session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session);
    REQUIRE(runtime.Social().ProcessPartySync({ 0x100, 0x8000000000000100ULL, 0x100, { 0x100 } }).Succeeded());
    ContentBeat(player);
    const auto target = LiveActorId(app, 0x100, 60823000);
    const auto ally   = LiveActorId(app, 0x100, 60823001);
    REQUIRE(target != 0);
    REQUIRE(ally != 0);
    // A second run spawn turned to the players' side stands in for the leve's allied NPC.
    runtime.Mobs().GetOrCreate(ally).allegiance = bahamut::map::kPlayerTargetingAllegiance;
    const auto quantity                         = [session](std::uint32_t itemId)
    {
        std::uint64_t total = 0;
        for (const auto& package : session->character->itemPackages)
        {
            for (const auto& item : package.items)
            {
                total += item.itemId == itemId ? item.quantity : 0U;
            }
        }
        return total;
    };
    const auto before = quantity(10007005U);
    REQUIRE(runtime.DamageMob(target, ally, 65535).Succeeded());
    CHECK(draws == 1U);
    CHECK(quantity(10007005U) == before + 1U);
}

TEST_CASE("Guildleve crystal rolls ignore a high-level party member outside the run", "[map][guildleve][loot][lua][database][map-runtime-content]")
{
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    auto&                          runtime  = app.Runtime();
    const auto                     crystals = std::make_shared<const bahamut::map::data::mobs::LootDefinition>(
        bahamut::map::data::mobs::LootDefinition{ { { 1000004U, 1U, 100.0 } } });
    runtime.SetContentMobDrops({ { 2204001U, crystals } });
    std::uint32_t draws = 0U;
    runtime.SetNormalLootDraw([&draws]
                              {
                                  ++draws;
                                  return 0.0;
                              });
    bahamut::test::TestPlayer player(app, 0x100);
    bahamut::test::TestPlayer outsider(app, 0x101);
    static_cast<void>(EnterRegionalGuildleve(app, player, 10823, 1280002, "Camp_Beardedrock_Aetheryte", "lower_la_noscea"));
    auto* owner = runtime.Sessions().GetSession(0x100);
    REQUIRE(owner);
    const std::uint64_t groupId = 0x8000000000000100ULL;
    // A level-50 party member who never joined the run.
    bahamut::test::PlayerSpec spec;
    spec.sessionId      = outsider.SessionId();
    spec.zoneId         = owner->zoneId;
    spec.position       = owner->character->position;
    spec.mainSkill      = 3;
    spec.mainSkillLevel = 50;
    app.RegisterCharacter(bahamut::test::MakeTestCharacter(spec));
    REQUIRE(LoginGuildleveFixture(app, outsider).succeeded);
    if (!runtime.Sessions().GetSession(outsider.SessionId())->zoneInComplete)
    {
        REQUIRE(CompleteZoneIn(runtime, outsider.SessionId()));
    }
    REQUIRE(runtime.Social().ProcessPartySync({ 0x100, groupId, 0x100, { 0x100, outsider.SessionId() } }).Succeeded());
    ContentBeat(player);
    auto* other = runtime.Sessions().GetSession(outsider.SessionId());
    REQUIRE(other);
    REQUIRE_FALSE(other->contentParticipation);
    const auto target = LiveActorId(app, 0x100, 60823000);
    REQUIRE(target != 0);
    auto& mob = runtime.Mobs().GetOrCreate(target);
    REQUIRE(mob.loot == crystals);
    REQUIRE_FALSE(mob.noExperience);
    // The mob at the owner's level, with both players inside its reward range.
    mob.level                  = static_cast<std::uint16_t>(owner->character->classLevels.GetLevelForClassId(owner->character->parameters.mainSkill).value_or(1U));
    owner->character->position = mob.position;
    other->character->position = mob.position;
    KillBattleNpc(app, 0x100, 60823000);
    // The outsider's level would leave the owner more than ten below the highest and skip the roll.
    CHECK(draws == 1U);
}

// The GM verbs run the camp's own Director flow without the camp: accept charges one allowance,
// start runs the Director and its client notice, and reset abandons the run and gives that one back.
TEST_CASE("Guildleve GM accept and start and reset reach their Apply and restore the allowance", "[map][guildleve][lua][database][gm][map-runtime-content]")
{
    using State                                = bahamut::map::CharacterRegionalGuildleve::AttemptState;
    constexpr std::uint16_t        guildleveId = 10861;
    constexpr const char*          sweep       = "Guildleve/PrivateGLBattleSweepNormal";
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      player(app, 0x100);
    const auto                     catalog = bahamut::db::PreparedStmt("SELECT level FROM guildleve WHERE id=?", guildleveId);
    REQUIRE(catalog);
    REQUIRE(catalog->Next());
    const auto campRow = bahamut::db::PreparedStmt("SELECT position_x AS x,position_y AS y,position_z AS z FROM actor_spawn_locations WHERE actor_class_id=? AND unique_id=?", kBloodshoreAetheryteId, "Camp_Bloodshore_Aetheryte");
    REQUIRE(campRow);
    REQUIRE(campRow->Next());
    const double              x = campRow->Get<double>("x"), y = campRow->Get<double>("y"), z = campRow->Get<double>("z");
    bahamut::test::PlayerSpec spec;
    spec.sessionId = 0x100;
    // Western La Noscea, not the Guildleve's marker zone.
    spec.zoneId         = 129;
    spec.position       = { x, y, z, 0 };
    spec.mainSkill      = 3;
    spec.mainSkillLevel = catalog->Get<std::uint16_t>("level");
    spec.gmLevel        = 4;
    app.RegisterCharacter(bahamut::test::MakeTestCharacter(spec));
    REQUIRE(LoginGuildleveFixture(app, player).succeeded);
    const auto boundary = bahamut::map::AdvanceGuildleveBoundary(static_cast<std::int64_t>(std::time(nullptr)), 0, bahamut::map::ActiveMapSettings().guildleveResetUtcOffsetSeconds);
    REQUIRE(boundary);
    REQUIRE(bahamut::db::PreparedStmt("INSERT INTO chara_guildleve_allowance (character_id, allowance, last_boundary_utc) VALUES (?, ?, ?) ON DUPLICATE KEY UPDATE allowance = VALUES(allowance), last_boundary_utc = VALUES(last_boundary_utc)", std::uint32_t{ 0x100 }, std::uint16_t{ 5 }, boundary->lastBoundaryUtc));
    const auto session = [&]()
    {
        auto* found = app.Runtime().Sessions().GetSession(0x100);
        REQUIRE(found);
        return found;
    };
    const auto gil = [&]
    {
        std::uint64_t total = 0;
        for (const auto& package : session()->character->itemPackages)
        {
            for (const auto& item : package.items)
            {
                total += item.itemId == 1000001 ? item.quantity : 0U;
            }
        }
        return total;
    };
    const auto experience = session()->character->classExperience;
    const auto gilBefore  = gil();
    const auto rewardRows = [&]
    {
        const auto row = bahamut::db::PreparedStmt("SELECT COUNT(*) AS n FROM chara_quest_guildleve_regional WHERE character_id=? AND reward_claimed=1", std::uint32_t{ 0x100 });
        REQUIRE(row);
        REQUIRE(row->Next());
        return row->Get<std::uint32_t>("n");
    };

    const auto first = player.SendChat("!guildleve accept 10861");
    REQUIRE(first.succeeded);
    CHECK(SentText(first, "Accepted Guildleve 10861, attempt 1. Allowance now 4."));
    REQUIRE(session()->character->regionalGuildleves.size() == 1);
    CHECK(session()->character->regionalGuildleves.front().state == State::Accepted);
    CHECK(SavedAttemptState(0x100, guildleveId) == 0U);
    CHECK(SavedAllowance(0x100) == 4);

    // The marker zone gate holds for a GM: nothing starts from Western La Noscea.
    static_cast<void>(player.SendChat("!guildleve start 10861 2"));
    CHECK(player.FindDirector(sweep) == 0);
    CHECK(session()->character->regionalGuildleves.front().state == State::Accepted);

    REQUIRE(player.GotoZone(130, x, y, z));
    if (!session()->zoneInComplete)
    {
        REQUIRE(CompleteZoneIn(app.Runtime(), 0x100));
    }
    const auto started = player.SendChat("!guildleve start 10861 2");
    REQUIRE(started.succeeded);
    CHECK(SentText(started, "Requested Guildleve 10861 start at difficulty 2."));
    const auto master = player.FindDirector(sweep);
    REQUIRE(master != 0);
    const auto resumed = player.AdvanceEventTime(3.0);
    REQUIRE(resumed.succeeded);
    REQUIRE(AnswerAreaDirectorKick(player, resumed) != 0);
    CHECK(session()->character->regionalGuildleves.front().state == State::Active);
    CHECK(SavedAttemptState(0x100, guildleveId) == 1U);
    CHECK(SavedAllowance(0x100) == 4);
    CHECK(session()->contentAreas.size() == 1);

    const auto reset = player.SendChat("!guildleve reset 10861");
    REQUIRE(reset.succeeded);
    CHECK(SentText(reset, "Abandoned attempt 1 of Guildleve 10861. Restored 1 allowance; now 5."));
    player.TickContentUpdate();
    CHECK(session()->character->regionalGuildleves.front().state == State::Failed);
    CHECK(SavedAttemptState(0x100, guildleveId) == 3U);
    CHECK(SavedAllowance(0x100) == 5);
    CHECK(player.FindDirector(sweep) == 0);
    CHECK((session()->contentAreas.empty() || session()->contentAreas.front().isFinished));
    CHECK(session()->currentContentGroupId == 0);
    CHECK(gil() == gilBefore);
    CHECK(std::memcmp(&experience, &session()->character->classExperience, sizeof experience) == 0);
    CHECK(rewardRows() == 0);

    // The next accept is a Retry that charges one again.
    const auto retry = player.SendChat("!guildleve accept 10861");
    REQUIRE(retry.succeeded);
    CHECK(SentText(retry, "Accepted Guildleve 10861, attempt 2. Allowance now 4."));
    CHECK(session()->character->regionalGuildleves.front().state == State::Accepted);
    CHECK(SavedAllowance(0x100) == 4);

    // An accepted attempt that has not started has no abandon path, so reset changes nothing.
    const auto refused = player.SendChat("!guildleve reset 10861");
    CHECK(SentText(refused, "Guildleve 10861 has no running attempt here; nothing changed."));
    CHECK(session()->character->regionalGuildleves.front().state == State::Accepted);
    CHECK(SavedAttemptState(0x100, guildleveId) == 0U);
    CHECK(SavedAllowance(0x100) == 4);
}

TEST_CASE("Guildleve GM refuses to accept or start a held back leve", "[map][guildleve][lua][database][gm][map-runtime-content]")
{
    using State = bahamut::map::CharacterRegionalGuildleve::AttemptState;
    // 11661 is marked held back for this run only. 11662 sits in the same pack and is not.
    constexpr std::uint16_t        kHeld = 11661, kOpen = 11662;
    bahamut::test::TestApplication app{ bahamut::test::MapStaticDataWithHeldBackGuildleve(kHeld) };
    bahamut::test::TestPlayer      player(app, 0x100);
    const auto                     campRow = bahamut::db::PreparedStmt("SELECT position_x AS x,position_y AS y,position_z AS z FROM actor_spawn_locations WHERE actor_class_id=? AND unique_id=?", kBloodshoreAetheryteId, "Camp_Bloodshore_Aetheryte");
    REQUIRE(campRow);
    REQUIRE(campRow->Next());
    bahamut::test::PlayerSpec spec;
    spec.sessionId      = 0x100;
    spec.zoneId         = 129;
    spec.position       = { campRow->Get<double>("x"), campRow->Get<double>("y"), campRow->Get<double>("z"), 0 };
    spec.mainSkill      = 3;
    spec.mainSkillLevel = 50;
    spec.gmLevel        = 4;
    app.RegisterCharacter(bahamut::test::MakeTestCharacter(spec));
    REQUIRE(LoginGuildleveFixture(app, player).succeeded);
    const auto boundary = bahamut::map::AdvanceGuildleveBoundary(static_cast<std::int64_t>(std::time(nullptr)), 0, bahamut::map::ActiveMapSettings().guildleveResetUtcOffsetSeconds);
    REQUIRE(boundary);
    REQUIRE(bahamut::db::PreparedStmt("INSERT INTO chara_guildleve_allowance (character_id, allowance, last_boundary_utc) VALUES (?, ?, ?) ON DUPLICATE KEY UPDATE allowance = VALUES(allowance), last_boundary_utc = VALUES(last_boundary_utc)", std::uint32_t{ 0x100 }, std::uint16_t{ 5 }, boundary->lastBoundaryUtc));
    auto* session = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(session);

    const auto held = player.SendChat("!guildleve accept " + std::to_string(kHeld));
    REQUIRE(held.succeeded);
    CHECK(SentText(held, "Guildleve 11661 is held back and cannot be accepted."));
    CHECK(session->character->regionalGuildleves.empty());
    CHECK(SavedAllowance(0x100) == 5);

    const auto start = player.SendChat("!guildleve start " + std::to_string(kHeld) + " 1");
    REQUIRE(start.succeeded);
    CHECK(SentText(start, "Guildleve 11661 is held back and cannot be started."));
    CHECK(session->character->regionalGuildleves.empty());

    const auto open = player.SendChat("!guildleve accept " + std::to_string(kOpen));
    REQUIRE(open.succeeded);
    CHECK(SentText(open, "Accepted Guildleve 11662, attempt 1. Allowance now 4."));
    REQUIRE(session->character->regionalGuildleves.size() == 1);
    CHECK(session->character->regionalGuildleves.front().state == State::Accepted);
}

TEST_CASE("Guildleve GM world manager calls record no action outside a GM command", "[map][guildleve][lua][map-runtime-content]")
{
    bahamut::tests::harness::ProcessTempDirectory scriptsDirectory("map_runtime_tests_content", "GmGuildleveOutsideGmCommand");
    const auto&                                   scriptsRoot = scriptsDirectory.Path();
    std::filesystem::create_directories(scriptsRoot / "globals");
    {
        std::ofstream playerScript(scriptsRoot / "globals" / "player.lua");
        playerScript << "function onLogin(player, target)\n"
                        "    getWorldManager():gmAcceptGuildleve(10861)\n"
                        "    getWorldManager():gmRestoreGuildleveAllowance(10861)\n"
                        "end\n";
        REQUIRE(playerScript.good());
    }
    PrimedMapRuntime                primed(MakeCharacter());
    bahamut::lua::LuaHost           host(scriptsRoot);
    bahamut::map::LuaHostMapRuntime runtime(
        host,
        std::vector<bahamut::map::MapLuaStaticActorEntry>{},
        std::vector<bahamut::map::MapLuaStaticActorEntry>{});
    auto* session = primed.runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    const auto status = runtime.CallPlayerHook(bahamut::map::MapLuaHookKind::OnLogin, *session, 23001, "sea0Field01");
    REQUIRE(status.Succeeded());
    CHECK(status.runtimeActions.empty());
}

TEST_CASE("Return or Teleport out of a running Guildleve area abandons the attempt first", "[map][guildleve][lua][database][travel][map-runtime-content]")
{
    const bool                     returnHome  = GENERATE(true, false);
    const std::uint16_t            guildleveId = GENERATE(std::uint16_t{ 10863 }, std::uint16_t{ 10861 });
    bahamut::test::TestApplication app{ bahamut::test::MapStaticDataWithCollectGuildleves() };
    bahamut::test::TestPlayer      player(app, 0x100);
    const auto                     master  = EnterBloodshoreGuildleve(app, player, guildleveId);
    auto*                          session = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(session);
    REQUIRE(session->contentAreas.size() == 1);
    REQUIRE(session->currentContentGroupId != 0);
    REQUIRE(session->character->regionalGuildleves.front().state == bahamut::map::CharacterRegionalGuildleve::AttemptState::Active);
    const auto animaBefore = session->character->anima;
    const auto cost        = bahamut::map::GetAetheryteTravelCost(*session->character, kBloodshoreAetheryteId);

    const auto warped = ConfirmTeleportCommand(player, returnHome);
    INFO(warped.errorName);
    REQUIRE(warped.succeeded);
    CHECK(SendsEndEvent(warped));
    session = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(session);
    CHECK(player.CurrentPrivateAreaType() == 0);
    CHECK(session->character->currentZoneId == 130U);
    CHECK(session->currentEventOwner == 0U);
    CHECK(session->character->regionalGuildleves.front().state == bahamut::map::CharacterRegionalGuildleve::AttemptState::Failed);
    CHECK(SavedAttemptState(0x100, guildleveId) == 3U);
    // The leave erases a finished area at once; an ownerLeft area would remain.
    CHECK(session->contentAreas.empty());
    CHECK(session->contentGroups.empty());
    CHECK(session->currentContentGroupId == 0);
    CHECK(player.FindDirector(guildleveId == 10863 ? "Guildleve/PrivateGLBattleGatherNormal" : "Guildleve/PrivateGLBattleSweepNormal") == 0);
    CHECK(std::none_of(session->directors.begin(), session->directors.end(), [master](const auto& director)
                       {
                           return director.actorId == master;
                       }));
    const auto timer = session->character->timers.GetValue(bahamut::map::CharacterTimerSlot::ReturnTimer);
    if (returnHome)
    {
        CHECK(timer != 0U);
        CHECK(SavedReturnTimer(0x100) == timer);
        CHECK(session->character->anima == animaBefore);
    }
    else
    {
        CHECK(timer == 0U);
        REQUIRE(cost != 0U);
        CHECK(session->character->anima == animaBefore - cost);
        const auto anima = bahamut::db::PreparedStmt("SELECT anima FROM chara WHERE id=?", 0x100U);
        REQUIRE(anima);
        REQUIRE(anima->Next());
        CHECK(anima->Get<std::uint8_t>("anima") == session->character->anima);
    }
    const auto recasts = [](const std::vector<bahamut::test::ClientSendView>& sends)
    {
        std::vector<std::uint32_t> values;
        for (const auto& send : sends)
        {
            if (send.opcode == 0x0193 && send.payload.size() >= 8 && send.payload[0] == 0x12)
            {
                values.push_back(ReadUInt32At(send.payload, 0x04));
            }
        }
        return values;
    };
    CHECK(recasts(warped.clientSends) == (returnHome ? std::vector<std::uint32_t>{ 900U } : std::vector<std::uint32_t>{}));
    const auto arrived = player.CompleteZoneIn();
    REQUIRE(arrived.succeeded);
    auto resent = recasts(arrived.clientSends);
    for (const auto& send : app.Runtime().DrainPendingSessionSends(0x100))
    {
        if (send.GameOpcode() == std::uint16_t{ 0x0193 } && send.payload.size() >= 8 && send.payload[0] == 0x12)
        {
            resent.push_back(ReadUInt32At(send.payload, 0x04));
        }
    }
    if (returnHome)
    {
        REQUIRE(resent.size() == 1);
        CHECK(resent.front() > 0U);
        CHECK(resent.front() <= 900U);
    }
    else
    {
        CHECK(resent.empty());
    }
}

namespace
{

// Refuses the Failed regional journal save while armed, as a lost query would.
class RefuseFailedRegionalSave final : public bahamut::db::Database
{
public:
    RefuseFailedRegionalSave()
    : real_(&bahamut::db::GetDatabase())
    {
    }

    std::unique_ptr<bahamut::db::ResultSet> Execute(const std::string& query, const std::vector<bahamut::db::BoundValue>& parameters) override
    {
        if (armed && query == std::string(bahamut::map::kSaveCharacterRegionalGuildleveSql) && parameters.size() == 20)
        {
            if (const auto* state = std::get_if<std::uint8_t>(&parameters[2]); state && *state == 3)
            {
                ++refusals;
                return nullptr;
            }
        }
        return real_->Execute(query, parameters);
    }

    std::string GetVersion() override
    {
        return real_->GetVersion();
    }

    std::string GetDriverVersion() override
    {
        return real_->GetDriverVersion();
    }

    bool        armed    = true;
    std::size_t refusals = 0;

private:
    bahamut::db::Database* real_;
};

class RefuseSharedGatherSave final : public bahamut::db::Database
{
public:
    RefuseSharedGatherSave()
    : real_(&bahamut::db::GetDatabase())
    {
    }

    std::unique_ptr<bahamut::db::ResultSet> Execute(const std::string& query, const std::vector<bahamut::db::BoundValue>& parameters) override
    {
        if (query == std::string(bahamut::map::kSaveCharacterRegionalGuildleveSql) && parameters.size() == 20)
        {
            const auto* character = std::get_if<std::uint32_t>(&parameters[18]);
            const auto* state     = std::get_if<std::uint8_t>(&parameters[2]);
            if (character && *character == 0x100)
            {
                ++ownerSaveAttempts;
                if (refuseOwnerSaves)
                {
                    ++refusals;
                    return nullptr;
                }
            }
            if (character && state && *state == 2 && (*character == 0x100 || *character == 0x101))
            {
                auto result = real_->Execute(query, parameters);
                if (result && result->RowsAffected() != 0)
                {
                    ++completionSaves[*character - 0x100];
                }
                return result;
            }
            if (character && *character == 0x100 && state && *state == 1)
            {
                if (armed)
                {
                    ++refusals;
                    return nullptr;
                }
                auto result = real_->Execute(query, parameters);
                if (blockAfterFirstSave && result)
                {
                    armed               = true;
                    blockAfterFirstSave = false;
                }
                return result;
            }
        }
        return real_->Execute(query, parameters);
    }

    std::string GetVersion() override
    {
        return real_->GetVersion();
    }

    std::string GetDriverVersion() override
    {
        return real_->GetDriverVersion();
    }

    bool                       armed               = false;
    bool                       blockAfterFirstSave = true;
    bool                       refuseOwnerSaves    = false;
    std::size_t                refusals            = 0;
    std::size_t                ownerSaveAttempts   = 0;
    std::array<std::size_t, 2> completionSaves{};

private:
    bahamut::db::Database* real_;
};

class CountCharacterRowLocks final : public bahamut::db::Database
{
public:
    CountCharacterRowLocks()
    : real_(&bahamut::db::GetDatabase())
    {
    }

    std::unique_ptr<bahamut::db::ResultSet> Execute(const std::string& query, const std::vector<bahamut::db::BoundValue>& parameters) override
    {
        if (query == std::string(bahamut::map::kLockCharacterRowSql))
        {
            ++locks;
        }
        return real_->Execute(query, parameters);
    }

    std::string GetVersion() override
    {
        return real_->GetVersion();
    }

    std::string GetDriverVersion() override
    {
        return real_->GetDriverVersion();
    }

    std::size_t locks = 0;

private:
    bahamut::db::Database* real_;
};

class HoldOwnerGatherReceipt final : public bahamut::db::Database
{
public:
    HoldOwnerGatherReceipt()
    : real_(&bahamut::db::GetDatabase())
    {
    }

    std::unique_ptr<bahamut::db::ResultSet> Execute(const std::string& query, const std::vector<bahamut::db::BoundValue>& parameters) override
    {
        const auto* character = parameters.empty() ? nullptr : std::get_if<std::uint32_t>(&parameters.front());
        if (hold && lostReply && query == std::string(bahamut::map::kReadGuildleveGatherActionsSql) && character && *character == 0x100)
        {
            ++refusals;
            return nullptr;
        }
        auto result = real_->Execute(query, parameters);
        if (query == "START TRANSACTION" || query == "ROLLBACK")
        {
            receiptWritten_ = false;
        }
        if (query == std::string(bahamut::map::kInsertGuildleveGatherActionSql) && character && *character == 0x100 && result && result->RowsAffected() == 1)
        {
            receiptWritten_ = true;
        }
        if (query == "COMMIT")
        {
            const bool lose = !lostReply && receiptWritten_ && result;
            receiptWritten_ = false;
            if (lose)
            {
                lostReply = true;
                bahamut::db::detail::SetLastErrorNumber(2013);
                return nullptr;
            }
        }
        return result;
    }

    std::string GetVersion() override
    {
        return real_->GetVersion();
    }

    std::string GetDriverVersion() override
    {
        return real_->GetDriverVersion();
    }

    bool        hold      = true;
    bool        lostReply = false;
    std::size_t refusals  = 0;

private:
    bahamut::db::Database* real_;
    bool                   receiptWritten_ = false;
};

} // namespace

TEST_CASE("A Guildleve Return whose abandonment save fails stays in the area", "[map][guildleve][lua][database][travel][map-runtime-content]")
{
    bahamut::test::TestApplication app{ bahamut::test::MapStaticDataWithCollectGuildleves() };
    bahamut::test::TestPlayer      player(app, 0x100);
    const auto                     master  = EnterBloodshoreGuildleve(app, player, 10863);
    auto*                          session = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(session);
    const auto animaBefore = session->character->anima;
    {
        RefuseFailedRegionalSave                    database;
        bahamut::db::testing::ScopedDatabaseInstall install(&database);
        const auto                                  refused = ConfirmTeleportCommand(player, true);
        CHECK_FALSE(refused.succeeded);
        CHECK(database.refusals != 0);
        CHECK(SendsEndEvent(refused));
    }
    session = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(session);
    CHECK(player.CurrentPrivateAreaType() == 0);
    REQUIRE(session->contentAreas.size() == 1);
    CHECK_FALSE(session->contentAreas.front().isFinished);
    CHECK_FALSE(session->contentAreas.front().ownerLeft);
    CHECK(session->currentContentGroupId != 0);
    CHECK(player.FindDirector("Guildleve/PrivateGLBattleGatherNormal") == master);
    CHECK(session->character->regionalGuildleves.front().state == bahamut::map::CharacterRegionalGuildleve::AttemptState::Active);
    CHECK(SavedAttemptState(0x100, 10863) == 1U);
    CHECK(session->character->timers.GetValue(bahamut::map::CharacterTimerSlot::ReturnTimer) == 0U);
    CHECK(SavedReturnTimer(0x100) == 0U);
    CHECK(session->character->anima == animaBefore);

    const auto retried = ConfirmTeleportCommand(player, true);
    INFO(retried.errorName);
    REQUIRE(retried.succeeded);
    session = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(session);
    CHECK(player.CurrentPrivateAreaType() == 0);
    CHECK(session->contentAreas.empty());
    CHECK(session->character->regionalGuildleves.front().state == bahamut::map::CharacterRegionalGuildleve::AttemptState::Failed);
    CHECK(SavedAttemptState(0x100, 10863) == 3U);
    CHECK(player.FindDirector("Guildleve/PrivateGLBattleGatherNormal") == 0);
    CHECK(SavedReturnTimer(0x100) != 0U);
}

TEST_CASE("A Guildleve Return keeps a saved completion", "[map][guildleve][lua][database][travel][map-runtime-content]")
{
    bahamut::test::TestApplication app{ bahamut::test::MapStaticDataWithCollectGuildleves() };
    bahamut::test::TestPlayer      player(app, 0x100);
    static_cast<void>(EnterBloodshoreGuildleve(app, player, 10863));
    auto* session = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(session);
    const auto placement = LoadBloodshorePlacement(10863);
    REQUIRE(placement.interactionSources);
    for (const auto& source : *placement.interactionSources)
    {
        const auto& actors = session->contentAreas.front().spawnedActors;
        const auto  actor  = std::find_if(actors.begin(), actors.end(), [&source](const auto& row)
                                          {
                                            return row.uniqueId == source.uniqueId;
                                          });
        REQUIRE(actor != actors.end());
        const auto actorId  = actor->actorId;
        const auto position = actor->position;
        const auto move     = BuildPositionUpdatePacket(0x100, static_cast<float>(position.x), static_cast<float>(position.y), static_cast<float>(position.z), static_cast<float>(position.rotation), 2);
        REQUIRE(move);
        REQUIRE(ProcessClientPacket(app.Runtime(), *move).Succeeded());
        REQUIRE(player.StartEvent(actorId, "talkDefault", 2).succeeded);
    }
    REQUIRE(session->character->regionalGuildleves.front().state == bahamut::map::CharacterRegionalGuildleve::AttemptState::Completed);
    player.TickContentUpdate();
    REQUIRE(session->contentAreas.size() == 1);
    REQUIRE_FALSE(session->contentAreas.front().isFinished);

    const auto warped = ConfirmTeleportCommand(player, true);
    INFO(warped.errorName);
    REQUIRE(warped.succeeded);
    session = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(session);
    CHECK(player.CurrentPrivateAreaType() == 0);
    CHECK(session->contentAreas.empty());
    CHECK(session->character->regionalGuildleves.front().state == bahamut::map::CharacterRegionalGuildleve::AttemptState::Completed);
    CHECK_FALSE(session->character->regionalGuildleves.front().rewardClaimed);
    CHECK(SavedAttemptState(0x100, 10863) == 2U);
    CHECK(player.FindDirector("Guildleve/PrivateGLBattleGatherNormal") == 0);
}

// The 33921 reward EXP rows addressed to one character.
template <typename Packets>
std::size_t GuildleveExpRows(const Packets& packets, const std::uint32_t characterId)
{
    return static_cast<std::size_t>(std::count_if(packets.begin(), packets.end(), [characterId](const auto& packet)
                                                  {
                                                      return packet.opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::CommandResultX01) &&
                                                             ReadUInt16At(packet.payload, bahamut::protocol::map::kCommandResultX01TextIdOffset) == 33921 &&
                                                             ReadUInt32At(packet.payload, bahamut::protocol::map::kCommandResultX01TargetIdOffset) == characterId;
                                                  }));
}

bool SavedExpPaid(const std::uint32_t characterId, const std::uint16_t guildleveId)
{
    const auto row = bahamut::db::PreparedStmt("SELECT exp_paid FROM chara_quest_guildleve_regional WHERE character_id=? AND guildleve_id=?", characterId, guildleveId);
    REQUIRE(row);
    REQUIRE(row->Next());
    return row->Get<bool>("exp_paid");
}

namespace
{

// Fails one completion save: either its row update, or the reply to its commit after the server applied it.
class FailCompletionSave final : public bahamut::db::Database
{
public:
    explicit FailCompletionSave(const bool loseReply)
    : real_(&bahamut::db::GetDatabase())
    , loseReply_(loseReply)
    {
    }

    std::unique_ptr<bahamut::db::ResultSet> Execute(const std::string& query, const std::vector<bahamut::db::BoundValue>& parameters) override
    {
        if (query == std::string(bahamut::map::kSaveCharacterRegionalGuildleveSql) && armed_)
        {
            if (const auto* state = std::get_if<std::uint8_t>(&parameters[2]); state && *state == 2)
            {
                if (!loseReply_)
                {
                    armed_ = false;
                    fired  = true;
                    return nullptr;
                }
                completing_ = true;
            }
        }
        auto result = real_->Execute(query, parameters);
        if (query == "COMMIT" && completing_ && armed_)
        {
            armed_ = false;
            fired  = true;
            bahamut::db::detail::SetLastErrorNumber(2013);
            return nullptr;
        }
        return result;
    }

    std::string GetVersion() override
    {
        return real_->GetVersion();
    }

    std::string GetDriverVersion() override
    {
        return real_->GetDriverVersion();
    }

    bool fired = false;

private:
    bahamut::db::Database* real_;
    bool                   loseReply_;
    bool                   armed_      = true;
    bool                   completing_ = false;
};

} // namespace

TEST_CASE("A completed regional leve pays class EXP once, at completion", "[map][guildleve][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    enum class Case
    {
        Plain,
        GateClosed,
        StaleCache,
        FailedSave,
        LostReply,
        UnsavedRest,
        Relog,
        LevelUp
    };
    const auto which = GENERATE(Case::Plain, Case::GateClosed, Case::StaleCache, Case::FailedSave, Case::LostReply, Case::UnsavedRest, Case::Relog, Case::LevelUp);
    INFO("case=" << static_cast<int>(which));
    bahamut::test::TestApplication app{ bahamut::test::MapStaticDataWithCollectGuildleves() };
    bahamut::test::TestPlayer      player(app, 0x100);
    static_cast<void>(EnterBloodshoreGuildleve(app, player, 10863));
    auto* session = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(session);
    const auto moveTo = [&](const MapContentActorState& actor)
    {
        const auto move = BuildPositionUpdatePacket(0x100, static_cast<float>(actor.position.x), static_cast<float>(actor.position.y), static_cast<float>(actor.position.z), static_cast<float>(actor.position.rotation), 2);
        REQUIRE(move);
        REQUIRE(ProcessClientPacket(app.Runtime(), *move).Succeeded());
    };
    const auto classId  = session->character->parameters.mainSkill;
    const auto savedExp = [&](const bahamut::ClassId id)
    {
        const auto loaded = LoadCharacterCore(0x100);
        REQUIRE(loaded.Succeeded());
        return loaded.character->classExperience.GetExperienceForClassId(id).value_or(0);
    };
    const auto before      = savedExp(classId);
    const auto levelBefore = session->character->classLevels.GetLevelForClassId(classId).value_or(1);
    const auto savedLevel  = [&]()
    {
        const auto loaded = LoadCharacterCore(0x100);
        REQUIRE(loaded.Succeeded());
        return loaded.character->classLevels.GetLevelForClassId(classId).value_or(1);
    };
    const auto gilOf = [](const CharacterCore& character)
    {
        const auto*   currency = FindCharacterItemPackage(character, kCharacterItemPackageCurrencyCrystals);
        std::uint32_t total    = 0;
        for (const auto& item : currency ? currency->items : decltype(currency->items){})
        {
            total += item.itemId == 1000001 ? item.quantity : 0U;
        }
        return total;
    };
    const auto other       = static_cast<bahamut::ClassId>(bahamut::ClassIdValue<std::uint8_t>(classId) == 3 ? 2 : 3);
    const auto otherBefore = savedExp(other);
    const auto placement   = LoadBloodshorePlacement(10863);
    REQUIRE(placement.interactionSources);
    const auto&                                                sources = *placement.interactionSources;
    std::vector<bahamut::test::ClientSendView>                 sends;
    FailCompletionSave                                         database{ which == Case::LostReply };
    std::optional<bahamut::db::testing::ScopedDatabaseInstall> install;
    for (std::size_t index = 0; index < sources.size(); ++index)
    {
        const auto& actors = session->contentAreas.front().spawnedActors;
        const auto  actor  = std::find_if(actors.begin(), actors.end(), [&](const auto& row)
                                          {
                                            return row.uniqueId == sources[index].uniqueId;
                                          });
        REQUIRE(actor != actors.end());
        const auto actorId = actor->actorId;
        moveTo(*actor);
        static_cast<void>(player.DrainPendingSessionSends());
        const bool last = index + 1 == sources.size();
        if (last)
        {
            if (which == Case::GateClosed)
            {
                session->tonicMedicineRaisePending = true;
            }
            if (which == Case::StaleCache)
            {
                REQUIRE(session->character->classExperience.SetExperienceForClassId(classId, before + 7));
            }
            if (which == Case::UnsavedRest)
            {
                // Rested EXP accrued in an inn and not yet saved.
                session->character->restBonus = 10;
            }
            if (which == Case::LevelUp)
            {
                // Any award crosses this level and none crosses the next.
                auto growth = bahamut::tests::harness::MakeTestLevelGrowth();

                growth.entries.at(static_cast<std::size_t>(levelBefore - 1)).expToNext = 1;
                growth.entries.at(static_cast<std::size_t>(levelBefore)).expToNext     = 1000000;
                app.Runtime().SetLevelGrowth(growth);
            }
            if (which == Case::FailedSave || which == Case::LostReply)
            {
                install.emplace(&database);
            }
        }
        const auto talk = player.StartEvent(actorId, "talkDefault", 2);
        if (last)
        {
            sends = talk.clientSends;
        }
        else
        {
            REQUIRE(talk.succeeded);
        }
    }
    session = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(session);
    if (which == Case::FailedSave || which == Case::LostReply)
    {
        REQUIRE(database.fired);
        CHECK(savedExp(classId) == (which == Case::LostReply ? before + session->character->regionalGuildleves.front().rewardExp : before));
        // The retry pays the class that was active at the first attempt.
        session->character->parameters.mainSkill = other;
        const auto director                      = std::find_if(session->directors.begin(), session->directors.end(), [](const auto& row)
                                                                {
                                               return row.guildleve && row.guildleve->pendingTerminalJournal;
                                                                });
        REQUIRE(director != session->directors.end());
        director->guildleve->terminalRetryAtMillis = 0;
    }
    player.TickContentUpdate();
    player.TickEventCoroutines(1000);
    const auto pending = player.DrainPendingSessionSends().clientSends;
    sends.insert(sends.end(), pending.begin(), pending.end());
    session = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(session);
    session->character->parameters.mainSkill = classId;
    session->tonicMedicineRaisePending       = false;
    const auto journal                       = session->character->regionalGuildleves.front();
    REQUIRE(journal.state == CharacterRegionalGuildleve::AttemptState::Completed);
    REQUIRE(journal.rewardExp != 0);
    const bool paid = which != Case::GateClosed;
    CHECK(journal.expPaid == paid);
    CHECK(SavedExpPaid(0x100, 10863) == paid);
    const auto completedExp = savedExp(classId);
    if (which == Case::LevelUp)
    {
        CHECK(savedLevel() == levelBefore + 1);
        CHECK(session->character->classLevels.GetLevelForClassId(classId).value_or(1) == levelBefore + 1);
        CHECK(GuildleveExpRows(sends, 0x100) == 1);
    }
    else
    {
        CHECK(completedExp == before + (paid ? journal.rewardExp : 0U));
    }
    CHECK(savedExp(other) == otherBefore);
    CHECK(session->character->classExperience.GetExperienceForClassId(classId).value_or(0) == savedExp(classId));
    if (which == Case::UnsavedRest)
    {
        CHECK(session->character->restBonus == 10);
        const auto rested = LoadCharacterCore(0x100);
        REQUIRE(rested.Succeeded());
        CHECK(rested.character->restBonus == 10);
    }
    if (which == Case::Plain)
    {
        const auto notice = std::find_if(sends.begin(), sends.end(), [](const auto& packet)
                                         {
                                             const auto view = bahamut::test::ReadGameMessage(packet);
                                             return view && view->textId == 50023;
                                         });
        REQUIRE(notice != sends.end());
        CHECK(GuildleveExpRows(sends, 0x100) == 1);
        CHECK(GuildleveExpRows(std::vector<bahamut::test::ClientSendView>(notice, sends.end()), 0x100) == 1);
    }

    const auto& spawned = session->contentAreas.front().spawnedActors;
    const auto  point   = std::find_if(spawned.begin(), spawned.end(), [](const auto& actor)
                                       {
                                        return actor.actorClassId == 1200040;
                                       });
    REQUIRE(point != spawned.end());
    const auto pointId = point->actorId;
    moveTo(*point);
    if (which == Case::Relog)
    {
        // The claim works from what the database holds.
        const auto loaded = LoadCharacterCore(0x100);
        REQUIRE(loaded.Succeeded());
        session->character->regionalGuildleves  = loaded.character->regionalGuildleves;
        session->character->classExperience     = loaded.character->classExperience;
        session->character->classLevels         = loaded.character->classLevels;
        session->character->itemPackages        = loaded.character->itemPackages;
        session->character->restBonus           = loaded.character->restBonus;
        session->character->restBonusCheckpoint = loaded.character->restBonusCheckpoint;
        CHECK(session->character->regionalGuildleves.front().expPaid);
    }
    const auto gilBefore = gilOf(*session->character);
    const auto claim     = player.StartEvent(pointId, "talkDefault", 2);
    REQUIRE(claim.succeeded);
    session = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(session);
    CHECK(session->character->regionalGuildleves.front().rewardClaimed);
    CHECK(savedExp(classId) == (paid ? completedExp : before + journal.rewardExp));
    CHECK(gilOf(*session->character) == gilBefore + journal.rewardGil);
    if (which == Case::LevelUp)
    {
        CHECK(savedLevel() == levelBefore + 1);
    }
    CHECK(GuildleveExpRows(claim.clientSends, 0x100) == (paid ? 0U : 1U));

    // A retried attempt starts unpaid.
    REQUIRE(bahamut::db::PreparedStmt(std::string(kRetryPublisherRegionalSql), std::uint16_t{ 2 }, journal.aimTargets[0], journal.aimTargets[1], journal.aimTargets[2], journal.aimTargets[3], journal.rewardGil, journal.rewardExp, 0x100U, std::uint16_t{ 10863 }));
    CHECK_FALSE(SavedExpPaid(0x100, 10863));
}

namespace
{

std::uint64_t LevequestAchievementProgress(std::uint32_t characterId, std::uint16_t achievementId)
{
    const auto row = bahamut::db::PreparedStmt("SELECT progress FROM chara_achievements WHERE character_id=? AND achievement_id=?", characterId, achievementId);
    REQUIRE(row);
    return row->Next() ? row->Get<std::uint32_t>("progress") : 0U;
}

} // namespace

// The 10863 offer gear cannot be placed in a full inventory, so the claim is refused before
// anything is paid and the player reads the client's inventory-full text.
TEST_CASE("A Guildleve reward claim refuses a full inventory before paying", "[map][guildleve][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    bahamut::test::TestApplication app{ bahamut::test::MapStaticDataWithCollectGuildleves() };
    bahamut::test::TestPlayer      player(app, 0x100);
    static_cast<void>(EnterBloodshoreGuildleve(app, player, 10863));
    app.Runtime().EnableAchievementLookup();
    auto* session = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(session);
    const auto moveTo = [&](const MapContentActorState& actor)
    {
        const auto move = BuildPositionUpdatePacket(0x100, static_cast<float>(actor.position.x), static_cast<float>(actor.position.y), static_cast<float>(actor.position.z), static_cast<float>(actor.position.rotation), 2);
        REQUIRE(move);
        REQUIRE(ProcessClientPacket(app.Runtime(), *move).Succeeded());
    };
    const auto placement = LoadBloodshorePlacement(10863);
    REQUIRE(placement.interactionSources);
    for (const auto& source : *placement.interactionSources)
    {
        const auto& actors = session->contentAreas.front().spawnedActors;
        const auto  actor  = std::find_if(actors.begin(), actors.end(), [&source](const auto& row)
                                          {
                                            return row.uniqueId == source.uniqueId;
                                          });
        REQUIRE(actor != actors.end());
        const auto actorId = actor->actorId;
        moveTo(*actor);
        REQUIRE(player.StartEvent(actorId, "talkDefault", 2).succeeded);
    }
    REQUIRE(session->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Completed);
    player.TickContentUpdate();
    const auto& spawned = session->contentAreas.front().spawnedActors;
    const auto  point   = std::find_if(spawned.begin(), spawned.end(), [](const auto& actor)
                                       {
                                        return actor.actorClassId == 1200040;
                                       });
    REQUIRE(point != spawned.end());
    const auto pointId = point->actorId;
    moveTo(*point);

    const auto normalItems = [&]() -> std::vector<CharacterInventoryItem>&
    {
        const auto normal = std::find_if(session->character->itemPackages.begin(), session->character->itemPackages.end(), [](const auto& package)
                                         {
                                             return package.packageId == kCharacterItemPackageNormal;
                                         });
        REQUIRE(normal != session->character->itemPackages.end());
        return normal->items;
    };
    const auto capacity = GetCharacterItemPackageCapacity(kCharacterItemPackageNormal);
    REQUIRE(capacity);
    // The memory-only filler takes the collected evidence's slots too, so the claim's own
    // removals free nothing. The refusal comes before any save reads it.
    const auto held = normalItems();
    std::erase_if(normalItems(), [](const auto& item)
                  {
                      return item.itemId == 12000058;
                  });
    REQUIRE(normalItems().size() < held.size());
    for (std::uint64_t serverItemId = 0x7F000000; normalItems().size() < *capacity; ++serverItemId)
    {
        normalItems().push_back(CharacterInventoryItem{ serverItemId, 3010001, 1, 1 });
    }
    const auto refused = player.StartEvent(pointId, "talkDefault", 2);
    REQUIRE(refused.succeeded);
    session = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(session);
    CHECK(bahamut::test::HasGameMessage(refused.clientSends, 60022));
    CHECK_FALSE(bahamut::test::HasGameMessage(refused.clientSends, 33931));
    CHECK_FALSE(session->character->regionalGuildleves.front().rewardClaimed);
    CHECK(normalItems().size() == *capacity);
    const auto saved = bahamut::db::PreparedStmt("SELECT reward_claimed FROM chara_quest_guildleve_regional WHERE character_id=? AND guildleve_id=?", 0x100U, std::uint16_t{ 10863 });
    REQUIRE(saved);
    REQUIRE(saved->Next());
    CHECK_FALSE(saved->Get<bool>("reward_claimed"));

    // With the saved inventory back the same claim pays.
    normalItems()        = held;
    const auto rewardGil = session->character->regionalGuildleves.front().rewardGil;
    REQUIRE(rewardGil > 0);
    CHECK(LevequestAchievementProgress(0x100, 1014) == 0);
    CHECK(LevequestAchievementProgress(0x100, 401) == 0);
    REQUIRE(player.StartEvent(pointId, "talkDefault", 2).succeeded);
    session = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(session);
    CHECK(session->character->regionalGuildleves.front().rewardClaimed);
    CHECK(LevequestAchievementProgress(0x100, 1014) == 1);
    CHECK(LevequestAchievementProgress(0x100, 1021) == 0);
    CHECK(LevequestAchievementProgress(0x100, 1028) == 0);
    CHECK(LevequestAchievementProgress(0x100, 401) == rewardGil);
}

TEST_CASE("Guildleve faction rows agree with the catalog, publisher packs and rewards", "[map][guildleve][faction][database][map-runtime-content]")
{
    using namespace bahamut::map;
    const auto& data        = *bahamut::test::ProductionMapStaticData();
    std::size_t factionRows = 0, levelFifty = 0;
    for (const auto& row : data.guildleves)
    {
        if (!row.placement || !row.placement->faction)
        {
            continue;
        }
        ++factionRows;
        INFO(row.guildleveId);
        const auto& faction = *row.placement->faction;
        CHECK(row.classType == 1);
        CHECK(row.timeLimit != 0);
        CHECK((row.level == 20 || row.level == 30 || row.level == 40 || row.level == 50));
        CHECK(faction.id == GuildlevePublisherFaction(row.authority, row.objective));
        levelFifty += row.level == 50 ? 1 : 0;
        // The accept cost is the catalog requirement from level 50 and free below.
        CHECK(data::guildleves::FactionCreditCost(faction, row) == (row.level >= 50 ? row.factionCreditRequired : 0));
        const auto* reward = FindGuildlevePublisherReward(static_cast<std::uint16_t>(row.guildleveId));
        REQUIRE(reward != nullptr);
        CHECK(reward->faction == faction.id);
        const auto  menu  = faction.id == 1 ? GuildlevePublisherMenu::FactionBrokenBlade : faction.id == 2 ? GuildlevePublisherMenu::FactionAzeyma
                                                                                                           : GuildlevePublisherMenu::FactionHornAndHand;
        std::size_t packs = 0;
        for (const auto& pack : kGuildlevePublisherPacks)
        {
            for (std::size_t index = 0; index < pack.count; ++index)
            {
                if (pack.guildleveIds[index] == row.guildleveId)
                {
                    ++packs;
                    CHECK(pack.menu == menu);
                    CHECK(pack.rank == row.level);
                }
            }
        }
        CHECK(packs >= 1);
    }
    CHECK(factionRows == 39);
    CHECK(levelFifty == 19);
    // Every faction pack holds only faction placements of its own faction.
    for (const auto& pack : kGuildlevePublisherPacks)
    {
        if (pack.menu != GuildlevePublisherMenu::FactionBrokenBlade && pack.menu != GuildlevePublisherMenu::FactionAzeyma && pack.menu != GuildlevePublisherMenu::FactionHornAndHand)
        {
            continue;
        }
        const auto faction = static_cast<std::uint8_t>(static_cast<std::size_t>(pack.menu) - static_cast<std::size_t>(GuildlevePublisherMenu::FactionBrokenBlade) + 1);
        for (std::size_t index = 0; index < pack.count; ++index)
        {
            const auto row = std::find_if(data.guildleves.begin(), data.guildleves.end(), [&](const auto& entry)
                                          {
                                              return entry.guildleveId == pack.guildleveIds[index];
                                          });
            REQUIRE(row != data.guildleves.end());
            REQUIRE(row->placement);
            REQUIRE(row->placement->faction);
            CHECK(row->placement->faction->id == faction);
        }
    }
}

TEST_CASE("Guildleve placements are held back exactly when an aim uses the leve dodo class", "[map][guildleve][database][map-runtime-content]")
{
    // Actor class 9111237 is the placeholder leve dodo of the client's dummy rows.
    constexpr std::uint32_t kLeveDodo = 9111237;
    const auto&             data      = *bahamut::test::ProductionMapStaticData();
    std::set<std::uint32_t> held, dodo;
    for (const auto& row : data.guildleves)
    {
        if (!row.placement)
        {
            continue;
        }
        if (row.placement->heldBack)
        {
            held.insert(row.guildleveId);
        }
        const auto isDodo = [&](const std::uint32_t actorClass)
        {
            return actorClass == kLeveDodo;
        };
        bool usesDodo = row.placement->targetActorClasses && std::any_of(row.placement->targetActorClasses->begin(), row.placement->targetActorClasses->end(), isDodo);
        if (row.placement->targetActorClassesByAim)
        {
            for (const auto& aim : *row.placement->targetActorClassesByAim)
            {
                usesDodo = usesDodo || std::any_of(aim.begin(), aim.end(), isDodo);
            }
        }
        if (usesDodo)
        {
            dodo.insert(row.guildleveId);
        }
    }
    CHECK(dodo.size() == 116);
    CHECK(held == dodo);
}

TEST_CASE("Guildleve bonus chest rules validate the startup dataset", "[map][guildleve][bonus-chest][map-runtime-content]")
{
    using namespace bahamut::map;
    const auto text  = data::ReadFile("data/guildleve_bonus_chests.yaml");
    const auto rules = data::guildleves::DecodeBonusChestRules(text);
    CHECK(rules.factionTier.weight == 0);
    auto       invalid = text;
    const auto chance  = invalid.find("spawn_chance_percent: 25");
    REQUIRE(chance != std::string::npos);
    invalid.replace(chance, std::string("spawn_chance_percent: 25").size(), "spawn_chance_percent: 101");
    CHECK_THROWS(data::guildleves::DecodeBonusChestRules(invalid));
    invalid                = text;
    const auto denominator = invalid.find("gil_denominator: 12");
    REQUIRE(denominator != std::string::npos);
    invalid.replace(denominator, std::string("gil_denominator: 12").size(), "gil_denominator: 0");
    CHECK_THROWS(data::guildleves::DecodeBonusChestRules(invalid));
    // Each extra player adds five percent to the ordinary chance, capped at fifteen.
    CHECK(data::guildleves::BonusChestSpawnChance(rules, 1) == 25);
    CHECK(data::guildleves::BonusChestSpawnChance(rules, 2) == 30);
    CHECK(data::guildleves::BonusChestSpawnChance(rules, 4) == 40);
    CHECK(data::guildleves::BonusChestSpawnChance(rules, 8) == 40);
    CHECK(rules.positions.size() == 60);
    CHECK_FALSE(data::guildleves::FindBonusChestPosition(rules, 10821));
    invalid             = text;
    const auto position = invalid.find("  - {guildleve_id: 10824,");
    REQUIRE(position != std::string::npos);
    invalid.replace(position, std::string("  - {guildleve_id: 10824,").size(), "  - {guildleve_id: 10822,");
    CHECK_THROWS(data::guildleves::DecodeBonusChestRules(invalid));
}

namespace
{

// The startup chest dataset without any top-level list keys the tests append themselves.
std::string BonusChestTextWithoutLists()
{
    const auto        text = bahamut::map::data::ReadFile("data/guildleve_bonus_chests.yaml");
    std::string       result;
    std::stringstream lines(text);
    std::string       line;
    bool              skipping = false;
    while (std::getline(lines, line))
    {
        const bool topLevel = !line.empty() && line[0] != ' ' && line[0] != '-' && line[0] != '#' && line[0] != '\r';
        if (topLevel)
        {
            skipping = line.rfind("leve_gil_overrides:", 0) == 0 || line.rfind("faction_pools:", 0) == 0 || line.rfind("chest_positions:", 0) == 0;
        }
        if (!skipping)
        {
            result += line + "\n";
        }
    }
    return result;
}

bahamut::map::data::guildleves::BonusChestRules ChestFixtureRules()
{
    using namespace bahamut::map::data::guildleves;
    BonusChestRules rules;
    rules.factionCommonWeight = 3;
    BonusChestPool pool;
    pool.minimumLevel       = 1;
    pool.items              = { 111, 112 };
    pool.factionItems       = { 211, 212, 213 };
    pool.factionCommonCount = 1;
    rules.pools             = { pool };
    rules.gilOverrides.push_back({ 11721, 1000, 1010, {} });
    rules.gilOverrides.push_back({ 11722, 700, 700, {} });
    rules.gilOverrides.push_back({ 11723, 500, 500, { { 3010407, 1 }, { 3010408, 2 } } });
    rules.factionPools.push_back({ 1001, { { 8030033, 1, 1, 1 }, { 8030034, 2, 5, 3 }, { 0, 1, 1, 1 } } });
    return rules;
}

struct ScriptedDraw
{
    std::vector<std::uint64_t> values;
    std::vector<std::uint64_t> counts;
    std::size_t                next = 0;

    std::uint64_t operator()(std::uint64_t count)
    {
        counts.push_back(count);
        return next < values.size() ? values[next++] : 0;
    }
};

} // namespace

TEST_CASE("Guildleve bonus chest lists decode and fail closed", "[map][guildleve][bonus-chest][map-runtime-content]")
{
    using namespace bahamut::map::data::guildleves;
    const auto base = BonusChestTextWithoutLists();
    SECTION("without the lists the rules carry none")
    {
        const auto rules = DecodeBonusChestRules(base);
        CHECK(rules.gilOverrides.empty());
        CHECK(rules.factionPools.empty());
    }
    SECTION("both lists decode with every field")
    {
        const auto rules = DecodeBonusChestRules(base +
                                                 "leve_gil_overrides:\n"
                                                 "  - guildleve_id: 11721\n    gil_min: 1058\n    gil_max: 1252\n"
                                                 "  - guildleve_id: 11722\n    gil_min: 90\n    gil_max: 90\n    items:\n      - {item: 3010407, quantity: 2}\n"
                                                 "faction_pools:\n"
                                                 "  - guildleve_id: 1001\n    entries:\n      - {item: 8030033, min_quantity: 1, max_quantity: 3, weight: 4}\n      - {item: 0, min_quantity: 1, max_quantity: 1, weight: 1}\n");
        REQUIRE(rules.gilOverrides.size() == 2);
        CHECK(rules.gilOverrides[0].guildleveId == 11721);
        CHECK(rules.gilOverrides[0].gilMin == 1058);
        CHECK(rules.gilOverrides[0].gilMax == 1252);
        CHECK(rules.gilOverrides[0].items.empty());
        REQUIRE(rules.gilOverrides[1].items.size() == 1);
        CHECK(rules.gilOverrides[1].items[0].item == 3010407);
        CHECK(rules.gilOverrides[1].items[0].quantity == 2);
        REQUIRE(FindBonusChestGilOverride(rules, 11722));
        CHECK_FALSE(FindBonusChestGilOverride(rules, 11723));
        REQUIRE(rules.factionPools.size() == 1);
        REQUIRE(FindBonusChestFactionPool(rules, 1001));
        CHECK(FindBonusChestFactionPool(rules, 1001)->entries.size() == 2);
        CHECK(FindBonusChestFactionPool(rules, 1001)->entries[0].maxQuantity == 3);
        CHECK(FindBonusChestFactionPool(rules, 1001)->entries[0].weight == 4);
        CHECK(FindBonusChestFactionPool(rules, 1001)->entries[1].item == 0);
    }
    SECTION("malformed lists fail closed")
    {
        const std::string override = "leve_gil_overrides:\n  - guildleve_id: 11721\n    gil_min: 10\n    gil_max: 20\n";
        const std::string pool     = "faction_pools:\n  - guildleve_id: 1001\n    entries:\n      - {item: 1, min_quantity: 1, max_quantity: 1, weight: 1}\n";
        CHECK_NOTHROW(DecodeBonusChestRules(base + override + pool));
        CHECK_THROWS(DecodeBonusChestRules(base + "leve_gil_overrides:\n  - guildleve_id: 11721\n    gil_min: 20\n    gil_max: 10\n"));
        CHECK_THROWS(DecodeBonusChestRules(base + "leve_gil_overrides:\n  - guildleve_id: 11721\n    gil_min: 0\n    gil_max: 10\n"));
        CHECK_THROWS(DecodeBonusChestRules(base + override + "  - guildleve_id: 11721\n    gil_min: 10\n    gil_max: 20\n"));
        CHECK_THROWS(DecodeBonusChestRules(base + override + "    bogus: 1\n"));
        CHECK_THROWS(DecodeBonusChestRules(base + override + "    items:\n      - {item: 5, quantity: 100}\n"));
        CHECK_THROWS(DecodeBonusChestRules(base + override + "    items:\n      - {item: 5, quantity: 1}\n      - {item: 5, quantity: 1}\n"));
        CHECK_THROWS(DecodeBonusChestRules(base + "faction_pools:\n  - guildleve_id: 11721\n    entries:\n      - {item: 1, min_quantity: 1, max_quantity: 1, weight: 1}\n"));
        CHECK_THROWS(DecodeBonusChestRules(base + "faction_pools:\n  - guildleve_id: 1001\n    entries: []\n"));
        CHECK_THROWS(DecodeBonusChestRules(base + "faction_pools:\n  - guildleve_id: 1001\n    entries:\n      - {item: 1, min_quantity: 3, max_quantity: 2, weight: 1}\n"));
        CHECK_THROWS(DecodeBonusChestRules(base + "faction_pools:\n  - guildleve_id: 1001\n    entries:\n      - {item: 1, min_quantity: 1, max_quantity: 1, weight: 0}\n"));
        CHECK_THROWS(DecodeBonusChestRules(base + pool + "  - guildleve_id: 1001\n    entries:\n      - {item: 1, min_quantity: 1, max_quantity: 1, weight: 1}\n"));
    }
}

TEST_CASE("Guildleve bonus chest draws follow the override and faction pool", "[map][guildleve][bonus-chest][map-runtime-content]")
{
    using namespace bahamut::map::data::guildleves;
    const auto rules = ChestFixtureRules();
    const auto roll  = [&](std::uint32_t id, bool faction, ScriptedDraw& script, BonusChestTier use = BonusChestTier{ 1, 12, 1, 100 })
    {
        return RollBonusChestRewards(rules, id, 10, faction, use, std::ref(script));
    };
    SECTION("no entry keeps the tier gil and the level-band pool draw order")
    {
        ScriptedDraw script{ { 0, 1 }, {} };
        const auto   result = roll(99999, false, script);
        CHECK(result.gil == 120);
        REQUIRE(result.hasItem);
        CHECK(result.item == 112);
        CHECK(result.quantity == 1);
        CHECK(script.counts == std::vector<std::uint64_t>{ 100, 2 });
    }
    SECTION("an item gate that fails leaves only gil")
    {
        ScriptedDraw script{ { 0 }, {} };
        const auto   result = roll(99999, false, script, BonusChestTier{ 1, 12, 1, 0 });
        CHECK(result.gil == 120);
        CHECK_FALSE(result.hasItem);
    }
    SECTION("a gil range draws once before the gate and replaces the tier gil")
    {
        ScriptedDraw script{ { 5, 0, 0 }, {} };
        const auto   result = roll(11721, false, script);
        CHECK(result.gil == 1005);
        REQUIRE(result.hasItem);
        CHECK(result.item == 111);
        CHECK(script.counts == std::vector<std::uint64_t>{ 11, 100, 2 });
    }
    SECTION("a fixed gil amount draws nothing for gil")
    {
        ScriptedDraw script{ { 0, 0 }, {} };
        const auto   result = roll(11722, false, script);
        CHECK(result.gil == 700);
        CHECK(script.counts == std::vector<std::uint64_t>{ 100, 2 });
    }
    SECTION("override items replace the level-band pool with their listed quantity")
    {
        ScriptedDraw script{ { 0, 1 }, {} };
        const auto   result = roll(11723, false, script);
        CHECK(result.gil == 500);
        REQUIRE(result.hasItem);
        CHECK(result.item == 3010408);
        CHECK(result.quantity == 2);
        CHECK(script.counts == std::vector<std::uint64_t>{ 100, 2 });
    }
    SECTION("a faction pool draws a weighted entry then its quantity")
    {
        ScriptedDraw script{ { 0, 2, 3 }, {} };
        const auto   result = roll(1001, true, script);
        REQUIRE(result.hasItem);
        CHECK(result.item == 8030034);
        CHECK(result.quantity == 5);
        CHECK(script.counts == std::vector<std::uint64_t>{ 100, 5, 4 });
    }
    SECTION("a pool entry with item 0 takes the level-band faction item")
    {
        ScriptedDraw script{ { 0, 4, 4 }, {} };
        const auto   result = roll(1001, true, script);
        REQUIRE(result.hasItem);
        CHECK(result.item == 213);
        CHECK(result.quantity == 1);
        CHECK(script.counts == std::vector<std::uint64_t>{ 100, 5, 5 });
    }
    SECTION("a faction pool only applies to a faction chest")
    {
        ScriptedDraw script{ { 0, 0 }, {} };
        const auto   result = roll(1001, false, script);
        REQUIRE(result.hasItem);
        CHECK(result.item == 111);
    }
}

static void PrepareGuildlevePartyEntrant(bahamut::test::TestApplication& app, bahamut::test::TestPlayer& member, bool eligible, bool inParty, bool expectJoin = true, std::uint32_t campId = kBloodshoreAetheryteId, const std::string& campName = "Camp_Bloodshore_Aetheryte", std::uint8_t classId = 0, bahamut::tests::harness::RecruitmentContentFixture* ipc = nullptr, bool beforeAdmission = false, bool link = true)
{
    auto* owner = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(owner);
    REQUIRE(owner->character);
    const auto& source  = owner->character->regionalGuildleves.front();
    const auto  campRow = bahamut::db::PreparedStmt("SELECT zone_id,position_x AS x,position_y AS y,position_z AS z FROM actor_spawn_locations WHERE actor_class_id=? AND unique_id=?", campId, campName);
    REQUIRE(campRow);
    REQUIRE(campRow->Next());
    bahamut::test::PlayerSpec spec;
    spec.sessionId      = member.SessionId();
    spec.zoneId         = owner->zoneId;
    spec.position       = { campRow->Get<double>("x"), campRow->Get<double>("y"), campRow->Get<double>("z"), 0 };
    spec.mainSkill      = classId != 0 ? classId : bahamut::ClassIdValue<std::uint8_t>(owner->character->parameters.mainSkill);
    spec.mainSkillLevel = owner->character->parameters.mainSkillLevel;
    if (eligible)
    {
        bahamut::test::TestRegionalGuildleveSpec accepted;
        accepted.guildleveId = source.guildleveId;
        accepted.aimTargets  = source.aimTargets;
        spec.regionalGuildleves.push_back(accepted);
    }
    auto character = bahamut::test::MakeTestCharacter(spec);
    if (eligible)
    {
        character.regionalGuildleves.front().rewardGil = source.rewardGil;
        character.regionalGuildleves.front().rewardExp = source.rewardExp;
    }
    app.RegisterCharacter(std::move(character));
    if (ipc)
    {
        static_cast<void>(ipc->Begin(member.SessionId(), spec.zoneId));
        REQUIRE(member.FinishLogin().succeeded);
    }
    else
    {
        REQUIRE(LoginGuildleveFixture(app, member).succeeded);
    }
    REQUIRE(CompleteZoneIn(app.Runtime(), member.SessionId()));
    if (inParty)
    {
        std::vector<std::uint32_t> members{ 0x100 };
        if (owner->currentParty)
        {
            members = owner->currentParty->memberActorIds;
        }
        members.push_back(member.SessionId());
        const auto synced = app.Runtime().Social().ProcessPartySync(bahamut::ipc::PartySync{ 0x100, 0x9000000000000042ULL, 0x100, members });
        REQUIRE(synced.error == bahamut::map::MapRuntimeError::None);
    }
    const auto camp = bahamut::test::ProductionScriptActorId(spec.zoneId, campName);
    REQUIRE(camp != 0);
    member.SeedStreamedActor(camp);
    REQUIRE(member.StartEvent(camp, "talkDefault", 2).succeeded);
    if (beforeAdmission)
    {
        return;
    }
    REQUIRE(member.UpdateEvent(camp, 2, { 0x00, 0xff, 0xff, 0xff, 0xff, 0x0f }).succeeded);
    if (inParty && expectJoin)
    {
        // The camp asks with eventGLJoin before it joins the leader's run.
        REQUIRE(member.UpdateEvent(camp, 2, { 0x00, 0x00, 0x00, 0x00, 0x01, 0x0f }).succeeded);
    }
    member.TickContentUpdate();
    // An in-place join has no zone change, so there is no zone-in to complete.
    if (inParty && expectJoin)
    {
        const auto* joined = app.Runtime().Sessions().GetSession(member.SessionId());
        REQUIRE(joined);
        REQUIRE(joined->contentParticipation.has_value());
        // A member holding the same leve links it from the camp's play menu, choice 2.
        if (eligible && link)
        {
            REQUIRE(member.StartEvent(camp, "talkDefault", 2).succeeded);
            REQUIRE(member.UpdateEvent(camp, 2, { 0x00, 0x00, 0x00, 0x00, 0x02, 0x0f }).succeeded);
            const auto* linked = app.Runtime().Sessions().GetSession(member.SessionId());
            REQUIRE(linked);
            REQUIRE(linked->contentParticipation.has_value());
            REQUIRE(linked->contentParticipation->guildleveAttemptCount != 0);
        }
    }
}

TEST_CASE("Guildleve party entry admits the leader roster and refuses an outsider", "[map][guildleve][party][lua][database][map-runtime-content]")
{
    const bool                     inParty    = GENERATE(false, true);
    const auto                     staticData = bahamut::test::ProductionMapStaticData();
    bahamut::test::TestApplication app{ staticData };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, 10861));
    PrepareGuildlevePartyEntrant(app, member, false, inParty);
    const auto* owner   = app.Runtime().Sessions().GetSession(0x100);
    const auto* entrant = app.Runtime().Sessions().GetSession(0x101);
    REQUIRE(owner);
    REQUIRE(entrant);
    CHECK(entrant->contentParticipation.has_value() == inParty);
    CHECK(owner->contentAreas.front().participants.size() == (inParty ? 1U : 0U));
    // The run is in the public zone for everyone; membership is the duty group, not a stamp.
    CHECK(entrant->character->currentContentInstanceId == 0);
    CHECK_FALSE(entrant->character->currentPrivateArea.has_value());
    CHECK((entrant->currentContentGroupId != 0 && entrant->currentContentGroupId == owner->currentContentGroupId) == inParty);
    if (inParty)
    {
        CHECK(member.FindDirector("Guildleve/PrivateGLBattleSweepNormal") == leader.FindDirector("Guildleve/PrivateGLBattleSweepNormal"));
    }
}

TEST_CASE("Battlecraft party entry refuses gathering classes", "[map][guildleve][party][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    const auto                     classId = GENERATE(gathering::kClassMiner, gathering::kClassBotanist, gathering::kClassFisher);
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, 10861));
    PrepareGuildlevePartyEntrant(app, member, true, true, false, kBloodshoreAetheryteId, "Camp_Bloodshore_Aetheryte", bahamut::ClassIdValue<std::uint8_t>(classId));
    const auto* entrant = app.Runtime().Sessions().GetSession(member.SessionId());
    REQUIRE(entrant);
    CHECK_FALSE(entrant->contentParticipation);
    CHECK(entrant->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Accepted);
    REQUIRE(entrant->currentParty);
    MapSession copy        = *entrant;
    copy.currentEventOwner = 0;
    copy.currentEventName.clear();
    copy.eventCoroutineWait.reset();
    CHECK(EvaluateContentEntrant(copy, copy.currentParty->groupId, copy.zoneId, std::nullopt, 0) == ContentEntrantCheck::WrongClass);
}

TEST_CASE("Quest content party admission refuses gathering classes", "[map][content][party][database][map-runtime-content]")
{
    using namespace bahamut::map;
    const auto                           classId = GENERATE(gathering::kClassMiner, gathering::kClassBotanist, gathering::kClassFisher);
    std::vector<bahamut::test::TestChar> characters;
    characters.push_back(bahamut::test::TestChar::Create(MakeCharacter()));
    auto              zones = MakeZoneRegistry();
    FakeMapLuaRuntime lua;
    SeededMapRuntime  runtime(zones, lua);
    PrimeLoggedInRuntime(runtime);
    PrimeSecondSession(characters, runtime, 0x200);
    REQUIRE(CompleteZoneIn(runtime, 0x100));
    REQUIRE(CompleteZoneIn(runtime, 0x200));
    auto* member = runtime.Sessions().GetSession(0x200);
    REQUIRE(member);
    member->character->parameters.mainSkill = classId;
    REQUIRE(runtime.Social().ProcessPartySync({ 0x100, 0x9000000000000042ULL, 0x100, { 0x100, 0x200 } }).Succeeded());
    member->SetHp(1);
    // The fixture's owner is a living speaker whose event the answer closed.
    runtime.Sessions().GetSession(0x100)->SetHp(1);
    CHECK(EvaluateContentEntrant(*member, member->currentParty->groupId, member->zoneId, std::nullopt, 0) == ContentEntrantCheck::WrongClass);
    MapLuaRuntimeAction create;
    create.kind                       = MapLuaRuntimeActionKind::ZoneCreateContentArea;
    create.actorId                    = MakeDirectorActorId(23001, 0);
    create.memberActorId              = 0x100;
    create.contentAreaClassPath       = "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    create.contentAreaContentScript   = "man0l01";
    create.contentAreaName            = "SimpleContent30002";
    create.directorPath               = "Quest/QuestDirectorMan0l001";
    create.contentMaxPartySize        = 2;
    create.contentParticipantActorIds = { 0x200 };
    lua.eventHookExecuted             = true;
    // The prompt's answer closes the owner's event before the create, as Louisoix does.
    MapLuaRuntimeAction endEvent;
    endEvent.kind      = MapLuaRuntimeActionKind::EndEvent;
    const auto refused = RunGroveEventActions(runtime, lua, { endEvent, create });
    CHECK_FALSE(refused.Succeeded());
    CHECK(refused.luaRuntimeStatus.message.find("wrongClass") != std::string::npos);
    CHECK(runtime.Sessions().GetSession(0x100)->contentAreas.empty());
    CHECK_FALSE(member->contentParticipation);
}

TEST_CASE("Fresh Guildleve admission requires a new party confirmation", "[map][guildleve][party][continuity][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, 10861));
    PrepareGuildlevePartyEntrant(app, member, true, false, false);
    REQUIRE(app.Runtime().Social().ProcessPartySync({ 0x100, 0x9000000000000042ULL, 0x100, { 0x100, 0x101 } }).Succeeded());
    const auto previous   = app.Runtime().Sessions().GetSession(member.SessionId())->registrationGeneration;
    const auto staleParty = app.Runtime().Sessions().GetSession(member.SessionId())->currentParty;
    REQUIRE(app.Runtime().ProcessSessionEnd({ member.SessionId(), MakeDestination(0) }).Succeeded());
    REQUIRE_FALSE(app.Runtime().Sessions().Contains(member.SessionId()));
    REQUIRE(member.Login().succeeded);
    REQUIRE(CompleteZoneIn(app.Runtime(), member.SessionId()));
    auto* entrant = app.Runtime().Sessions().GetSession(member.SessionId());
    REQUIRE(entrant);
    CHECK(entrant->registrationGeneration != previous);
    entrant->currentParty = staleParty;
    const auto camp       = bahamut::test::ProductionScriptActorId(entrant->zoneId, "Camp_Bloodshore_Aetheryte");
    member.SeedStreamedActor(camp);
    REQUIRE(member.StartEvent(camp, "talkDefault", 2).succeeded);
    REQUIRE(member.UpdateEvent(camp, 2, { 0x00, 0xff, 0xff, 0xff, 0xff, 0x0f }).succeeded);
    member.TickContentUpdate();
    CHECK_FALSE(entrant->contentParticipation);
    CHECK(entrant->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Accepted);
}

// 10862 releases its second stage once the opening packs fall. Kill it as the caller killed
// the first.
static void ClearReleasedStage(bahamut::test::TestApplication& app, bahamut::test::TestPlayer& ticker, const std::uint32_t ownerId, const std::uint32_t killerId)
{
    ticker.TickContentUpdate();
    const auto released = LiveHostiles(app, ownerId);
    REQUIRE_FALSE(released.empty());
    for (const auto& actor : released)
    {
        app.DamageMob(actor.actorId, killerId, 65535);
        ticker.TickContentUpdate();
    }
}

TEST_CASE("Guildleve run still completes when the client refuses the area notice", "[map][guildleve][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    static_cast<void>(EnterRegionalGuildleve(app, leader, 10862, kBloodshoreAetheryteId, "Camp_Bloodshore_Aetheryte", "eastern_la_noscea", nullptr, false, true));
    const auto resumed = leader.AdvanceEventTime(3.0);
    REQUIRE(resumed.succeeded);
    const auto kick = std::find_if(resumed.clientSends.begin(), resumed.clientSends.end(), [](const bahamut::test::ClientSendView& send)
                                   {
                                       return send.opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::KickEvent);
                                   });
    REQUIRE(kick != resumed.clientSends.end());
    const std::uint32_t areaDirector = ReadUInt32At(kick->payload, 4);

    // Type 80 refuses a notice kick.
    const auto refused = leader.StartEvent(leader.SessionId(), "noticeEvent", 80, areaDirector, { 0x04, 0x0F });
    REQUIRE(refused.succeeded);
    CHECK_FALSE(SendsEndEvent(refused));
    CHECK(leader.CoroutineWaitSignal() == "battleComplete");

    auto* owner = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(owner);
    CHECK(owner->currentEventName.empty());
    leader.TickContentUpdate();
    const auto targets = owner->contentAreas.front().spawnedActors;
    for (const auto& actor : targets)
    {
        if (actor.isBattleNpc && actor.isHostile)
        {
            app.DamageMob(actor.actorId, leader.SessionId(), 65535);
            leader.TickContentUpdate();
        }
    }
    ClearReleasedStage(app, leader, leader.SessionId(), leader.SessionId());
    REQUIRE(owner->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Completed);
    leader.TickContentUpdate();
    const auto& actors = owner->contentAreas.front().spawnedActors;
    CHECK(std::count_if(actors.begin(), actors.end(), [](const auto& row)
                        {
                            return row.actorClassId == 1200040;
                        }) == 1);
}

// Joining makes every member a helper. A member holding the same leve links its own attempt
// from the camp's play menu, which announces it with 50080. A helper without the leve cannot.
TEST_CASE("Guildleve party member links the leader's leve from the camp menu", "[map][guildleve][party][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    bahamut::test::TestPlayer      helper(app, 0x102);
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, 10862));
    PrepareGuildlevePartyEntrant(app, member, true, true, true, kBloodshoreAetheryteId, "Camp_Bloodshore_Aetheryte", 0, nullptr, false, false);
    PrepareGuildlevePartyEntrant(app, helper, false, true);
    auto* owner   = app.Runtime().Sessions().GetSession(0x100);
    auto* entrant = app.Runtime().Sessions().GetSession(0x101);
    REQUIRE(owner);
    REQUIRE(entrant);
    REQUIRE(entrant->contentParticipation.has_value());
    CHECK(entrant->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Accepted);
    CHECK(entrant->contentParticipation->guildleveAttemptCount == 0);
    const auto camp     = bahamut::test::ProductionScriptActorId(entrant->zoneId, "Camp_Bloodshore_Aetheryte");
    const auto playLink = [&](bahamut::test::TestPlayer& player)
    {
        static_cast<void>(leader.DrainPendingSessionSends());
        REQUIRE(player.StartEvent(camp, "talkDefault", 2).succeeded);
        auto sends = player.UpdateEvent(camp, 2, { 0x00, 0x00, 0x00, 0x00, 0x02, 0x0f });
        REQUIRE(sends.succeeded);
        const auto pending = player.DrainPendingSessionSends();
        sends.clientSends.insert(sends.clientSends.end(), pending.clientSends.begin(), pending.clientSends.end());
        return std::pair{ sends.clientSends, leader.DrainPendingSessionSends().clientSends };
    };

    const auto [helperSends, ownerAfterHelper] = playLink(helper);
    CHECK_FALSE(bahamut::test::HasGameMessage(helperSends, 50080));
    CHECK_FALSE(bahamut::test::HasGameMessage(ownerAfterHelper, 50080));

    const auto [memberSends, ownerSends] = playLink(member);
    CHECK(bahamut::test::HasGameMessage(memberSends, 50080));
    CHECK(bahamut::test::HasGameMessage(ownerSends, 50080));
    const auto& journal = entrant->character->regionalGuildleves.front();
    CHECK(journal.state == CharacterRegionalGuildleve::AttemptState::Active);
    CHECK(SavedAttemptState(member.SessionId(), 10862) == 1U);
    CHECK(entrant->contentParticipation->guildleveAttemptCount == journal.attemptCount);
    const auto& participants = owner->contentAreas.front().participants;
    CHECK(std::count_if(participants.begin(), participants.end(), [](const auto& row)
                        {
                            return row.guildleveAttemptCount != 0;
                        }) == 1);

    // A linked member is not offered the link again.
    const auto [againSends, ownerAgain] = playLink(member);
    CHECK_FALSE(bahamut::test::HasGameMessage(againSends, 50080));
    CHECK_FALSE(bahamut::test::HasGameMessage(ownerAgain, 50080));
}

TEST_CASE("Guildleve party kills share the saved aims and completion", "[map][guildleve][party][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    const auto                     staticData = bahamut::test::ProductionMapStaticData();
    bahamut::test::TestApplication app{ staticData };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, 10862));
    PrepareGuildlevePartyEntrant(app, member, true, true);
    auto* owner   = app.Runtime().Sessions().GetSession(0x100);
    auto* entrant = app.Runtime().Sessions().GetSession(0x101);
    REQUIRE(owner);
    REQUIRE(entrant);
    // The member holds the leve as a history bonus leve worth 20 percent more.
    const auto bonus = bahamut::db::PreparedStmt("UPDATE chara_quest_guildleve_regional SET history_bonus = 20 WHERE character_id = ? AND guildleve_id = ?", 0x101U, std::uint16_t{ 10862 });
    REQUIRE(bonus);
    REQUIRE(bonus->RowsAffected() == 1);
    entrant->character->regionalGuildleves.front().historyBonus = 20;
    const auto targets                                          = owner->contentAreas.front().spawnedActors;
    for (const auto& actor : targets)
    {
        if (actor.isBattleNpc && actor.isHostile)
        {
            app.DamageMob(actor.actorId, member.SessionId(), 65535);
            leader.TickContentUpdate();
            CHECK(entrant->character->regionalGuildleves.front().aimCurrent == owner->character->regionalGuildleves.front().aimCurrent);
        }
    }
    ClearReleasedStage(app, leader, leader.SessionId(), member.SessionId());
    CHECK(owner->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Completed);
    CHECK(entrant->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Completed);
    CHECK(SavedAttemptState(member.SessionId(), 10862) == 2U);
    // A linked member reads the completion notice and its EXP on its own session.
    const auto memberSends = member.DrainPendingSessionSends().clientSends;
    CHECK(bahamut::test::HasGameMessage(memberSends, 50023));
    CHECK(GuildleveExpRows(memberSends, member.SessionId()) == 1);
    CHECK(GuildleveExpRows(leader.DrainPendingSessionSends().clientSends, member.SessionId()) == 0);
    CHECK(SavedExpPaid(leader.SessionId(), 10862));
    CHECK(SavedExpPaid(member.SessionId(), 10862));
    // Both earn the same stars, clear time and link bonus. Only the member's bonus leve adds
    // 20 percent.
    const auto& led    = owner->character->regionalGuildleves.front();
    const auto& linked = entrant->character->regionalGuildleves.front();
    CHECK(led.historyBonus == 0);
    CHECK(linked.rewardGil == led.rewardGil * 120 / 100);
    CHECK(linked.rewardExp == led.rewardExp * 120 / 100);
}

// Lowering the difficulty rescales the living enemies, and every run member already seeing one
// reads its new level and HP.
TEST_CASE("Guildleve lowered difficulty republishes enemy level and HP to the run", "[map][guildleve][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    const auto                     master = EnterBloodshoreGuildleve(app, leader, 10862);
    leader.TickContentUpdate();
    static_cast<void>(leader.DrainPendingSessionSends());
    const auto* owner = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(owner);
    const auto difficulty = [&]() -> std::uint32_t
    {
        const auto director = std::find_if(owner->directors.begin(), owner->directors.end(), [master](const auto& row)
                                           {
                                               return row.actorId == master;
                                           });
        REQUIRE(director != owner->directors.end());
        REQUIRE(director->guildleve.has_value());
        return director->guildleve->selectedDifficulty;
    };
    REQUIRE(difficulty() > 0);
    std::vector<std::pair<std::uint32_t, std::uint16_t>> seen;
    for (const auto& actor : owner->contentAreas.front().spawnedActors)
    {
        if (actor.isBattleNpc && actor.isHostile && !actor.isDefeated &&
            std::find(owner->streamedActorIds.begin(), owner->streamedActorIds.end(), actor.actorId) != owner->streamedActorIds.end())
        {
            seen.emplace_back(actor.actorId, actor.level);
        }
    }
    REQUIRE_FALSE(seen.empty());
    // Play menu choice 4 lowers the run to one star.
    const auto camp = bahamut::test::ProductionScriptActorId(owner->zoneId, "Camp_Bloodshore_Aetheryte");
    REQUIRE(leader.StartEvent(camp, "talkDefault", 2).succeeded);
    auto lowered = leader.UpdateEvent(camp, 2, { 0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x01, 0x0f });
    REQUIRE(lowered.succeeded);
    owner = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(owner);
    CHECK(difficulty() == 0);
    auto pending = lowered.clientSends;
    for (auto& packet : leader.DrainPendingSessionSends().clientSends)
    {
        pending.push_back(std::move(packet));
    }
    const auto& actors = owner->contentAreas.front().spawnedActors;
    for (const auto& [actorId, level] : seen)
    {
        INFO(actorId);
        const auto actor = std::find_if(actors.begin(), actors.end(), [actorId](const auto& row)
                                        {
                                            return row.actorId == actorId;
                                        });
        REQUIRE(actor != actors.end());
        CHECK(actor->level < level);
        CHECK(std::count_if(pending.begin(), pending.end(), [actorId](const auto& packet)
                            {
                                return packet.sourceId == actorId && packet.opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SetActorProperty);
                            }) >= 2);
    }
}

// A helper without the leve is paid the helper share of gil and EXP once when the run completes,
// with no claim step. The linked member is paid through its own journal instead.
TEST_CASE("Guildleve party helper is paid its share once at completion", "[map][guildleve][party][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    bahamut::test::TestPlayer      helper(app, 0x102);
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, 10862));
    PrepareGuildlevePartyEntrant(app, member, true, true);
    PrepareGuildlevePartyEntrant(app, helper, false, true);
    auto* owner  = app.Runtime().Sessions().GetSession(0x100);
    auto* helped = app.Runtime().Sessions().GetSession(0x102);
    REQUIRE(owner);
    REQUIRE(helped);
    const auto gil = [](const MapSession& session)
    {
        std::uint64_t total    = 0;
        const auto*   currency = FindCharacterItemPackage(*session.character, kCharacterItemPackageCurrencyCrystals);
        if (currency != nullptr)
        {
            for (const auto& item : currency->items)
            {
                total += item.itemId == kGilItemId && item.quality == 1 ? item.quantity : 0;
            }
        }
        return total;
    };
    app.Runtime().EnableAchievementLookup();
    const auto before  = gil(*helped);
    const auto targets = owner->contentAreas.front().spawnedActors;
    for (const auto& actor : targets)
    {
        if (actor.isBattleNpc && actor.isHostile)
        {
            app.DamageMob(actor.actorId, leader.SessionId(), 65535);
            leader.TickContentUpdate();
        }
    }
    ClearReleasedStage(app, leader, leader.SessionId(), leader.SessionId());
    REQUIRE(owner->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Completed);
    const auto paid = gil(*helped);
    CHECK(paid > before);
    CHECK(helped->character->regionalGuildleves.empty());
    leader.TickContentUpdate();
    const auto helperSends = helper.DrainPendingSessionSends().clientSends;
    const auto memberSends = member.DrainPendingSessionSends().clientSends;
    CHECK(bahamut::test::HasGameMessage(helperSends, 25031));
    CHECK_FALSE(bahamut::test::HasGameMessage(memberSends, 25031));
    // The reward node line reaches each participant who is not the owner once.
    CHECK(bahamut::test::CountGameMessages(helperSends, 50029) == 1);
    CHECK(bahamut::test::CountGameMessages(memberSends, 50029) == 1);
    CHECK(bahamut::test::CountGameMessages(leader.DrainPendingSessionSends().clientSends, 50029) == 1);
    const auto& participants = owner->contentAreas.front().participants;
    const auto  row          = std::find_if(participants.begin(), participants.end(), [](const auto& participant)
                                            {
                                      return participant.sessionId == 0x102;
                                            });
    REQUIRE(row != participants.end());
    CHECK(row->guildleveHelperPaid);
    // The helper's gil counts toward levequest earnings, with no completion of its own.
    CHECK(LevequestAchievementProgress(0x102, 401) == paid - before);
    CHECK(LevequestAchievementProgress(0x102, 1014) == 0);

    // Later syncs of the finished run pay nothing more.
    leader.TickContentUpdate();
    leader.TickContentUpdate();
    CHECK(gil(*helped) == paid);
    const auto laterSends = helper.DrainPendingSessionSends().clientSends;
    CHECK_FALSE(bahamut::test::HasGameMessage(laterSends, 25031));
    CHECK_FALSE(bahamut::test::HasGameMessage(laterSends, 50029));
}

TEST_CASE("Guildleve trapped search point toasts and logs once for each participant", "[map][guildleve][party][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      helper(app, 0x101);
    static_cast<void>(EnterRegionalGuildleve(app, leader, 12487, 1280067, "Humblehearth_Aetherytegate", "central_shroud"));
    PrepareGuildlevePartyEntrant(app, helper, false, true, true, 1280067, "Humblehearth_Aetherytegate");
    const auto* owner = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(owner);
    REQUIRE(owner->contentAreas.front().participants.size() == 1);
    ContentBeat(leader);
    const auto& actors = owner->contentAreas.front().spawnedActors;
    const auto  found  = std::find_if(actors.begin(), actors.end(), [](const auto& row)
                                      {
                                        return row.actorClassId == 1200036;
                                      });
    REQUIRE(found != actors.end());
    const auto point = *found;
    const auto move  = BuildPositionUpdatePacket(0x100, static_cast<float>(point.position.x), static_cast<float>(point.position.y), static_cast<float>(point.position.z), 0.0F, 2);
    REQUIRE(move);
    REQUIRE(ProcessClientPacket(app.Runtime(), *move).Succeeded());
    // Every roll draws its upper bound, so the 65 percent search misses into its trap.
    auto* host = bahamut::map::MapEngineTestAccess::LuaHost(app.EngineForTest());
    REQUIRE(host != nullptr);
    sol::state_view(host->RawState()).script("math.random = function(low, high) return high or low or 0.999 end");
    leader.SeedStreamedActor(point.actorId);
    REQUIRE(leader.StartEvent(point.actorId, "talkDefault", 2).succeeded);
    static_cast<void>(leader.DrainPendingSessionSends());
    static_cast<void>(helper.DrainPendingSessionSends());
    ContentBeat(leader);

    std::vector<std::uint8_t> toast;
    bahamut::protocol::game::support::AppendLuaString(toast, "attention");
    bahamut::protocol::game::support::AppendLuaActor(toast, kWorldMasterActorId);
    bahamut::protocol::game::support::AppendLuaString(toast, "");
    bahamut::protocol::game::support::AppendLuaInt32(toast, 50047);
    bahamut::protocol::game::support::AppendLuaInt32(toast, 2);
    bahamut::protocol::game::support::AppendLuaEnd(toast);
    for (auto* player : { &leader, &helper })
    {
        CAPTURE(player->SessionId());
        const auto sends = player->DrainPendingSessionSends().clientSends;
        CHECK(std::count_if(sends.begin(), sends.end(), [&](const auto& packet)
                            {
                                return packet.opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::UserData) &&
                                       packet.sourceId == player->SessionId() && packet.payload.size() >= toast.size() &&
                                       std::equal(toast.begin(), toast.end(), packet.payload.begin());
                            }) == 1);
        CHECK(bahamut::test::CountGameMessages(sends, 50047) == 1);
    }
}

// The in-place run is shared with the leader's party. The member joins through the camp,
// holds the duty group and every live enemy, may engage them while an outsider may not, and
// receives the completion.
TEST_CASE("Guildleve in-place party member sees and claims and completes the leader's run", "[map][guildleve][party][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    bahamut::test::TestPlayer      outsider(app, 0x102);
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, 10862));
    PrepareGuildlevePartyEntrant(app, member, true, true);
    PrepareGuildlevePartyEntrant(app, outsider, false, false);
    auto* owner   = app.Runtime().Sessions().GetSession(0x100);
    auto* entrant = app.Runtime().Sessions().GetSession(0x101);
    auto* other   = app.Runtime().Sessions().GetSession(0x102);
    REQUIRE(owner);
    REQUIRE(entrant);
    REQUIRE(other);
    REQUIRE(owner->contentAreas.size() == 1);
    REQUIRE(owner->contentAreas.front().inPlace);

    // The member stays in the public zone and holds the leader's duty group and Directors.
    CHECK(entrant->zoneId == owner->zoneId);
    CHECK_FALSE(entrant->character->currentPrivateArea.has_value());
    CHECK(entrant->character->currentContentInstanceId == 0);
    CHECK(entrant->currentContentGroupId != 0);
    CHECK(entrant->currentContentGroupId == owner->currentContentGroupId);
    CHECK(member.FindDirector("Guildleve/PrivateGLBattleSweepNormal") != 0);
    CHECK(other->currentContentGroupId == 0);

    // The duty stream gives the member every live enemy at any distance.
    leader.TickContentUpdate();
    std::vector<std::uint32_t> hostileIds;
    for (const auto& actor : owner->contentAreas.front().spawnedActors)
    {
        if (actor.isBattleNpc && actor.isHostile)
        {
            hostileIds.push_back(actor.actorId);
            CHECK(std::find(entrant->streamedActorIds.begin(), entrant->streamedActorIds.end(), actor.actorId) != entrant->streamedActorIds.end());
        }
    }
    REQUIRE_FALSE(hostileIds.empty());

    // Only the run's party may engage them.
    const TargetFilter hostileAlive{ TargetRelation::Hostile, TargetLife::Alive };
    const TargetFind   memberFind(app.Runtime().Sessions(), app.Runtime().Mobs(), entrant->ActorId());
    const TargetFind   outsiderFind(app.Runtime().Sessions(), app.Runtime().Mobs(), other->ActorId());
    CHECK(memberFind.FindSingleTarget(hostileIds.front(), hostileAlive).has_value());
    CHECK_FALSE(outsiderFind.FindSingleTarget(hostileIds.front(), hostileAlive).has_value());

    // The member's kills advance the shared aims and both journals complete.
    for (const auto actorId : hostileIds)
    {
        app.DamageMob(actorId, member.SessionId(), 65535);
        leader.TickContentUpdate();
    }
    ClearReleasedStage(app, leader, leader.SessionId(), member.SessionId());
    CHECK(entrant->character->regionalGuildleves.front().aimCurrent == owner->character->regionalGuildleves.front().aimCurrent);
    CHECK(owner->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Completed);
    CHECK(entrant->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Completed);
    CHECK(SavedAttemptState(member.SessionId(), 10862) == 2U);
    CHECK(other->character->regionalGuildleves.empty());
}

// A leader, one party member and an unrelated player in the zone of one in-place run.
// Returns the run's hostile actor ids.
static std::vector<std::uint32_t> StartInPlaceRunWithBystander(bahamut::test::TestApplication& app, bahamut::test::TestPlayer& leader, bahamut::test::TestPlayer& member, bahamut::test::TestPlayer& bystander)
{
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, 10862));
    PrepareGuildlevePartyEntrant(app, member, true, true);
    PrepareGuildlevePartyEntrant(app, bystander, false, false);
    leader.TickContentUpdate();
    const auto* owner = app.Runtime().Sessions().GetSession(leader.SessionId());
    REQUIRE(owner);
    REQUIRE(owner->contentAreas.size() == 1);
    REQUIRE(owner->currentContentGroupId != 0);
    std::vector<std::uint32_t> hostileIds;
    for (const auto& actor : owner->contentAreas.front().spawnedActors)
    {
        if (actor.isBattleNpc && actor.isHostile)
        {
            hostileIds.push_back(actor.actorId);
        }
    }
    REQUIRE_FALSE(hostileIds.empty());
    return hostileIds;
}

TEST_CASE("Guildleve in-place duty keeps players in the zone visible to each other", "[map][guildleve][party][lua][database][map-runtime-content]")
{
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    bahamut::test::TestPlayer      bystander(app, 0x102);
    static_cast<void>(StartInPlaceRunWithBystander(app, leader, member, bystander));
    const auto* owner   = app.Runtime().Sessions().GetSession(0x100);
    const auto* entrant = app.Runtime().Sessions().GetSession(0x101);
    const auto* other   = app.Runtime().Sessions().GetSession(0x102);
    REQUIRE(entrant);
    REQUIRE(other);
    CHECK(entrant->currentContentGroupId == owner->currentContentGroupId);
    CHECK(other->currentContentGroupId == 0);

    // A visibility pass for the bystander, standing where it stood.
    const auto here = other->character->position;
    const auto move = BuildPositionUpdatePacket(0x102, static_cast<float>(here.x), static_cast<float>(here.y), static_cast<float>(here.z), static_cast<float>(here.rotation), 2);
    REQUIRE(move);
    REQUIRE(ProcessClientPacket(app.Runtime(), *move).Succeeded());
    const auto knows = [](const bahamut::map::MapSession& viewer, const std::uint32_t actorId)
    {
        return std::find(viewer.knownPlayerActorIds.begin(), viewer.knownPlayerActorIds.end(), actorId) != viewer.knownPlayerActorIds.end();
    };
    CHECK(knows(*other, 0x100));
    CHECK(knows(*other, 0x101));
    CHECK(knows(*owner, 0x102));
    CHECK(knows(*entrant, 0x102));
    CHECK(knows(*owner, 0x101));
    CHECK(knows(*entrant, 0x100));
}

TEST_CASE("Guildleve in-place enemies reach bystanders of the zone with their updates", "[map][guildleve][party][lua][database][map-runtime-content]")
{
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    bahamut::test::TestPlayer      bystander(app, 0x102);
    const auto                     hostileIds = StartInPlaceRunWithBystander(app, leader, member, bystander);
    auto*                          other      = app.Runtime().Sessions().GetSession(0x102);
    REQUIRE(other);

    // The bystander comes into range of the enemy and is shown it.
    // An enemy that starts beside the party is already in melee range and sends no move, so the
    // test follows the one that has to walk the farthest.
    const auto* party = app.Runtime().Sessions().GetSession(0x101);
    REQUIRE((party && party->character));
    const auto  enemyId = *std::max_element(hostileIds.begin(), hostileIds.end(), [&](const std::uint32_t left, const std::uint32_t right)
                                            {
                                               const auto* a = app.Runtime().Mobs().Get(left);
                                               const auto* b = app.Runtime().Mobs().Get(right);
                                               return std::hypot(a->position.x - party->character->position.x, a->position.z - party->character->position.z) <
                                                      std::hypot(b->position.x - party->character->position.x, b->position.z - party->character->position.z);
                                            });
    const auto* enemy   = app.Runtime().Mobs().Get(enemyId);
    REQUIRE(enemy);
    other->character->position = enemy->position;
    const auto move            = BuildPositionUpdatePacket(0x102, static_cast<float>(enemy->position.x), static_cast<float>(enemy->position.y), static_cast<float>(enemy->position.z), 0.0F, 2);
    REQUIRE(move);
    REQUIRE(ProcessClientPacket(app.Runtime(), *move).Succeeded());
    REQUIRE(std::find(other->streamedActorIds.begin(), other->streamedActorIds.end(), enemyId) != other->streamedActorIds.end());
    static_cast<void>(app.Runtime().DrainPendingSessionSends(0x102));

    // The party's first hit starts the enemy's combat; its ticks reach the bystander too.
    app.DamageMob(enemyId, member.SessionId(), 5);
    app.AdvanceMobTick(1000);
    app.AdvanceMobTick(2000);
    app.AdvanceMobTick(3000);
    const auto sends = app.Runtime().DrainPendingSessionSends(0x102);
    CHECK(std::any_of(sends.begin(), sends.end(), [&](const bahamut::protocol::SubPacket& packet)
                      {
                          return packet.header.sourceId == enemyId;
                      }));
}

TEST_CASE("Guildleve in-place enemy area effects skip players outside the run", "[map][guildleve][party][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    bahamut::test::TestPlayer      bystander(app, 0x102);
    const auto                     hostileIds = StartInPlaceRunWithBystander(app, leader, member, bystander);
    const auto*                    enemy      = app.Runtime().Mobs().Get(hostileIds.front());
    REQUIRE(enemy);

    // All three stand in the one zone; the whole zone is inside the circle.
    const TargetFind find(app.Runtime().Sessions(), app.Runtime().Mobs(), hostileIds.front());
    const auto       hit = find.FindWithinAreaAtPosition(enemy->position, TargetContext::Zone, 100000.0, TargetFilter{ TargetRelation::Hostile, TargetLife::Alive });
    const auto       has = [&hit](const std::uint32_t actorId)
    {
        return std::any_of(hit.begin(), hit.end(), [actorId](const ActorHandle& handle)
                           {
                               return handle.actorId == actorId;
                           });
    };
    CHECK(has(0x100));
    CHECK(has(0x101));
    CHECK_FALSE(has(0x102));
}

TEST_CASE("Guildleve in-place party member leaves the run at the warp point", "[map][guildleve][party][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, 10862));
    PrepareGuildlevePartyEntrant(app, member, true, true);
    auto* owner   = app.Runtime().Sessions().GetSession(0x100);
    auto* entrant = app.Runtime().Sessions().GetSession(0x101);
    REQUIRE(owner);
    REQUIRE(entrant);
    leader.TickContentUpdate();
    const auto targets = owner->contentAreas.front().spawnedActors;
    for (const auto& actor : targets)
    {
        if (actor.isBattleNpc && actor.isHostile)
        {
            app.DamageMob(actor.actorId, member.SessionId(), 65535);
            leader.TickContentUpdate();
        }
    }
    ClearReleasedStage(app, leader, leader.SessionId(), member.SessionId());
    REQUIRE(entrant->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Completed);
    leader.TickContentUpdate();
    const auto& actors = owner->contentAreas.front().spawnedActors;
    const auto  warp   = std::find_if(actors.begin(), actors.end(), [](const auto& row)
                                      {
                                       return row.actorClassId == 1200040;
                                      });
    REQUIRE(warp != actors.end());
    const auto warpId = warp->actorId;
    REQUIRE(entrant->contentParticipation.has_value());
    const auto areaDirector = leader.FindDirector("Guildleve/GuildleveContentArea");
    REQUIRE(areaDirector != 0);
    static_cast<void>(member.DrainPendingSessionSends());

    // Claim the result, then choose to remain where it stands.
    member.SeedStreamedActor(warpId);
    REQUIRE(member.StartEvent(warpId, "talkDefault", 2).succeeded);
    REQUIRE(member.UpdateEvent(warpId, 2, LuaNumberTail(0)).succeeded);
    REQUIRE(member.StartEvent(warpId, "talkDefault", 2).succeeded);
    REQUIRE(member.UpdateEvent(warpId, 2, LuaNumberTail(4)).succeeded);

    // The member stays in the zone, so its client is told to drop the run's Director.
    CHECK(HasSendFrom(member.DrainPendingSessionSends(), bahamut::protocol::MapServerOpcode::RemoveActor, areaDirector));
    CHECK(entrant->zoneId == owner->zoneId);
    CHECK_FALSE(entrant->contentParticipation.has_value());
    CHECK(member.FindDirector("Guildleve/PrivateGLBattleSweepNormal") == 0);
    CHECK(std::none_of(entrant->directors.begin(), entrant->directors.end(), [](const MapDirectorState& director)
                       {
                           return director.isParticipantMirror;
                       }));
    CHECK(entrant->currentContentGroupId == 0);
    CHECK(owner->contentAreas.front().participants.empty());
    CHECK_FALSE(owner->contentAreas.front().isFinished);
}

// The run has no zone-in, so its Director is spawned to each client in the shared zone and
// removed again when the run ends.
TEST_CASE("Guildleve GM reset refuses a run with party participants", "[map][guildleve][party][lua][database][gm][map-runtime-content]")
{
    using State = bahamut::map::CharacterRegionalGuildleve::AttemptState;
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, 10861));
    PrepareGuildlevePartyEntrant(app, member, true, true);
    leader.TickContentUpdate();
    auto* owner = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(owner);
    REQUIRE(owner->contentAreas.size() == 1);
    REQUIRE(owner->contentAreas.front().participants.size() == 1);
    owner->character->gmLevel = 4;

    const auto refused = leader.SendChat("!guildleve reset 10861");

    CHECK(SentText(refused, "Guildleve 10861 has party participants (1); nothing changed."));
    CHECK(owner->character->regionalGuildleves.front().state == State::Active);
    CHECK_FALSE(owner->contentAreas.front().isFinished);
}

TEST_CASE("Guildleve in-place Director reaches the owner and each member and leaves with the run", "[map][guildleve][party][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    using bahamut::protocol::MapServerOpcode;
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    // The owner's spawn ahead of the kick is asserted while the run starts.
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, 10862));
    const auto areaDirector = leader.FindDirector("Guildleve/GuildleveContentArea");
    REQUIRE(areaDirector != 0);
    PrepareGuildlevePartyEntrant(app, member, true, true);
    leader.TickContentUpdate();
    auto* owner = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(owner);
    REQUIRE(owner->contentAreas.size() == 1);

    const auto joined = member.DrainPendingSessionSends();
    CHECK(HasSendFrom(joined, MapServerOpcode::AddActor, areaDirector));
    CHECK(HasSendFrom(joined, MapServerOpcode::ActorInstantiate, areaDirector));
    CHECK_FALSE(HasSendFrom(joined, MapServerOpcode::RemoveActor, areaDirector));

    const auto targets = owner->contentAreas.front().spawnedActors;
    for (const auto& actor : targets)
    {
        if (actor.isBattleNpc && actor.isHostile)
        {
            app.DamageMob(actor.actorId, member.SessionId(), 65535);
            leader.TickContentUpdate();
        }
    }
    ClearReleasedStage(app, leader, leader.SessionId(), member.SessionId());
    REQUIRE(owner->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Completed);
    leader.TickContentUpdate();
    const auto& actors = owner->contentAreas.front().spawnedActors;
    const auto  warp   = std::find_if(actors.begin(), actors.end(), [](const auto& row)
                                      {
                                       return row.actorClassId == 1200040;
                                      });
    REQUIRE(warp != actors.end());
    const auto warpId = warp->actorId;
    static_cast<void>(member.DrainPendingSessionSends());

    // The owner claims the result and remains; finishing the area ends the run for everyone.
    leader.SeedStreamedActor(warpId);
    REQUIRE(leader.StartEvent(warpId, "talkDefault", 2).succeeded);
    REQUIRE(leader.UpdateEvent(warpId, 2, LuaNumberTail(0)).succeeded);
    REQUIRE(leader.StartEvent(warpId, "talkDefault", 2).succeeded);
    const auto remained = leader.UpdateEvent(warpId, 2, LuaNumberTail(4));
    REQUIRE(remained.succeeded);
    CHECK(HasSendFrom(remained, MapServerOpcode::RemoveActor, areaDirector));
    CHECK(HasSendFrom(member.DrainPendingSessionSends(), MapServerOpcode::RemoveActor, areaDirector));
}

// onCreate spawns an in-place enemy and then fails: nothing of it may stay in the zone.
TEST_CASE("A failed in-place content create withdraws the enemies it showed", "[map][content][guildleve][database][map-runtime-content]")
{
    using namespace bahamut::map;
    std::vector<bahamut::test::TestChar> characters;
    characters.push_back(bahamut::test::TestChar::Create(MakeCharacter(kFamiliarZoneId)));
    ZoneRegistry zones;
    (void)zones.AddZone(MakeZone(kFamiliarZoneId, "fst0Field05"));
    FakeMapLuaRuntime lua;
    SeededMapRuntime  runtime(zones, lua);
    runtime.SetMobSpawnPoints(GroveBattleSpawnPoints());
    PrimeLoggedInRuntime(runtime);
    PrimeSecondSession(characters, runtime, 0x200);
    REQUIRE(CompleteZoneIn(runtime, 0x100));
    REQUIRE(CompleteZoneIn(runtime, 0x200));
    // The bystander stands within sight of the enemy.
    const MobSpawnPoints spawnPoints = GroveBattleSpawnPoints();
    const auto*          familiar    = spawnPoints.FindByBattleNpcId(kFamiliarBnpcId);
    REQUIRE(familiar != nullptr);
    runtime.Sessions().GetSession(0x200)->character->position = familiar->position;
    {
        const auto& at   = familiar->position;
        const auto  move = BuildPositionUpdatePacket(0x200, static_cast<float>(at.x), static_cast<float>(at.y), static_cast<float>(at.z), 0.0F, 2);
        REQUIRE(move);
        REQUIRE(ProcessClientPacket(runtime, *move).Succeeded());
    }

    MapLuaRuntimeAction create;
    create.kind                     = MapLuaRuntimeActionKind::ZoneCreateContentArea;
    create.actorId                  = MakeDirectorActorId(kFamiliarZoneId, 0);
    create.memberActorId            = 0x100;
    create.contentAreaClassPath     = "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    create.contentAreaContentScript = "man0l01";
    create.contentAreaName          = std::string(kFamiliarAreaName);
    create.directorPath             = "Quest/QuestDirectorMan0l001";
    create.destinationZoneId        = kFamiliarZoneId;
    create.contentInPlace           = true;
    MapLuaRuntimeAction endEvent;
    endEvent.kind = MapLuaRuntimeActionKind::EndEvent;

    bool                       failCreate = true;
    std::vector<std::uint32_t> spawned;
    lua.contentHookExecuted          = true;
    lua.contentRuntimeActionsFactory = [&](const MapSession& session, std::uint32_t contentAreaId, std::string_view function)
    {
        std::vector<MapLuaRuntimeAction> actions;
        const auto                       area = std::find_if(session.contentAreas.begin(), session.contentAreas.end(), [contentAreaId](const MapContentAreaState& candidate)
                                                             {
                                           return candidate.contentAreaId == contentAreaId;
                                                             });
        if (function != "onCreate" || area == session.contentAreas.end())
        {
            return actions;
        }
        MapLuaRuntimeAction spawn = MakeGroveBattleSpawn(kFamiliarBnpcId, 0, "");
        spawn.contentAreaId       = contentAreaId;
        spawn.actorId             = MakeContentBattleNpcActorId(kFamiliarZoneId, area->instanceSlot, kFamiliarBnpcId);
        spawned.push_back(spawn.actorId);
        actions.push_back(spawn);
        if (failCreate)
        {
            MapLuaRuntimeAction invalid = spawn;
            invalid.battleNpcId         = 0;
            actions.push_back(invalid);
        }
        return actions;
    };
    const auto holds = [&runtime](const std::uint32_t sessionId, const std::uint32_t actorId)
    {
        const auto* session = runtime.Sessions().GetSession(sessionId);
        return session != nullptr && std::find(session->streamedActorIds.begin(), session->streamedActorIds.end(), actorId) != session->streamedActorIds.end();
    };

    const auto failed = RunGroveEventActions(runtime, lua, { endEvent, create });
    CHECK_FALSE(failed.Succeeded());
    REQUIRE(spawned.size() == 1);
    CHECK(runtime.Mobs().Get(spawned.front()) == nullptr);
    CHECK_FALSE(holds(0x100, spawned.front()));
    CHECK_FALSE(holds(0x200, spawned.front()));

    // The same slot serves the next create, which shows its enemy to both viewers again.
    failCreate    = false;
    const auto ok = RunGroveEventActions(runtime, lua, { endEvent, create });
    INFO(ok.luaRuntimeStatus.message);
    REQUIRE(ok.Succeeded());
    REQUIRE(spawned.size() == 2);
    CHECK(spawned.back() == spawned.front());
    CHECK(runtime.Mobs().Get(spawned.back()) != nullptr);
    CHECK(holds(0x100, spawned.back()));
    CHECK(holds(0x200, spawned.back()));
}

TEST_CASE("Guildleve paced start leaves the attempt accepted when its owner left", "[map][guildleve][lua][database][map-runtime-content]")
{
    using State                            = bahamut::map::CharacterRegionalGuildleve::AttemptState;
    const bool                     newZone = GENERATE(true, false);
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      player(app, 0x100);
    static_cast<void>(EnterRegionalGuildleve(app, player, 10861, kBloodshoreAetheryteId, "Camp_Bloodshore_Aetheryte", "eastern_la_noscea", nullptr, false, true));
    auto* session = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(session);
    if (newZone)
    {
        REQUIRE(player.GotoZone(129, 0.0F, 0.0F, 0.0F));
    }
    else
    {
        session->character->currentPrivateArea = "PrivateAreaMasterPast";
    }
    const auto resumed = player.AdvanceEventTime(3.0);
    INFO(resumed.errorName);
    REQUIRE(resumed.succeeded);
    session = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(session);
    CHECK(session->character->regionalGuildleves.front().state == State::Accepted);
    CHECK(SavedAttemptState(0x100, 10861) == 0U);
    CHECK(player.FindDirector("Guildleve/PrivateGLBattleSweepNormal") == 0);
    CHECK(session->contentAreas.empty());
}

// A raid owner who Teleports out keeps the area, and its exit timer, until the area finishes.
TEST_CASE("Guildleve start is refused while the owner holds an unfinished content area", "[map][guildleve][lua][database][map-runtime-content]")
{
    using State = bahamut::map::CharacterRegionalGuildleve::AttemptState;
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      player(app, 0x100);
    static_cast<void>(EnterRegionalGuildleve(app, player, 10861, kBloodshoreAetheryteId, "Camp_Bloodshore_Aetheryte", "eastern_la_noscea", nullptr, true));
    auto* session = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(session);
    bahamut::map::MapContentAreaState leftBehind;
    leftBehind.contentAreaId  = 0x7fff;
    leftBehind.ownerSessionId = 0x100;
    leftBehind.ownerLeft      = true;
    session->contentAreas.push_back(leftBehind);
    static_cast<void>(player.UpdateEvent(bahamut::test::ProductionScriptActorId(session->zoneId, "Camp_Bloodshore_Aetheryte"), 2, { 0x00, 0, 0, 0, 3, 0x0f }));
    CHECK(player.FindDirector("Guildleve/PrivateGLBattleSweepNormal") == 0);
    session = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(session);
    CHECK(session->character->regionalGuildleves.front().state == State::Accepted);
    CHECK(SavedAttemptState(0x100, 10861) == 0U);
}

// Starting the run gives the owner the duty content group, which is what makes the client draw
// the duty nameplate icon (xivl-decomp:docs/actor/player-nameplate-icons.md).
TEST_CASE("Guildleve in-place start sends the owner its duty content group", "[map][guildleve][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    static_cast<void>(EnterRegionalGuildleve(app, leader, 10861, kBloodshoreAetheryteId, "Camp_Bloodshore_Aetheryte", "eastern_la_noscea", nullptr, false, true));
    const auto resumed = leader.AdvanceEventTime(3.0);
    REQUIRE(resumed.succeeded);
    const auto* owner = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(owner);
    CHECK(owner->currentContentGroupId != 0);
    // Group header type is a u32 at +0x30; 30006 is the content group kind the client recognizes.
    const auto isDutyGroupHeader = [](const bahamut::test::ClientSendView& send)
    {
        return send.opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::GroupHeader) &&
               ReadUInt32At(send.payload, bahamut::protocol::game::support::kGroupHeaderTypeOffset) ==
                   bahamut::protocol::game::support::GROUP_TYPE_CONTENT_GROUP_SIMPLE_CONTENT_GROUP_24B;
    };
    const auto drained       = leader.DrainPendingSessionSends();
    const bool sentDutyGroup = std::any_of(resumed.clientSends.begin(), resumed.clientSends.end(), isDutyGroupHeader) ||
                               std::any_of(resumed.zoneInClientSends.begin(), resumed.zoneInClientSends.end(), isDutyGroupHeader) ||
                               std::any_of(drained.clientSends.begin(), drained.clientSends.end(), isDutyGroupHeader);
    CHECK(sentDutyGroup);
}

// The duty icon (the client's duty content group) spans the run for the owner and every
// participating member, and ends for each when the run ends or when that member leaves.
TEST_CASE("Guildleve in-place duty group spans the run and ends for each participant", "[map][guildleve][party][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    const bool                     leaveMidRun = GENERATE(false, true);
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      first(app, 0x101);
    bahamut::test::TestPlayer      second(app, 0x102);
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, 10862));
    PrepareGuildlevePartyEntrant(app, first, true, true);
    PrepareGuildlevePartyEntrant(app, second, true, true);
    auto* owner   = app.Runtime().Sessions().GetSession(0x100);
    auto* memberA = app.Runtime().Sessions().GetSession(0x101);
    auto* memberB = app.Runtime().Sessions().GetSession(0x102);
    REQUIRE(owner);
    REQUIRE(memberA);
    REQUIRE(memberB);

    // Start: the owner and both members hold the one duty group.
    const auto groupId = owner->currentContentGroupId;
    REQUIRE(groupId != 0);
    CHECK(memberA->currentContentGroupId == groupId);
    CHECK(memberB->currentContentGroupId == groupId);

    const auto sentDeleteGroup = [](const bahamut::test::EventCallResult& drained)
    {
        return std::any_of(drained.clientSends.begin(), drained.clientSends.end(), [](const bahamut::test::ClientSendView& send)
                           {
                               return send.opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::DeleteGroup);
                           });
    };
    static_cast<void>(first.DrainPendingSessionSends());
    static_cast<void>(second.DrainPendingSessionSends());

    if (leaveMidRun)
    {
        // A member leaving mid-run loses its duty group; the others keep theirs.
        const auto camp = bahamut::test::ProductionScriptActorId(owner->zoneId, "Camp_Bloodshore_Aetheryte");
        second.SeedStreamedActor(camp);
        REQUIRE(second.StartEvent(camp, "talkDefault", 2).succeeded);
        REQUIRE(second.UpdateEvent(camp, 2, LuaNumberTail(6)).succeeded);
        CHECK_FALSE(memberB->contentParticipation.has_value());
        CHECK(memberB->currentContentGroupId == 0);
        CHECK(sentDeleteGroup(second.DrainPendingSessionSends()));
        CHECK(owner->currentContentGroupId == groupId);
        CHECK(memberA->currentContentGroupId == groupId);
    }

    // End: the last kill completes the run and ends the group for every remaining participant.
    const auto targets = owner->contentAreas.front().spawnedActors;
    for (const auto& actor : targets)
    {
        if (actor.isBattleNpc && actor.isHostile)
        {
            app.DamageMob(actor.actorId, first.SessionId(), 65535);
            leader.TickContentUpdate();
        }
    }
    ClearReleasedStage(app, leader, leader.SessionId(), first.SessionId());
    REQUIRE(owner->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Completed);
    CHECK(owner->currentContentGroupId == 0);
    CHECK(memberA->currentContentGroupId == 0);
    CHECK(sentDeleteGroup(first.DrainPendingSessionSends()));
    if (!leaveMidRun)
    {
        CHECK(memberB->currentContentGroupId == 0);
        CHECK(sentDeleteGroup(second.DrainPendingSessionSends()));
    }
}

// A loaded client gets one row's count changed and then put back, once, after the delay.
void CheckGuildleveTrackerRefresh(bahamut::test::TestApplication& app, const std::uint32_t sessionId)
{
    auto* session = app.Runtime().Sessions().GetSession(sessionId);
    REQUIRE(session);
    const auto director = std::find_if(session->directors.begin(), session->directors.end(), [](const auto& row)
                                       {
                                           return row.guildleve.has_value();
                                       });
    REQUIRE(director != session->directors.end());
    const auto        states = director->guildleve->uiState;
    const auto        hidden = std::find(states.begin(), states.end(), std::uint8_t{ 0 });
    const std::size_t slot   = hidden == states.end() ? 0 : static_cast<std::size_t>(hidden - states.begin());
    const auto        held   = director->guildleve->aimNumNow[slot];
    const auto        counts = [&app, sessionId, slot, actorId = director->actorId]
    {
        std::vector<std::uint8_t> sent;
        for (const auto& packet : app.Runtime().DrainPendingSessionSends(sessionId))
        {
            if (packet.header.sourceId != actorId)
            {
                continue;
            }
            if (const auto value = FindProperty(packet, "guildleveWork.aimNumNow[" + std::to_string(slot) + "]"))
            {
                sent.push_back(ReadUInt8At(packet.payload, value->valueOffset));
            }
        }
        return sent;
    };
    const std::uint64_t dueAt = session->guildleveTrackerRefreshAtMs;
    REQUIRE(dueAt != 0U);
    static_cast<void>(app.Runtime().DrainPendingSessionSends(sessionId));
    app.Runtime().TickGuildleveTrackerRefresh(dueAt - 1U);
    CHECK(counts().empty());
    app.Runtime().TickGuildleveTrackerRefresh(dueAt);
    CHECK(counts() == std::vector<std::uint8_t>{ static_cast<std::uint8_t>(held ^ 1U), held });
    app.Runtime().TickGuildleveTrackerRefresh(dueAt + 1U);
    CHECK(counts().empty());
}

// A reserved run survives a relog; the enemies leave the zone with the owner and are shown
// again, with their state, once the owner is back.
TEST_CASE("Guildleve in-place relog restores the run's enemies to the owner", "[map][guildleve][continuity][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, 10862));
    std::vector<std::uint32_t> hostileIds;
    {
        const auto* owner = app.Runtime().Sessions().GetSession(0x100);
        REQUIRE(owner);
        REQUIRE(owner->contentAreas.size() == 1);
        for (const auto& actor : owner->contentAreas.front().spawnedActors)
        {
            if (actor.isBattleNpc && actor.isHostile)
            {
                hostileIds.push_back(actor.actorId);
            }
        }
    }
    REQUIRE_FALSE(hostileIds.empty());
    REQUIRE(app.Runtime().ProcessSessionEnd({ 0x100, MakeDestination(0) }).Succeeded());
    REQUIRE(app.Runtime().Sessions().GetSession(0x100));
    CHECK(app.Runtime().Sessions().GetSession(0x100)->guildleveSessionSuspended);
    for (const auto actorId : hostileIds)
    {
        CHECK(app.Runtime().Mobs().Get(actorId) != nullptr);
    }

    REQUIRE(leader.Login().succeeded);
    REQUIRE(CompleteZoneIn(app.Runtime(), 0x100));
    CheckGuildleveTrackerRefresh(app, 0x100);
    leader.TickContentUpdate();
    const auto* resumed = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(resumed);
    CHECK_FALSE(resumed->guildleveSessionSuspended);
    CHECK(resumed->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Active);
    for (const auto actorId : hostileIds)
    {
        CHECK(app.Runtime().Mobs().Get(actorId) != nullptr);
        CHECK(std::find(resumed->streamedActorIds.begin(), resumed->streamedActorIds.end(), actorId) != resumed->streamedActorIds.end());
    }
    // The resumed run still counts the owner's kills.
    for (const auto actorId : hostileIds)
    {
        app.DamageMob(actorId, 0x100, 65535);
        leader.TickContentUpdate();
    }
    ClearReleasedStage(app, leader, leader.SessionId(), 0x100);
    CHECK(resumed->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Completed);
}

// The time limit fails the run, despawns its enemies and releases a party member.
TEST_CASE("Guildleve in-place run fails at its time limit and clears its enemies", "[map][guildleve][party][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    const bool                     withParty = GENERATE(false, true);
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, 10861));
    if (withParty)
    {
        PrepareGuildlevePartyEntrant(app, member, true, true);
        leader.TickContentUpdate();
    }
    auto* owner   = app.Runtime().Sessions().GetSession(0x100);
    auto* entrant = app.Runtime().Sessions().GetSession(0x101);
    REQUIRE(owner);
    std::vector<std::uint32_t> hostileIds;
    for (const auto& actor : owner->contentAreas.front().spawnedActors)
    {
        if (actor.isBattleNpc && actor.isHostile)
        {
            hostileIds.push_back(actor.actorId);
        }
    }
    REQUIRE_FALSE(hostileIds.empty());
    const auto master = std::find_if(owner->directors.begin(), owner->directors.end(), [](const auto& held)
                                     {
                                         return held.isOwned && held.guildleve.has_value();
                                     });
    REQUIRE(master != owner->directors.end());
    // Move the run's start back so the content beat's clock check (the Lua server time against the
    // Director's start time) has crossed the limit.
    const auto clock = bahamut::db::PreparedStmt("SELECT UNIX_TIMESTAMP() AS now_utc,time_limit FROM guildleve WHERE id=?", 10861U);
    REQUIRE(clock);
    REQUIRE(clock->Next());
    const std::uint32_t start = clock->Get<std::uint32_t>("now_utc") - clock->Get<std::uint32_t>("time_limit") * 60U - 5U;
    REQUIRE(bahamut::db::PreparedStmt("UPDATE chara_quest_guildleve_regional SET start_time=? WHERE guildleve_id=?", start, 10861U));
    for (auto* held : { owner, entrant })
    {
        if (held && held->character && !held->character->regionalGuildleves.empty())
        {
            held->character->regionalGuildleves.front().startTime = start;
        }
    }
    master->guildleve->startTime = start;
    leader.TickContentUpdate();
    leader.TickEventCoroutines(1000);
    leader.TickContentUpdate();
    CHECK(owner->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Failed);
    CHECK(SavedAttemptState(leader.SessionId(), 10861) == 3U);
    CHECK((owner->contentAreas.empty() || owner->contentAreas.front().isFinished));
    CHECK(owner->currentContentGroupId == 0);
    for (const auto actorId : hostileIds)
    {
        CHECK(app.Runtime().Mobs().Get(actorId) == nullptr);
        if (withParty)
        {
            CHECK(std::find(entrant->streamedActorIds.begin(), entrant->streamedActorIds.end(), actorId) == entrant->streamedActorIds.end());
        }
    }
    if (withParty)
    {
        REQUIRE(entrant);
        CHECK(entrant->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Failed);
        CHECK_FALSE(entrant->contentParticipation.has_value());
        CHECK(entrant->currentContentGroupId == 0);
    }
}

TEST_CASE("Guildleve participant link recovery retains progress within its reservation", "[map][guildleve][party][continuity][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    const bool                     leaderDisconnect = GENERATE(false, true);
    const auto                     staticData       = bahamut::test::ProductionMapStaticData();
    bahamut::test::TestApplication app{ staticData };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, 10862));
    PrepareGuildlevePartyEntrant(app, member, true, true);
    auto* owner   = app.Runtime().Sessions().GetSession(0x100);
    auto* entrant = app.Runtime().Sessions().GetSession(0x101);
    REQUIRE(owner);
    REQUIRE(entrant);
    const auto disconnectedId = leaderDisconnect ? leader.SessionId() : member.SessionId();
    const auto fieldId        = leaderDisconnect ? member.SessionId() : leader.SessionId();
    static_cast<void>(app.Runtime().ProcessSessionLinkDead({ disconnectedId, true }));
    leader.TickContentUpdate();
    REQUIRE(owner->contentAreas.front().participants.size() == 1);
    CHECK(owner->contentAreas.front().guildleveReconnectDeadline == 0);
    const auto targets = owner->contentAreas.front().spawnedActors;
    const auto target  = std::find_if(targets.begin(), targets.end(), [](const auto& actor)
                                      {
                                         return actor.isBattleNpc && actor.isHostile;
                                      });
    REQUIRE(target != targets.end());
    app.DamageMob(target->actorId, fieldId, 65535);
    const auto startMillis = static_cast<std::uint64_t>(owner->character->regionalGuildleves.front().startTime) * 1000;
    app.Runtime().TickContentUpdate(startMillis + 301000);
    CHECK(entrant->contentParticipation.has_value());
    CHECK(owner->contentAreas.front().guildleveReconnectDeadline == 0);
    static_cast<void>(app.Runtime().ProcessSessionLinkDead({ disconnectedId, false }));
    leader.TickContentUpdate();
    CHECK(entrant->contentParticipation.has_value());
    CHECK(entrant->character->regionalGuildleves.front().aimCurrent == owner->character->regionalGuildleves.front().aimCurrent);
    CHECK(entrant->character->currentContentInstanceId == owner->character->currentContentInstanceId);
    CHECK(owner->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Active);
}

TEST_CASE("Guildleve party leave removes only the departing participant", "[map][guildleve][party][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    const auto                     staticData = bahamut::test::ProductionMapStaticData();
    bahamut::test::TestApplication app{ staticData };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, 10861));
    PrepareGuildlevePartyEntrant(app, member, true, true);
    static_cast<void>(app.Runtime().Social().ProcessPartySync({ 0x100, 0x9000000000000042ULL, 0x100, { 0x100 } }));
    const auto* owner   = app.Runtime().Sessions().GetSession(0x100);
    const auto* entrant = app.Runtime().Sessions().GetSession(0x101);
    REQUIRE(owner);
    REQUIRE(entrant);
    CHECK_FALSE(entrant->contentParticipation);
    CHECK(owner->contentAreas.front().participants.empty());
    CHECK(entrant->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Failed);
    CHECK(owner->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Active);
}

TEST_CASE("Guildleve participant aetheryte abandon preserves the other attempts", "[map][guildleve][party][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      first(app, 0x101);
    bahamut::test::TestPlayer      second(app, 0x102);
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, 10862));
    PrepareGuildlevePartyEntrant(app, first, true, true);
    PrepareGuildlevePartyEntrant(app, second, true, true);
    auto* owner     = app.Runtime().Sessions().GetSession(leader.SessionId());
    auto* departing = app.Runtime().Sessions().GetSession(first.SessionId());
    auto* remaining = app.Runtime().Sessions().GetSession(second.SessionId());
    REQUIRE(owner);
    REQUIRE(departing);
    REQUIRE(remaining);
    REQUIRE(owner->contentAreas.front().participants.size() == 2);
    const auto camp = bahamut::test::ProductionScriptActorId(owner->zoneId, "Camp_Bloodshore_Aetheryte");
    first.SeedStreamedActor(camp);
    REQUIRE(first.StartEvent(camp, "talkDefault", 2).succeeded);
    REQUIRE(first.UpdateEvent(camp, 2, LuaNumberTail(6)).succeeded);
    CHECK_FALSE(departing->contentParticipation);
    CHECK(departing->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Failed);
    CHECK(SavedAttemptState(first.SessionId(), 10862) == 3U);
    REQUIRE(owner->contentAreas.front().participants.size() == 1);
    CHECK(remaining->contentParticipation.has_value());
    // A party member's mirrored tracker is redrawn like the owner's.
    REQUIRE(CompleteZoneIn(app.Runtime(), second.SessionId()));
    CheckGuildleveTrackerRefresh(app, second.SessionId());
    const auto targets = owner->contentAreas.front().spawnedActors;
    for (const auto& actor : targets)
    {
        if (actor.isBattleNpc && actor.isHostile)
        {
            app.DamageMob(actor.actorId, second.SessionId(), 65535);
            leader.TickContentUpdate();
        }
    }
    ClearReleasedStage(app, leader, leader.SessionId(), second.SessionId());
    CHECK(owner->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Completed);
    CHECK(remaining->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Completed);
    second.SeedHomePoint(kBloodshoreAetheryteId);
    REQUIRE(ConfirmTeleportCommand(second, true).succeeded);
    CHECK_FALSE(remaining->contentParticipation);
    REQUIRE(ConfirmTeleportCommand(leader, true).succeeded);
    CHECK(owner->contentAreas.empty());
    CHECK(SavedAttemptState(leader.SessionId(), 10862) == 2U);
}

TEST_CASE("Guildleve participant item kills address owner journal Director and inventory packets", "[map][guildleve][party][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    const auto                     master = EnterRegionalGuildleve(app, leader, 10823, 1280002, "Camp_Beardedrock_Aetheryte", "lower_la_noscea");
    PrepareGuildlevePartyEntrant(app, member, true, true, true, 1280002, "Camp_Beardedrock_Aetheryte");
    auto* owner = app.Runtime().Sessions().GetSession(leader.SessionId());
    REQUIRE(owner);
    const auto targets           = owner->contentAreas.front().spawnedActors;
    const auto hasPropertyTarget = [](const bahamut::protocol::SubPacket& packet, std::string_view target)
    {
        return !packet.payload.empty() && packet.payload[0] >= target.size() &&
               PayloadMatchesString(packet, packet.payload[0] + 1 - target.size(), target);
    };
    const auto journalProperty      = "work.guildleveId[" + std::to_string(owner->character->regionalGuildleves.front().slot) + "]";
    bool       journalSeen          = false;
    bool       signalSeen           = false;
    bool       completionSignalSeen = false;
    bool       startTimeSeen        = false;
    bool       inventorySeen        = false;
    for (const auto& actor : targets)
    {
        if (!actor.isBattleNpc || !actor.isHostile)
        {
            continue;
        }
        const auto killed = app.Runtime().DamageMob(actor.actorId, member.SessionId(), 65535);
        REQUIRE(killed.Succeeded());
        for (const auto& packet : killed.clientSends)
        {
            const auto opcode = packet.GameOpcode();
            if (opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SetActorProperty))
            {
                const bool journal  = packet.header.sourceId == owner->ActorId() && FindProperty(packet, journalProperty).has_value();
                const bool director = packet.header.sourceId == master &&
                                      (hasPropertyTarget(packet, bahamut::protocol::map::kGuildleveInfoTarget) ||
                                       hasPropertyTarget(packet, bahamut::protocol::map::kGuildleveMarkerTarget) ||
                                       hasPropertyTarget(packet, bahamut::protocol::map::kGuildleveSignalTarget) ||
                                       hasPropertyTarget(packet, bahamut::protocol::map::kGuildleveStartTarget));
                // EXP and combat presentation can share the owner's source actor.
                if (journal || director)
                {
                    INFO("Guildleve property source=" << packet.header.sourceId << " journal=" << journal << " director=" << director);
                    CHECK(packet.header.targetId == leader.SessionId());
                }
                journalSeen = journalSeen || journal;
                if (director)
                {
                    if (FindProperty(packet, "guildleveWork.startTime"))
                    {
                        CHECK(hasPropertyTarget(packet, bahamut::protocol::map::kGuildleveStartTarget));
                        startTimeSeen = true;
                    }
                    const auto signal = FindProperty(packet, "guildleveWork.signal");
                    if (signal)
                    {
                        REQUIRE(signal->size == 1);
                        signalSeen           = true;
                        completionSignalSeen = completionSignalSeen || ReadUInt8At(packet.payload, signal->valueOffset) == 0xFF;
                    }
                }
            }
            if (packet.header.sourceId == owner->ActorId() && opcode && *opcode >= static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::InventorySetBegin) &&
                *opcode <= static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::InventoryListX64))
            {
                CHECK(packet.header.targetId == leader.SessionId());
                inventorySeen = true;
            }
        }
    }
    CHECK(journalSeen);
    CHECK(signalSeen);
    CHECK(completionSignalSeen);
    CHECK(startTimeSeen);
    CHECK(inventorySeen);
    CHECK(owner->character->regionalGuildleves.front().aimCurrent[0] != 0);
}

TEST_CASE("Guildleve owner session end suspends its reservation and keeps members", "[map][guildleve][party][continuity][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    const bool                     knockedOut = GENERATE(false, true);
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, 10861));
    PrepareGuildlevePartyEntrant(app, member, true, true);
    auto* entrant = app.Runtime().Sessions().GetSession(member.SessionId());
    REQUIRE(entrant);
    if (knockedOut)
    {
        REQUIRE(member.KnockOut().succeeded);
    }
    const auto ended = app.Runtime().ProcessSessionEnd(bahamut::ipc::SessionEnd{ leader.SessionId(), MakeDestination(0) });
    REQUIRE(ended.error == MapRuntimeError::None);
    CHECK(entrant->contentParticipation.has_value());
    CHECK(entrant->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Active);
    CHECK(SavedAttemptState(member.SessionId(), 10861) == 1U);
    const auto* suspended = app.Runtime().Sessions().GetSession(leader.SessionId());
    REQUIRE(suspended);
    CHECK(suspended->guildleveSessionSuspended);
    CHECK(suspended->contentAreas.front().guildleveReconnectDeadline == 0);
}

TEST_CASE("Guildleve suspension and replacement cancel trades and party bonuses", "[map][guildleve][party][continuity][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    const bool                     replace = GENERATE(false, true);
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, 10861));
    PrepareGuildlevePartyEntrant(app, member, true, true);
    auto* owner   = app.Runtime().Sessions().GetSession(leader.SessionId());
    auto* entrant = app.Runtime().Sessions().GetSession(member.SessionId());
    REQUIRE(owner);
    REQUIRE(entrant);
    MapTradeTransactionState trade;
    trade.relationGroupId             = 0x9000000000000043ULL;
    trade.hostActorId                 = leader.SessionId();
    trade.otherActorId                = member.SessionId();
    trade.otherTraderActorId          = member.SessionId();
    owner->activeTradeTransaction     = trade;
    trade.otherTraderActorId          = leader.SessionId();
    entrant->activeTradeTransaction   = trade;
    constexpr std::uint32_t comradery = 223193;
    REQUIRE(app.Runtime().AddActorStatusEffect(member.SessionId(), member.SessionId(), comradery, 1U, 0U, UINT32_MAX, 0U).Succeeded());
    const auto ended = replace ? app.Runtime().ProcessSessionBegin({ leader.SessionId(), true })
                               : app.Runtime().ProcessSessionEnd({ leader.SessionId(), MakeDestination(0) });
    REQUIRE(ended.Succeeded());
    owner = app.Runtime().Sessions().GetSession(leader.SessionId());
    REQUIRE(owner);
    CHECK_FALSE(owner->activeTradeTransaction);
    CHECK_FALSE(entrant->activeTradeTransaction);
    CHECK(entrant->contentParticipation.has_value());
    REQUIRE(ended.terminalTradeCancels.size() == 1);
    CHECK(ended.terminalTradeCancels.front().relationGroupId == trade.relationGroupId);
    CHECK(std::any_of(ended.backendSends.begin(), ended.backendSends.end(), [&trade](const auto& message)
                      {
                          const auto* cancel = std::get_if<bahamut::ipc::TradeCancel>(&message);
                          return cancel && cancel->relationGroupId == trade.relationGroupId;
                      }));
    CHECK(std::none_of(entrant->character->statusEffects.begin(), entrant->character->statusEffects.end(), [](const auto& row)
                       {
                           return row.statusId == comradery;
                       }));
}

TEST_CASE("Guildleve suspended sessions are released after empty field grace", "[map][guildleve][party][continuity][lua][database][map-runtime-content]")
{
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, 10861));
    PrepareGuildlevePartyEntrant(app, member, true, true);
    REQUIRE(app.Runtime().ProcessSessionEnd({ leader.SessionId(), MakeDestination(0) }).Succeeded());
    REQUIRE(app.Runtime().ProcessSessionEnd({ member.SessionId(), MakeDestination(0) }).Succeeded());
    const auto* owner = app.Runtime().Sessions().GetSession(leader.SessionId());
    REQUIRE(owner);
    const auto deadline = owner->contentAreas.front().guildleveReconnectDeadline;
    REQUIRE(deadline != 0);
    app.Runtime().TickContentUpdate(deadline - 1);
    CHECK(app.Runtime().Sessions().Contains(leader.SessionId()));
    CHECK(app.Runtime().Sessions().Contains(member.SessionId()));
    app.Runtime().TickContentUpdate(deadline);
    app.Runtime().TickEventCoroutines(deadline + 1);
    app.Runtime().TickContentUpdate(deadline + 1);
    CHECK_FALSE(app.Runtime().Sessions().Contains(leader.SessionId()));
    CHECK_FALSE(app.Runtime().Sessions().Contains(member.SessionId()));
    CHECK(SavedAttemptState(leader.SessionId(), 10861) == 3U);
    CHECK(SavedAttemptState(member.SessionId(), 10861) == 3U);
}

TEST_CASE("Guildleve suspended sessions are released when participation ends", "[map][guildleve][party][continuity][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    const bool                     suspendOwner = GENERATE(false, true);
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, 10862));
    PrepareGuildlevePartyEntrant(app, member, true, true);
    const auto suspendedId = suspendOwner ? leader.SessionId() : member.SessionId();
    const auto fieldId     = suspendOwner ? member.SessionId() : leader.SessionId();
    REQUIRE(app.Runtime().ProcessSessionEnd({ suspendedId, MakeDestination(0) }).Succeeded());
    const auto targets = app.Runtime().Sessions().GetSession(leader.SessionId())->contentAreas.front().spawnedActors;
    for (const auto& actor : targets)
    {
        if (actor.isBattleNpc && actor.isHostile)
        {
            app.DamageMob(actor.actorId, fieldId, 65535);
            leader.TickContentUpdate();
        }
    }
    ClearReleasedStage(app, leader, leader.SessionId(), fieldId);
    CHECK(SavedAttemptState(leader.SessionId(), 10862) == 2U);
    CHECK(SavedAttemptState(member.SessionId(), 10862) == 2U);
    if (suspendOwner)
    {
        REQUIRE(app.Runtime().Sessions().Contains(leader.SessionId()));
        member.SeedHomePoint(kBloodshoreAetheryteId);
        REQUIRE(ConfirmTeleportCommand(member, true).succeeded);
    }
    leader.TickContentUpdate();
    CHECK_FALSE(app.Runtime().Sessions().Contains(suspendedId));
}

TEST_CASE("Guildleve gather retry for a superseded login is discarded so the suspended session ends", "[map][guildleve][party][continuity][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, 10861));
    PrepareGuildlevePartyEntrant(app, member, true, true);
    auto* entrant = app.Runtime().Sessions().GetSession(member.SessionId());
    REQUIRE(entrant);
    // Its journal rows are gone, so only the ownership refusal can end the retry.
    entrant->pendingGuildleveGatherAction.emplace();
    REQUIRE(app.Runtime().ProcessSessionEnd({ leader.SessionId(), MakeDestination(0) }).Succeeded());
    REQUIRE(app.Runtime().ProcessSessionEnd({ member.SessionId(), MakeDestination(0) }).Succeeded());
    const auto* owner = app.Runtime().Sessions().GetSession(leader.SessionId());
    REQUIRE(owner);
    const auto deadline = owner->contentAreas.front().guildleveReconnectDeadline;
    REQUIRE(deadline != 0);

    bahamut::crypto::CharacterSessionKey newerLogin{};
    newerLogin.fill(0x5A);
    CharacterSessionKeys keys;
    keys.Record(member.SessionId(), newerLogin);
    const ActiveCharacterSessionKeys            active(&keys);
    CountCharacterRowLocks                      database;
    bahamut::db::testing::ScopedDatabaseInstall install(&database);
    REQUIRE(ReadCharacterSessionOwnership(member.SessionId()) == CharacterSessionOwnership::Superseded);

    app.Runtime().TickContentUpdate(deadline);
    app.Runtime().TickEventCoroutines(deadline + 1);
    CHECK_FALSE(entrant->pendingGuildleveGatherAction);
    const auto locksAfterDiscard = database.locks;
    app.Runtime().TickContentUpdate(deadline + 1);
    app.Runtime().TickContentUpdate(deadline + 2);
    CHECK(database.locks == locksAfterDiscard);
    CHECK_FALSE(app.Runtime().Sessions().Contains(member.SessionId()));
}

TEST_CASE("Guildleve solo link loss starts empty field grace", "[map][guildleve][party][continuity][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, 10861));
    auto* owner = app.Runtime().Sessions().GetSession(leader.SessionId());
    REQUIRE(owner);
    const auto startMillis = static_cast<std::uint64_t>(owner->character->regionalGuildleves.front().startTime) * 1000;
    static_cast<void>(app.Runtime().ProcessSessionLinkDead({ leader.SessionId(), true }));
    app.Runtime().TickContentUpdate(startMillis + 1000);
    const auto deadline = owner->contentAreas.front().guildleveReconnectDeadline;
    REQUIRE(deadline != 0);
    app.Runtime().TickContentUpdate(deadline - 1);
    CHECK(owner->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Active);
    app.Runtime().TickContentUpdate(deadline);
    CHECK(owner->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Failed);
    CHECK(SavedAttemptState(leader.SessionId(), 10861) == 3U);
}

TEST_CASE("Guildleve land depletion clears its marker before removal", "[map][guildleve][gathering][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    const auto guildleveId = GENERATE(std::uint16_t{ 3232 }, std::uint16_t{ 3432 });
    CAPTURE(guildleveId);
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      player(app, 0x100);
    const auto                     master  = EnterBloodshoreGuildleve(app, player, guildleveId);
    auto*                          session = app.Runtime().Sessions().GetSession(player.SessionId());
    REQUIRE(session);
    REQUIRE_FALSE(session->contentAreas.empty());
    // A point-search leve counts on its fourth objective row.
    const auto director = std::find_if(session->directors.begin(), session->directors.end(), [master](const auto& row)
                                       {
                                           return row.actorId == master;
                                       });
    REQUIRE(director != session->directors.end());
    REQUIRE(director->guildleve);
    CHECK((director->guildleve->uiState == std::array<std::uint8_t, 4>{ 0, 0, 0, 1 }));
    // The area's result waiter stays parked while the strike timers run beside it.
    REQUIRE(session->backgroundCoroutineWait);
    REQUIRE(session->backgroundCoroutineWait->waitKind == MapCoroutineWaitKind::Signal);
    REQUIRE(session->backgroundCoroutineWait->signalName == "battleComplete");
    const auto areaResultCoroutineId = session->backgroundCoroutineWait->coroutineId;
    const auto source                = std::find_if(session->contentAreas.front().spawnedActors.begin(), session->contentAreas.front().spawnedActors.end(), [](const auto& actor)
                                                    {
                                         return actor.guildleveGatherSource.has_value();
                                                    });
    REQUIRE(source != session->contentAreas.front().spawnedActors.end());
    const auto actorId = source->actorId;
    const auto point   = source->guildleveGatherSource->point;
    REQUIRE((point.commandId == gathering::kCommandMine || point.commandId == gathering::kCommandLog));
    const std::uint32_t toolItemId              = point.classId == gathering::kClassMiner ? 7010001U : 7020001U;
    session->character->activeEquipment.entries = { { 0, 9101, toolItemId, 0 } };
    // Misses exhaust the source without completing the guildleve's objective first.
    app.Runtime().Inventory().SetGatheringDraw([]
                                               {
                                                   return 0.99;
                                               });
    const auto move = BuildPositionUpdatePacket(player.SessionId(), point.posX, point.posY, point.posZ, 0, 2);
    REQUIRE(move);
    REQUIRE(ProcessClientPacket(app.Runtime(), *move).Succeeded());
    REQUIRE(player.StartEvent(player.SessionId(), "talkDefault", 1, actorId, { 0x0f }).succeeded);
    std::vector<std::uint8_t> tail;
    for (const std::int32_t value : { 0, 0, 0, 0, 0x4E26, 0 })
    {
        bahamut::protocol::game::support::AppendLuaInt32(tail, value);
    }
    bahamut::protocol::game::support::AppendLuaNil(tail);
    bahamut::protocol::game::support::AppendLuaInt32(tail, 0xF);
    bahamut::protocol::game::support::AppendLuaActor(tail, actorId);
    bahamut::protocol::game::support::AppendLuaEnd(tail);
    REQUIRE(player.StartEvent(actorId, "commandJudgeMode", 0, kStaticActorIdBase | point.commandId, tail).succeeded);
    REQUIRE(player.UpdateEvent(actorId, std::nullopt, { 0x0f }).succeeded);
    REQUIRE(session->activeLandGatheringSession);
    REQUIRE(player.UpdateEvent(actorId, std::nullopt, { 0x03, 0x0f }).succeeded);
    REQUIRE(player.UpdateEvent(actorId, std::nullopt, { 0x0f }).succeeded);
    REQUIRE(player.UpdateEvent(actorId, std::nullopt, { 0x0f }).succeeded);
    const auto input = [](std::int32_t action)
    {
        std::vector<std::uint8_t> response;
        bahamut::protocol::game::support::AppendLuaInt32(response, action);
        bahamut::protocol::game::support::AppendLuaInt32(response, 50);
        bahamut::protocol::game::support::AppendLuaBoolean(response, true);
        bahamut::protocol::game::support::AppendLuaEnd(response);
        return response;
    };
    bool      removed  = false;
    const int attempts = session->activeLandGatheringSession->AttemptsRemaining();
    for (int strike = 0; strike < attempts; ++strike)
    {
        CAPTURE(strike, attempts);
        // A missed logging strike keeps the aim.
        if (point.commandId != gathering::kCommandLog || strike == 0)
        {
            REQUIRE(player.UpdateEvent(actorId, std::nullopt, input(point.commandId == gathering::kCommandLog ? 22704 : 22701)).succeeded);
            REQUIRE(player.UpdateEvent(actorId, std::nullopt, { 0x0f }).succeeded);
        }
        const auto result = player.UpdateEvent(actorId, std::nullopt, input(point.commandId == gathering::kCommandLog ? 22705 : 22703));
        REQUIRE(result.succeeded);
        REQUIRE(session->activeLandGatheringSession);
        REQUIRE(session->activeLandGatheringSession->AttemptsRemaining() == attempts - strike - 1);
        REQUIRE(session->activeLandGatheringSession->IsTerminal() == (strike == attempts - 1));
        const auto remove = std::find_if(result.clientSends.begin(), result.clientSends.end(), [actorId](const auto& packet)
                                         {
                                             return packet.sourceId == actorId && packet.opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::RemoveActor);
                                         });
        if (remove != result.clientSends.end())
        {
            REQUIRE(remove != result.clientSends.begin());
            const auto& clear = *std::prev(remove);
            CHECK(clear.opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::RunEventFunction));
            CHECK(clear.sourceId == player.SessionId());
            REQUIRE(clear.payload.size() >= 0x4B);
            CHECK(ReadUInt32At(clear.payload, 0) == player.SessionId());
            CHECK(ReadUInt32At(clear.payload, 4) == actorId);
            CHECK(clear.payload[8] == 5);
            const std::string payload(clear.payload.begin(), clear.payload.end());
            CHECK(payload.find("noticeEvent") != std::string::npos);
            CHECK(payload.find("_setMapMarker") != std::string::npos);
            CHECK(clear.payload[0x49] == 0x05);
            CHECK(clear.payload[0x4A] == 0x0F);
            removed = true;
            break;
        }
        REQUIRE(player.UpdateEvent(actorId, std::nullopt, { 0x0f }).succeeded);
        REQUIRE(player.UpdateEvent(actorId, std::nullopt, { 0x0f }).succeeded);
        REQUIRE(player.AdvanceEventTime(5.0).succeeded);
    }
    REQUIRE(removed);
    REQUIRE(session->activeLandGatheringSession);
    CHECK(session->activeLandGatheringSession->NodeHp() == 0);
    CHECK(session->pendingGatheringNodeCompletions.empty());
    CHECK(std::find(session->streamedActorIds.begin(), session->streamedActorIds.end(), actorId) == session->streamedActorIds.end());
    REQUIRE(player.UpdateEvent(actorId, std::nullopt, { 0x0f }).succeeded);
    REQUIRE(player.UpdateEvent(actorId, std::nullopt, { 0x0f }).succeeded);
    REQUIRE(player.AdvanceEventTime(5.0).succeeded);
    REQUIRE(player.UpdateEvent(actorId, std::nullopt, { 0x0f }).succeeded);
    CHECK_FALSE(session->activeLandGatheringSession);
    CHECK_FALSE(session->timedCoroutineWait);
    REQUIRE(session->backgroundCoroutineWait);
    CHECK(session->backgroundCoroutineWait->coroutineId == areaResultCoroutineId);
    CHECK(session->backgroundCoroutineWait->signalName == "battleComplete");
}

TEST_CASE("Guildleve Fieldcraft reserves gathering sources per party member", "[map][guildleve][party][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    enum class SharedExit
    {
        Retry,
        OwnerEnd,
        Superseded
    };
    const bool eligible    = GENERATE(false, true);
    const auto sharedExit  = GENERATE(SharedExit::Retry, SharedExit::OwnerEnd, SharedExit::Superseded);
    const auto guildleveId = GENERATE(std::uint16_t{ 3232 }, std::uint16_t{ 3235 });
    INFO("guildleveId=" << guildleveId << " eligible=" << eligible << " sharedExit=" << static_cast<int>(sharedExit));
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    app.Runtime().Inventory().SetGatheringDraw([]
                                               {
                                                   return 0.0;
                                               });
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, guildleveId));
    PrepareGuildlevePartyEntrant(app, member, eligible, true);
    auto* owner   = app.Runtime().Sessions().GetSession(leader.SessionId());
    auto* entrant = app.Runtime().Sessions().GetSession(member.SessionId());
    REQUIRE(owner);
    REQUIRE(entrant);
    REQUIRE(entrant->contentParticipation.has_value());
    CHECK(owner->contentAreas.front().participants.size() == 1);
    CHECK(member.CurrentPrivateAreaType() == 0);
    if (eligible)
    {
        REQUIRE_FALSE(entrant->character->regionalGuildleves.empty());
        CHECK(entrant->character->regionalGuildleves.front().state == bahamut::map::CharacterRegionalGuildleve::AttemptState::Active);
        CHECK(SavedAttemptState(member.SessionId(), guildleveId) == 1U);
    }
    REQUIRE_FALSE(entrant->guildleveGatherSources.empty());
    const auto reserved = entrant->guildleveGatherSources.front();
    const auto source   = std::find_if(owner->contentAreas.front().spawnedActors.begin(), owner->contentAreas.front().spawnedActors.end(), [&reserved](const auto& actor)
                                       {
                                         return actor.actorId == reserved.actorId;
                                       });
    REQUIRE(source != owner->contentAreas.front().spawnedActors.end());
    REQUIRE(source->guildleveGatherSource);
    REQUIRE(reserved.guildleveGatherSource);
    CHECK(&*source->guildleveGatherSource != &*reserved.guildleveGatherSource);
    CHECK(reserved.guildleveGatherSource->attemptCount == (eligible ? entrant->character->regionalGuildleves.front().attemptCount : 0));
    CHECK(reserved.guildleveGatherSource->masterGeneration != 0);
    const auto aim    = reserved.guildleveGatherSource->aimSlot;
    const auto seeded = owner->character->regionalGuildleves.front();
    REQUIRE(seeded.aimTargets[aim] == 3);
    for (auto* participant : { &leader, &member })
    {
        const auto& point = reserved.guildleveGatherSource->point;
        const auto  move  = BuildPositionUpdatePacket(participant->SessionId(), point.posX, point.posY, point.posZ, 0, 2);
        REQUIRE(move);
        REQUIRE(ProcessClientPacket(app.Runtime(), *move).Succeeded());
        REQUIRE(participant->StartEvent(participant->SessionId(), "talkDefault", 1, reserved.actorId, { 0x0f }).succeeded);
        const auto* live = app.Runtime().Sessions().GetSession(participant->SessionId());
        REQUIRE(live);
        REQUIRE(live->pendingLandGatheringSource);
        CHECK(live->pendingLandGatheringSource->actorId == reserved.actorId);
    }
    REQUIRE(owner->pendingLandGatheringSource);
    REQUIRE(entrant->pendingLandGatheringSource);
    auto beginGathering = [&](bahamut::test::TestPlayer& participant)
    {
        auto* live = app.Runtime().Sessions().GetSession(participant.SessionId());
        REQUIRE(live);
        live->character->activeEquipment.entries = { { 0, 9101, 7010001, 0 } };
        auto& parameters                         = live->character->parameters;
        parameters.output = parameters.gathering = parameters.perception = 65535;
        parameters.strength = parameters.vitality = parameters.dexterity = parameters.intelligence = parameters.mind = parameters.piety = 65535;
        // The client echoes the commandJudgeMode kick, which carries the selected source ninth.
        std::vector<std::uint8_t> tail;
        for (const std::int32_t value : { 0, 0, 0, 0, 0x4E26, 0 })
        {
            bahamut::protocol::game::support::AppendLuaInt32(tail, value);
        }
        bahamut::protocol::game::support::AppendLuaNil(tail);
        bahamut::protocol::game::support::AppendLuaInt32(tail, 0xF);
        bahamut::protocol::game::support::AppendLuaActor(tail, reserved.actorId);
        bahamut::protocol::game::support::AppendLuaEnd(tail);
        const auto commandActor = bahamut::map::kStaticActorIdBase | reserved.guildleveGatherSource->point.commandId;
        REQUIRE(participant.StartEvent(reserved.actorId, "commandJudgeMode", 0, commandActor, tail).succeeded);
        REQUIRE(participant.UpdateEvent(reserved.actorId, std::nullopt, { 0x0f }).succeeded);
    };
    beginGathering(leader);
    REQUIRE(owner->activeLandGatheringSession);
    REQUIRE(owner->contentAreas.front().guildleveGatherReservations.contains(reserved.actorId));
    CHECK(owner->contentAreas.front().guildleveGatherReservations.at(reserved.actorId) == leader.SessionId());
    beginGathering(member);
    CHECK_FALSE(entrant->activeLandGatheringSession);
    CHECK(owner->contentAreas.front().guildleveGatherReservations.at(reserved.actorId) == leader.SessionId());
    REQUIRE(app.Runtime().EndCurrentEvent(leader.SessionId()).Succeeded());
    CHECK_FALSE(owner->activeLandGatheringSession);
    CHECK_FALSE(owner->contentAreas.front().guildleveGatherReservations.contains(reserved.actorId));
    REQUIRE(leader.StartEvent(leader.SessionId(), "talkDefault", 1, reserved.actorId, { 0x0f }).succeeded);
    beginGathering(leader);
    REQUIRE(owner->activeLandGatheringSession);
    REQUIRE(owner->contentAreas.front().guildleveGatherReservations.at(reserved.actorId) == leader.SessionId());
    static_cast<void>(app.Runtime().ProcessSessionLinkDead({ leader.SessionId(), true }));
    CHECK_FALSE(owner->contentAreas.front().guildleveGatherReservations.contains(reserved.actorId));
    REQUIRE(member.StartEvent(member.SessionId(), "talkDefault", 1, reserved.actorId, { 0x0f }).succeeded);
    beginGathering(member);
    REQUIRE(entrant->activeLandGatheringSession);
    CHECK(owner->contentAreas.front().guildleveGatherReservations.at(reserved.actorId) == member.SessionId());
    static_cast<void>(app.Runtime().ProcessSessionLinkDead({ leader.SessionId(), false }));
    CHECK_FALSE(owner->activeLandGatheringSession);
    CHECK_FALSE(owner->pendingLandGatheringSource);
    CHECK(owner->contentAreas.front().guildleveGatherReservations.at(reserved.actorId) == member.SessionId());
    CHECK(owner->character->regionalGuildleves.front().state == bahamut::map::CharacterRegionalGuildleve::AttemptState::Active);

    const auto landInput = [](std::int32_t action)
    {
        std::vector<std::uint8_t> response;
        bahamut::protocol::game::support::AppendLuaInt32(response, action);
        bahamut::protocol::game::support::AppendLuaInt32(response, 50);
        bahamut::protocol::game::support::AppendLuaBoolean(response, true);
        bahamut::protocol::game::support::AppendLuaEnd(response);
        return response;
    };
    const auto classId     = entrant->character->parameters.mainSkill;
    const auto beforeExp   = entrant->character->classExperience.GetExperienceForClassId(classId).value_or(0);
    auto       firstGather = seeded.aimCurrent;
    ++firstGather[aim];
    RefuseSharedGatherSave database;
    {
        bahamut::db::testing::ScopedDatabaseInstall install(&database);
        for (int strike = 0; strike < 2; ++strike)
        {
            CAPTURE(strike);
            if (strike != 0)
            {
                REQUIRE(database.armed);
                REQUIRE(database.refusals == 0);
                REQUIRE(owner->character->regionalGuildleves.front().aimCurrent == firstGather);
                REQUIRE_FALSE(entrant->pendingGuildleveGatherAction);
                REQUIRE(member.StartEvent(member.SessionId(), "talkDefault", 1, reserved.actorId, { 0x0f }).succeeded);
                beginGathering(member);
                REQUIRE(entrant->activeLandGatheringSession);
            }
            REQUIRE(member.UpdateEvent(reserved.actorId, std::nullopt, { 0x03, 0x0f }).succeeded);
            REQUIRE(member.UpdateEvent(reserved.actorId, std::nullopt, { 0x0f }).succeeded);
            REQUIRE(member.UpdateEvent(reserved.actorId, std::nullopt, { 0x0f }).succeeded);
            const auto beginInput  = reserved.guildleveGatherSource->point.commandId == gathering::kCommandLog ? 22704 : 22701;
            const auto strikeInput = reserved.guildleveGatherSource->point.commandId == gathering::kCommandLog ? 22705 : 22703;
            const auto cancelInput = reserved.guildleveGatherSource->point.commandId == gathering::kCommandLog ? 22706 : 22702;
            REQUIRE(member.UpdateEvent(reserved.actorId, std::nullopt, landInput(beginInput)).succeeded);
            REQUIRE(member.UpdateEvent(reserved.actorId, std::nullopt, { 0x0f }).succeeded);
            REQUIRE(member.UpdateEvent(reserved.actorId, std::nullopt, landInput(strikeInput)).succeeded);
            if (entrant->currentEventOwner != 0)
            {
                REQUIRE(member.UpdateEvent(reserved.actorId, std::nullopt, { 0x0f }).succeeded);
            }
            if (entrant->currentEventOwner != 0)
            {
                REQUIRE(member.UpdateEvent(reserved.actorId, std::nullopt, { 0x0f }).succeeded);
            }
            REQUIRE(member.AdvanceEventTime(5.0).succeeded);
            if (entrant->currentEventOwner != 0)
            {
                REQUIRE(member.UpdateEvent(reserved.actorId, std::nullopt, landInput(cancelInput)).succeeded);
                if (entrant->currentEventOwner != 0)
                {
                    REQUIRE(member.UpdateEvent(reserved.actorId, std::nullopt, { 0x0f }).succeeded);
                }
            }
            REQUIRE(entrant->currentEventOwner == 0);
            CHECK_FALSE(entrant->activeLandGatheringSession);
            CHECK_FALSE(owner->contentAreas.front().guildleveGatherReservations.contains(reserved.actorId));
        }
        REQUIRE(database.refusals != 0);
        CHECK(entrant->contentAreas.empty());
        CHECK(entrant->pendingGuildleveGatherAction.has_value() == eligible);
        CHECK(entrant->pendingGuildleveHelperGather.has_value() == !eligible);
        CHECK(owner->character->regionalGuildleves.front().aimCurrent == firstGather);
        const auto awarded = LoadCharacterCore(member.SessionId());
        REQUIRE(awarded.Succeeded());
        const auto afterExp = awarded.character->classExperience.GetExperienceForClassId(classId).value_or(0);
        CHECK(afterExp > beforeExp);
        if (eligible)
        {
            std::vector<GuildleveGatherAction> receipts;
            REQUIRE(ReadGuildleveGatherActionsInCurrentTransaction(member.SessionId(), guildleveId, seeded.attemptCount, receipts).Succeeded());
            REQUIRE(receipts.size() == 2);
            CHECK(receipts.front().aimSlot == aim);
        }
        if (sharedExit != SharedExit::Retry)
        {
            if (sharedExit == SharedExit::OwnerEnd)
            {
                REQUIRE(app.Runtime().ProcessSessionEnd({ leader.SessionId(), MakeDestination(150) }).Succeeded());
                REQUIRE_FALSE(app.Runtime().Sessions().Contains(leader.SessionId()));
            }
            else
            {
                ++owner->character->regionalGuildleves.front().attemptCount;
            }
            member.TickContentUpdate();
            CHECK_FALSE(entrant->contentParticipation);
            CHECK_FALSE(entrant->pendingGuildleveGatherAction);
            CHECK_FALSE(entrant->pendingGuildleveHelperGather);
            CHECK_FALSE(entrant->guildleveItemReloadPending);
            CHECK(entrant->character->classExperience.GetExperienceForClassId(classId).value_or(0) == afterExp);
            const auto settled = LoadCharacterCore(member.SessionId());
            REQUIRE(settled.Succeeded());
            CHECK(settled.character->classExperience.GetExperienceForClassId(classId).value_or(0) == afterExp);
            const auto shared = LoadCharacterCore(leader.SessionId());
            REQUIRE(shared.Succeeded());
            CHECK(shared.character->regionalGuildleves.front().aimCurrent == firstGather);
            if (eligible)
            {
                CHECK(SavedAttemptState(member.SessionId(), guildleveId) == 3U);
            }
            app.TrackRuntimeItemIdsForCleanup(member.SessionId());
            return;
        }
        // Another participant saves progress while this member's shared save is held.
        database.armed = false;
        auto advanced  = owner->character->regionalGuildleves.front();
        ++advanced.aimCurrent[aim];
        REQUIRE(SaveRegionalGuildleve(leader.SessionId(), advanced).Succeeded());
        owner->character->regionalGuildleves.front() = advanced;
        const auto master                            = std::find_if(owner->directors.begin(), owner->directors.end(), [](const auto& director)
                                                                    {
                                             return director.isOwned && director.guildleve.has_value();
                                                                    });
        REQUIRE(master != owner->directors.end());
        master->guildleve->terminalRetryAtMillis = UINT64_MAX;
        leader.TickContentUpdate();
        CHECK_FALSE(entrant->pendingGuildleveGatherAction);
        CHECK_FALSE(entrant->guildleveItemReloadPending);
        CHECK((eligible || entrant->pendingGuildleveHelperGather->settled));
        CHECK(owner->character->regionalGuildleves.front().aimCurrent == seeded.aimTargets);
        CHECK(master->guildleve->terminalRetryAtMillis == 0);
        leader.TickContentUpdate();
        leader.TickEventCoroutines(1000);
        leader.TickContentUpdate();
        CHECK(owner->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Completed);
        if (eligible)
        {
            CHECK(entrant->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Completed);
            CHECK(SavedAttemptState(member.SessionId(), guildleveId) == 2U);
        }
        // Completion pays a linked member its own reward and any other member the helper share.
        const auto completedExp = afterExp + (eligible ? entrant->character->regionalGuildleves.front().rewardExp : HelperShareExp(*owner));
        const auto retried      = LoadCharacterCore(member.SessionId());
        REQUIRE(retried.Succeeded());
        CHECK(retried.character->classExperience.GetExperienceForClassId(classId).value_or(0) == completedExp);
        CHECK(entrant->character->classExperience.GetExperienceForClassId(classId).value_or(0) == completedExp);
    }
    app.TrackRuntimeItemIdsForCleanup(member.SessionId());
}

TEST_CASE("Guildleve Fieldcraft native party gathers interleave across receipt retry", "[map][guildleve][party][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    enum class PendingProgress
    {
        SharedSave,
        OwnerReceipt,
        TimedOutOwnerReceipt
    };
    const auto guildleveId     = GENERATE(std::uint16_t{ 3232 }, std::uint16_t{ 3235 });
    const auto pendingProgress = GENERATE(PendingProgress::SharedSave, PendingProgress::OwnerReceipt, PendingProgress::TimedOutOwnerReceipt);
    const bool unresolvedOwner = pendingProgress != PendingProgress::SharedSave;
    INFO("guildleveId=" << guildleveId << " pendingProgress=" << static_cast<int>(pendingProgress));
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    bahamut::test::TestPlayer      helper(app, 0x102);
    app.Runtime().Inventory().SetGatheringDraw([]
                                               {
                                                   return 0.0;
                                               });
    const auto masterId = EnterBloodshoreGuildleve(app, leader, guildleveId);
    PrepareGuildlevePartyEntrant(app, member, true, true);
    PrepareGuildlevePartyEntrant(app, helper, false, true);
    auto* owner   = app.Runtime().Sessions().GetSession(leader.SessionId());
    auto* entrant = app.Runtime().Sessions().GetSession(member.SessionId());
    auto* guest   = app.Runtime().Sessions().GetSession(helper.SessionId());
    REQUIRE(owner);
    REQUIRE(entrant);
    REQUIRE(guest);
    REQUIRE(owner->contentAreas.front().participants.size() == 2);
    REQUIRE(entrant->contentParticipation);
    REQUIRE(guest->contentParticipation);
    REQUIRE_FALSE(entrant->guildleveGatherSources.empty());
    const auto reserved = entrant->guildleveGatherSources.front();
    REQUIRE(reserved.guildleveGatherSource);
    const auto& point  = reserved.guildleveGatherSource->point;
    const auto  aim    = reserved.guildleveGatherSource->aimSlot;
    const auto  seeded = owner->character->regionalGuildleves.front();
    REQUIRE(seeded.aimTargets[aim] == 3);
    REQUIRE(seeded.aimCurrent[aim] == 0);
    constexpr std::uint32_t kProspectV      = 29835;
    const auto              hasLevelCommand = [](const CharacterHotbar& hotbar)
    {
        return std::any_of(hotbar.entries.begin(), hotbar.entries.end(), [](const auto& entry)
                           {
                               return entry.commandId == kProspectV;
                           });
    };
    const auto growth = bahamut::tests::harness::MakeTestLevelGrowth();
    if (unresolvedOwner)
    {
        app.Runtime().SetLevelGrowth(growth);
        app.Runtime().SetCommandAcquisition(LoadCommandAcquisition());
        REQUIRE(point.classId == gathering::kClassMiner);
        entrant->character->parameters.mainSkillLevel = 29;
        const auto classId                            = entrant->character->parameters.mainSkill;
        REQUIRE(entrant->character->classLevels.SetLevelForClassId(classId, 29));
        REQUIRE(entrant->character->classExperience.SetExperienceForClassId(classId, growth.ForLevel(29)->expToNext - 1));
        REQUIRE_FALSE(hasLevelCommand(entrant->character->hotbar));
    }
    const std::array             players{ &leader, &member, &helper };
    std::array<std::uint32_t, 3> expectedExp{};
    for (std::size_t index = 0; index < players.size(); ++index)
    {
        auto* live = app.Runtime().Sessions().GetSession(players[index]->SessionId());
        REQUIRE(live);
        live->character->activeEquipment.entries = { { 0, 9101, 7010001, 0 } };
        auto& parameters                         = live->character->parameters;
        parameters.output = parameters.gathering = parameters.perception = 65535;
        parameters.strength = parameters.vitality = parameters.dexterity = parameters.intelligence = parameters.mind = parameters.piety = 65535;

        expectedExp[index] = live->character->classExperience.GetExperienceForClassId(parameters.mainSkill).value_or(0);
        const auto move    = BuildPositionUpdatePacket(players[index]->SessionId(), point.posX, point.posY, point.posZ, 0, 2);
        REQUIRE(move);
        REQUIRE(ProcessClientPacket(app.Runtime(), *move).Succeeded());
    }
    const auto checkExperience = [&]
    {
        for (std::size_t index = 0; index < players.size(); ++index)
        {
            const auto* live = app.Runtime().Sessions().GetSession(players[index]->SessionId());
            REQUIRE(live);
            const auto classId = live->character->parameters.mainSkill;
            const auto saved   = LoadCharacterCore(players[index]->SessionId());
            REQUIRE(saved.Succeeded());
            CHECK(saved.character->classExperience.GetExperienceForClassId(classId) == expectedExp[index]);
            if (!live->pendingGuildleveGatherAction)
            {
                CHECK(live->character->classExperience.GetExperienceForClassId(classId) == expectedExp[index]);
                if (index < 2)
                {
                    REQUIRE_FALSE(saved.character->regionalGuildleves.empty());
                    CHECK(saved.character->regionalGuildleves.front().aimCurrent == live->character->regionalGuildleves.front().aimCurrent);
                }
            }
        }
    };
    const auto landInput = [](std::int32_t action)
    {
        std::vector<std::uint8_t> response;
        bahamut::protocol::game::support::AppendLuaInt32(response, action);
        bahamut::protocol::game::support::AppendLuaInt32(response, 50);
        bahamut::protocol::game::support::AppendLuaBoolean(response, true);
        bahamut::protocol::game::support::AppendLuaEnd(response);
        return response;
    };
    const auto gatherOnce = [&](std::size_t index, bool check = true)
    {
        CAPTURE(index);
        auto& player = *players[index];
        auto* live   = app.Runtime().Sessions().GetSession(player.SessionId());
        REQUIRE(live);
        REQUIRE_FALSE(live->pendingGuildleveGatherAction);
        REQUIRE(live->character->parameters.mainSkill == point.classId);
        REQUIRE(live->character->classLevels.GetLevelForClassId(point.classId).value_or(0) >= point.minLevel);
        const auto level = live->character->parameters.mainSkillLevel;
        expectedExp[index] += static_cast<std::uint32_t>(gathering::GatheringExperienceBalance::Experience(level, point.grade));
        if (unresolvedOwner && index == 1)
        {
            expectedExp[index] = static_cast<std::uint32_t>(LevelUpIfThresholdCrossed(static_cast<std::int16_t>(level), static_cast<std::int32_t>(expectedExp[index]), growth).skillPoint);
        }
        REQUIRE(player.StartEvent(player.SessionId(), "talkDefault", 1, reserved.actorId, { 0x0f }).succeeded);
        REQUIRE(live->pendingLandGatheringSource);
        // The client echoes the commandJudgeMode kick, which carries the selected source ninth.
        std::vector<std::uint8_t> tail;
        for (const std::int32_t value : { 0, 0, 0, 0, 0x4E26, 0 })
        {
            bahamut::protocol::game::support::AppendLuaInt32(tail, value);
        }
        bahamut::protocol::game::support::AppendLuaNil(tail);
        bahamut::protocol::game::support::AppendLuaInt32(tail, 0xF);
        bahamut::protocol::game::support::AppendLuaActor(tail, reserved.actorId);
        bahamut::protocol::game::support::AppendLuaEnd(tail);
        const auto commandActor = kStaticActorIdBase | point.commandId;
        REQUIRE(player.StartEvent(reserved.actorId, "commandJudgeMode", 0, commandActor, tail).succeeded);
        REQUIRE(player.UpdateEvent(reserved.actorId, std::nullopt, { 0x0f }).succeeded);
        REQUIRE(live->activeLandGatheringSession);
        REQUIRE(player.UpdateEvent(reserved.actorId, std::nullopt, { 0x03, 0x0f }).succeeded);
        REQUIRE(player.UpdateEvent(reserved.actorId, std::nullopt, { 0x0f }).succeeded);
        REQUIRE(player.UpdateEvent(reserved.actorId, std::nullopt, { 0x0f }).succeeded);
        const auto beginInput  = point.commandId == gathering::kCommandLog ? 22704 : 22701;
        const auto strikeInput = point.commandId == gathering::kCommandLog ? 22705 : 22703;
        const auto cancelInput = point.commandId == gathering::kCommandLog ? 22706 : 22702;
        REQUIRE(player.UpdateEvent(reserved.actorId, std::nullopt, landInput(beginInput)).succeeded);
        REQUIRE(player.UpdateEvent(reserved.actorId, std::nullopt, { 0x0f }).succeeded);
        REQUIRE(player.UpdateEvent(reserved.actorId, std::nullopt, landInput(strikeInput)).succeeded);
        for (int reply = 0; reply < 2 && live->currentEventOwner != 0; ++reply)
        {
            REQUIRE(player.UpdateEvent(reserved.actorId, std::nullopt, { 0x0f }).succeeded);
        }
        REQUIRE(player.AdvanceEventTime(5.0).succeeded);
        if (live->currentEventOwner != 0)
        {
            REQUIRE(player.UpdateEvent(reserved.actorId, std::nullopt, landInput(cancelInput)).succeeded);
            if (live->currentEventOwner != 0)
            {
                REQUIRE(player.UpdateEvent(reserved.actorId, std::nullopt, { 0x0f }).succeeded);
            }
        }
        CHECK(live->currentEventOwner == 0);
        CHECK_FALSE(live->activeLandGatheringSession);
        CHECK_FALSE(owner->contentAreas.front().guildleveGatherReservations.contains(reserved.actorId));
        if (check)
        {
            checkExperience();
        }
    };
    if (pendingProgress == PendingProgress::SharedSave && guildleveId == 3232)
    {
        bool       handledReceiptRegression = false;
        const auto ownerMaster              = [&]() -> MapDirectorState::Guildleve&
        {
            const auto master = std::find_if(owner->directors.begin(), owner->directors.end(), [masterId](const auto& director)
                                             {
                                                 return director.actorId == masterId;
                                             });
            REQUIRE(master != owner->directors.end());
            REQUIRE(master->guildleve);
            return *master->guildleve;
        };
        const auto holdMemberReceipt = [&](RefuseSharedGatherSave& database, bool helperOnly)
        {
            database.armed               = true;
            database.blockAfterFirstSave = false;
            gatherOnce(helperOnly ? 2 : 1, false);
            if (helperOnly)
            {
                REQUIRE(guest->pendingGuildleveHelperGather);
                REQUIRE_FALSE(guest->pendingGuildleveHelperGather->settled);
            }
            else
            {
                REQUIRE(entrant->pendingGuildleveGatherAction);
            }
            // Isolate receipt reconciliation from the normal participant projection.
            owner->contentAreas.front().warpComplete = false;
            database.armed                           = false;
        };
        const auto checkSettled = [&](bool helperOnly)
        {
            if (helperOnly)
            {
                REQUIRE(guest->pendingGuildleveHelperGather);
                CHECK(guest->pendingGuildleveHelperGather->settled);
            }
            else
            {
                CHECK_FALSE(entrant->pendingGuildleveGatherAction);
                CHECK_FALSE(entrant->guildleveItemReloadPending);
                const auto mirror = std::find_if(entrant->directors.begin(), entrant->directors.end(), [masterId](const auto& director)
                                                 {
                                                     return director.actorId == masterId;
                                                 });
                REQUIRE(mirror != entrant->directors.end());
                REQUIRE(mirror->guildleve);
                CHECK(mirror->guildleve->aimNumNow == owner->character->regionalGuildleves.front().aimCurrent);
            }
        };
        const auto cleanupItems = [&]
        {
            for (auto* player : players)
            {
                app.TrackRuntimeItemIdsForCleanup(player->SessionId());
            }
        };
        SECTION("Member and helper receipts preserve pending terminal journals")
        {
            handledReceiptRegression = true;
            const bool helperOnly    = GENERATE(false, true);
            const bool completed     = GENERATE(false, true);
            CAPTURE(helperOnly, completed);
            RefuseSharedGatherSave                      database;
            bahamut::db::testing::ScopedDatabaseInstall install(&database);
            holdMemberReceipt(database, helperOnly);
            auto& shared      = owner->character->regionalGuildleves.front();
            shared.aimCurrent = shared.aimTargets;
            if (!completed)
            {
                --shared.aimCurrent[aim];
            }
            REQUIRE(SaveRegionalGuildleve(leader.SessionId(), shared).Succeeded());
            auto terminal = shared;
            terminal.SetAttemptState(completed ? CharacterRegionalGuildleve::AttemptState::Completed : CharacterRegionalGuildleve::AttemptState::Failed);
            terminal.startTime                   = 0;
            terminal.completionTime              = seeded.startTime + 1;
            ownerMaster().pendingTerminalJournal = terminal;
            ownerMaster().terminalRetryAtMillis  = std::numeric_limits<std::uint64_t>::max();
            leader.TickContentUpdate();
            checkSettled(helperOnly);
            REQUIRE(ownerMaster().pendingTerminalJournal);
            CHECK(ownerMaster().pendingTerminalJournal->state == terminal.state);
            CHECK(ownerMaster().pendingTerminalJournal->completionTime == terminal.completionTime);
            CHECK(ownerMaster().pendingTerminalJournal->aimCurrent == terminal.aimCurrent);
            CHECK(ownerMaster().terminalRetryAtMillis == std::numeric_limits<std::uint64_t>::max());
            CHECK(shared.aimCurrent == shared.aimTargets);
        }
        SECTION("Only new progress in a started phase schedules gather completion")
        {
            handledReceiptRegression = true;
            const bool helperOnly    = GENERATE(false, true);
            const bool atCap         = GENERATE(false, true);
            CAPTURE(helperOnly, atCap);
            RefuseSharedGatherSave                      database;
            bahamut::db::testing::ScopedDatabaseInstall install(&database);
            holdMemberReceipt(database, helperOnly);
            auto& shared      = owner->character->regionalGuildleves.front();
            shared.aimCurrent = shared.aimTargets;
            if (!atCap)
            {
                --shared.aimCurrent[aim];
                ownerMaster().phase = MapDirectorState::Guildleve::Phase::Failed;
            }
            REQUIRE(SaveRegionalGuildleve(leader.SessionId(), shared).Succeeded());
            leader.TickContentUpdate();
            checkSettled(helperOnly);
            CHECK(shared.aimCurrent == shared.aimTargets);
            CHECK_FALSE(ownerMaster().pendingTerminalJournal);
        }
        SECTION("Terminal shared gather receipts settle without owner saves")
        {
            handledReceiptRegression = true;
            const bool helperOnly    = GENERATE(false, true);
            const bool completed     = GENERATE(false, true);
            CAPTURE(helperOnly, completed);
            RefuseSharedGatherSave                      database;
            bahamut::db::testing::ScopedDatabaseInstall install(&database);
            holdMemberReceipt(database, helperOnly);
            // Terminal saves keep their aims, so fill the active row first.
            auto terminal       = owner->character->regionalGuildleves.front();
            terminal.aimCurrent = terminal.aimTargets;
            REQUIRE(SaveRegionalGuildleve(leader.SessionId(), terminal).Succeeded());
            terminal.SetAttemptState(completed ? CharacterRegionalGuildleve::AttemptState::Completed : CharacterRegionalGuildleve::AttemptState::Failed);
            terminal.startTime      = 0;
            terminal.completionTime = seeded.startTime + 1;
            REQUIRE(SaveRegionalGuildleve(leader.SessionId(), terminal).Succeeded());
            owner->character->regionalGuildleves.front() = terminal;
            ownerMaster().phase                          = completed ? MapDirectorState::Guildleve::Phase::Completed : MapDirectorState::Guildleve::Phase::Failed;
            const auto ownerAim                          = ownerMaster().aimNumNow;
            const auto ownerSends                        = owner->pendingClientSends.size();
            const auto ownerSaves                        = database.ownerSaveAttempts;
            const auto refusals                          = database.refusals;
            database.refuseOwnerSaves                    = true;
            owner->guildleveGatherSaving                 = true;
            for (int retry = 0; retry < 2; ++retry)
            {
                leader.TickContentUpdate();
                checkSettled(helperOnly);
            }
            CHECK(database.ownerSaveAttempts == ownerSaves);
            CHECK(database.refusals == refusals);
            CHECK(owner->guildleveGatherSaving);
            CHECK(ownerMaster().aimNumNow == ownerAim);
            CHECK(owner->pendingClientSends.size() == ownerSends);
            const auto saved = LoadCharacterCore(leader.SessionId());
            REQUIRE(saved.Succeeded());
            const auto& row = saved.character->regionalGuildleves.front();
            CHECK(row.state == terminal.state);
            CHECK(row.aimCurrent == terminal.aimCurrent);
            CHECK(row.completionTime == terminal.completionTime);
            owner->guildleveGatherSaving = false;
        }
        SECTION("An older owner receipt does not fence a new shared attempt")
        {
            handledReceiptRegression = true;
            const bool helperOnly    = GENERATE(false, true);
            CAPTURE(helperOnly);
            HoldOwnerGatherReceipt                      database;
            bahamut::db::testing::ScopedDatabaseInstall install(&database);
            gatherOnce(0, false);
            REQUIRE(owner->pendingGuildleveGatherAction);
            gatherOnce(helperOnly ? 2 : 1, false);
            if (helperOnly)
            {
                REQUIRE(guest->pendingGuildleveHelperGather);
                REQUIRE_FALSE(guest->pendingGuildleveHelperGather->settled);
            }
            else
            {
                REQUIRE(entrant->pendingGuildleveGatherAction);
            }
            // Saves refuse an attempt change, so stamp the newer attempt directly.
            auto& shared = owner->character->regionalGuildleves.front();
            ++shared.attemptCount;
            REQUIRE(bahamut::db::PreparedStmt("UPDATE chara_quest_guildleve_regional SET attempt_count=? WHERE character_id=? AND guildleve_id=?", shared.attemptCount, leader.SessionId(), shared.guildleveId));
            owner->contentAreas.front().guildleveAttemptCount = shared.attemptCount;
            owner->contentAreas.front().warpComplete          = false;
            ownerMaster().attemptCount                        = shared.attemptCount;
            if (helperOnly)
            {
                guest->pendingGuildleveHelperGather->attemptCount = shared.attemptCount;
            }
            database.hold = false;
            leader.TickContentUpdate();
            checkSettled(helperOnly);
            REQUIRE(owner->pendingGuildleveGatherAction);
            CHECK(owner->pendingGuildleveGatherAction->update.journal.attemptCount < shared.attemptCount);
            CHECK(shared.aimCurrent[aim] == 1);
        }
        SECTION("Interleaved receipts retain their existing retry behavior")
        {
        }
        if (handledReceiptRegression)
        {
            cleanupItems();
            return;
        }
    }
    if (unresolvedOwner)
    {
        HoldOwnerGatherReceipt database;
        {
            bahamut::db::testing::ScopedDatabaseInstall install(&database);
            gatherOnce(0, false);
            REQUIRE(database.lostReply);
            REQUIRE(database.refusals != 0);
            REQUIRE(owner->pendingGuildleveGatherAction);
            CHECK(owner->character->regionalGuildleves.front().aimCurrent == seeded.aimCurrent);
            const auto saved = LoadCharacterCore(leader.SessionId());
            REQUIRE(saved.Succeeded());
            auto first = seeded.aimCurrent;
            ++first[aim];
            CHECK(saved.character->regionalGuildleves.front().aimCurrent == first);

            gatherOnce(2, false);
            REQUIRE(guest->pendingGuildleveHelperGather);
            CHECK_FALSE(guest->pendingGuildleveHelperGather->settled);
            gatherOnce(1, false);
            REQUIRE(entrant->pendingGuildleveGatherAction);
            CHECK(entrant->character->classLevels.GetLevelForClassId(entrant->character->parameters.mainSkill) == 29);
            CHECK_FALSE(hasLevelCommand(entrant->character->hotbar));
            CHECK(entrant->character->regionalGuildleves.front().aimCurrent == seeded.aimCurrent);
            const auto memberAward = LoadCharacterCore(member.SessionId());
            REQUIRE(memberAward.Succeeded());
            REQUIRE(hasLevelCommand(memberAward.character->hotbar));
            CHECK(memberAward.character->classLevels.GetLevelForClassId(entrant->character->parameters.mainSkill) == 30);
            const auto placed = std::find_if(memberAward.character->hotbar.entries.begin(), memberAward.character->hotbar.entries.end(), [](const auto& entry)
                                             {
                                                 return entry.commandId == kProspectV;
                                             });
            REQUIRE(placed != memberAward.character->hotbar.entries.end());
            const auto propertyId = bahamut::hash::MurmurHash2("charaWork.command[" + std::to_string(memberAward.character->hotbar.commandBorder + placed->hotbarSlot) + "]");
            // Gather reconciliation queues the member's sends on its session until the next request result.
            const auto placementCount = [&]()
            {
                std::size_t count  = 0;
                const auto  queued = std::exchange(entrant->pendingClientSends, {});
                for (const auto& packet : queued)
                {
                    if (packet.header.sourceId != entrant->ActorId() || !HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorProperty) || packet.payload.empty())
                    {
                        continue;
                    }
                    // Same walk as FindProperty; sizes at or above 0x60 end the property run.
                    std::size_t offset = 1;
                    while (offset < packet.payload.size() && offset <= packet.payload[0])
                    {
                        const auto size = packet.payload[offset];
                        if (size >= 0x60 || offset + 1 + sizeof(std::uint32_t) + size > packet.payload.size())
                        {
                            break;
                        }
                        offset += 1;
                        const auto id = ReadUInt32At(packet.payload, offset);
                        offset += sizeof(std::uint32_t);
                        if (id == propertyId && size == sizeof(std::uint32_t) && ReadUInt32At(packet.payload, offset) == placed->PackedCommand())
                        {
                            ++count;
                        }
                        offset += size;
                    }
                }
                return count;
            };
            CHECK(placementCount() == 0);
            CHECK(owner->character->regionalGuildleves.front().aimCurrent == seeded.aimCurrent);
            const auto held = LoadCharacterCore(leader.SessionId());
            REQUIRE(held.Succeeded());
            CHECK(held.character->regionalGuildleves.front().aimCurrent == first);

            if (pendingProgress == PendingProgress::TimedOutOwnerReceipt)
            {
                // Keep an unreadable owner receipt behind a saved timeout.
                auto terminal = held.character->regionalGuildleves.front();
                terminal.SetAttemptState(CharacterRegionalGuildleve::AttemptState::Failed);
                const auto catalog = bahamut::db::PreparedStmt("SELECT time_limit FROM guildleve WHERE id=?", guildleveId);
                REQUIRE(catalog);
                REQUIRE(catalog->Next());
                terminal.startTime      = 0;
                terminal.completionTime = seeded.startTime + catalog->Get<std::uint32_t>("time_limit") * 60U;
                REQUIRE(SaveRegionalGuildleve(leader.SessionId(), terminal).Succeeded());
                owner->character->regionalGuildleves.front() = terminal;
                const auto master                            = std::find_if(owner->directors.begin(), owner->directors.end(), [masterId](const auto& director)
                                                                            {
                                                     return director.actorId == masterId;
                                                                            });
                REQUIRE(master != owner->directors.end());
                REQUIRE(master->guildleve);
                master->guildleve->phase          = MapDirectorState::Guildleve::Phase::Failed;
                master->guildleve->startTime      = 0;
                master->guildleve->completionTime = terminal.completionTime;
                for (int retry = 0; retry < 3; ++retry)
                {
                    leader.TickContentUpdate();
                }
                CHECK(owner->pendingGuildleveGatherAction.has_value());
                CHECK_FALSE(entrant->pendingGuildleveGatherAction);
                CHECK_FALSE(entrant->guildleveItemReloadPending);
                // The failed run ends in place and releases its members, which needs the
                // helper's receipt settled behind the owner's unreadable one.
                CHECK_FALSE(guest->contentParticipation);
                CHECK_FALSE(guest->pendingGuildleveHelperGather);
                checkExperience();
                CHECK(owner->character->regionalGuildleves.front().aimCurrent == first);
                CHECK(entrant->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Failed);
                CHECK(SavedAttemptState(member.SessionId(), guildleveId) == 3U);
                CHECK(hasLevelCommand(entrant->character->hotbar));
                CHECK(placementCount() == 1);
                leader.TickContentUpdate();
                CHECK(placementCount() == 0);
                for (auto* player : players)
                {
                    app.TrackRuntimeItemIdsForCleanup(player->SessionId());
                }
                return;
            }
            database.hold = false;
            for (int retry = 0; retry < 3; ++retry)
            {
                leader.TickContentUpdate();
                leader.TickEventCoroutines(1000);
            }
            CHECK_FALSE(owner->pendingGuildleveGatherAction);
            CHECK_FALSE(entrant->pendingGuildleveGatherAction);
            REQUIRE(guest->pendingGuildleveHelperGather);
            CHECK(guest->pendingGuildleveHelperGather->settled);
            CHECK(owner->character->regionalGuildleves.front().aimCurrent == seeded.aimTargets);
            CHECK(entrant->character->regionalGuildleves.front().aimCurrent == seeded.aimTargets);
            CHECK(SavedAttemptState(leader.SessionId(), guildleveId) == 2U);
            CHECK(SavedAttemptState(member.SessionId(), guildleveId) == 2U);
            CHECK(hasLevelCommand(entrant->character->hotbar));
            CHECK(placementCount() == 1);
            leader.TickContentUpdate();
            CHECK(placementCount() == 0);
            // Completion pays the leve holders their reward and the helper its share.
            expectedExp[0] += owner->character->regionalGuildleves.front().rewardExp;
            expectedExp[1] += entrant->character->regionalGuildleves.front().rewardExp;
            expectedExp[2] += HelperShareExp(*owner);
            checkExperience();
            for (auto* player : { &leader, &member })
            {
                std::vector<GuildleveGatherAction> receipts;
                REQUIRE(ReadGuildleveGatherActionsInCurrentTransaction(player->SessionId(), guildleveId, seeded.attemptCount, receipts).Succeeded());
                REQUIRE(receipts.size() == 1);
            }
        }
        for (auto* player : players)
        {
            app.TrackRuntimeItemIdsForCleanup(player->SessionId());
        }
        return;
    }
    auto shared = seeded.aimCurrent;
    gatherOnce(2);
    ++shared[aim];
    leader.TickContentUpdate();
    CHECK(owner->character->regionalGuildleves.front().aimCurrent == shared);
    CHECK(entrant->character->regionalGuildleves.front().aimCurrent == shared);

    RefuseSharedGatherSave database;
    database.armed               = true;
    database.blockAfterFirstSave = false;
    {
        bahamut::db::testing::ScopedDatabaseInstall install(&database);
        gatherOnce(1, false);
        REQUIRE(database.refusals != 0);
        REQUIRE(entrant->pendingGuildleveGatherAction);
        CHECK(entrant->character->regionalGuildleves.front().aimCurrent == shared);
        CHECK(owner->character->regionalGuildleves.front().aimCurrent == shared);
        const auto captured = entrant->pendingGuildleveGatherAction->update;
        const auto resolved = ResolveGuildleveGatherAction(member.SessionId(), captured);
        REQUIRE(resolved.save.Succeeded());
        REQUIRE(resolved.found);
        auto stale = captured;
        --stale.journal.aimCurrent[aim];
        CHECK_FALSE(ResolveGuildleveGatherAction(member.SessionId(), stale).save.Succeeded());

        gatherOnce(0);
        ++shared[aim];
        CHECK(owner->character->regionalGuildleves.front().aimCurrent == shared);
        CHECK(owner->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Active);
        CHECK(entrant->pendingGuildleveGatherAction.has_value());
        CHECK((database.completionSaves == std::array<std::size_t, 2>{ 0, 0 }));
        const auto helperLevel = guest->character->parameters.mainSkillLevel;
        database.armed         = false;
        leader.TickContentUpdate();
        CHECK_FALSE(entrant->pendingGuildleveGatherAction);
        CHECK_FALSE(entrant->guildleveItemReloadPending);
        CHECK(owner->character->regionalGuildleves.front().aimCurrent == seeded.aimTargets);
        leader.TickEventCoroutines(1000);
        leader.TickContentUpdate();
        CHECK(owner->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Completed);
        CHECK(entrant->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Completed);
        CHECK(entrant->character->regionalGuildleves.front().aimCurrent == seeded.aimTargets);
        CHECK(SavedAttemptState(leader.SessionId(), guildleveId) == 2U);
        CHECK(SavedAttemptState(member.SessionId(), guildleveId) == 2U);
        CHECK(guest->character->regionalGuildleves.empty());
        CHECK((database.completionSaves == std::array<std::size_t, 2>{ 1, 1 }));
        const auto completedAt = owner->character->regionalGuildleves.front().completionTime;
        const auto master      = std::find_if(owner->directors.begin(), owner->directors.end(), [masterId](const auto& director)
                                              {
                                             return director.actorId == masterId;
                                              });
        REQUIRE(master != owner->directors.end());
        REQUIRE(master->guildleve);
        CHECK(master->guildleve->aimNumNow == seeded.aimTargets);
        for (auto* player : { &leader, &member })
        {
            std::vector<GuildleveGatherAction> receipts;
            REQUIRE(ReadGuildleveGatherActionsInCurrentTransaction(player->SessionId(), guildleveId, seeded.attemptCount, receipts).Succeeded());
            REQUIRE(receipts.size() == 1);
            CHECK(receipts.front().aimSlot == aim);
            CHECK(receipts.front().sourceActorId == reserved.actorId);
        }
        for (int retry = 0; retry < 3; ++retry)
        {
            leader.TickContentUpdate();
            leader.TickEventCoroutines(1000);
        }
        CHECK(owner->character->regionalGuildleves.front().completionTime == completedAt);
        CHECK(owner->character->regionalGuildleves.front().aimCurrent == seeded.aimTargets);
        CHECK((database.completionSaves == std::array<std::size_t, 2>{ 1, 1 }));
        // Completion pays the leve holders their reward and the helper its share.
        expectedExp[0] += owner->character->regionalGuildleves.front().rewardExp;
        expectedExp[1] += entrant->character->regionalGuildleves.front().rewardExp;
        expectedExp[2] += HelperShareExp(*owner);
        if (unresolvedOwner)
        {
            expectedExp[2] = static_cast<std::uint32_t>(LevelUpIfThresholdCrossed(static_cast<std::int16_t>(helperLevel), static_cast<std::int32_t>(expectedExp[2]), growth).skillPoint);
        }
        checkExperience();
    }
    for (auto* player : players)
    {
        app.TrackRuntimeItemIdsForCleanup(player->SessionId());
    }
}

// True when one work/info packet carries the search count.
template <typename Packets>
bool SendsSearchNumber(const Packets& packets, const std::uint32_t directorId, const std::uint8_t number)
{
    const auto expected = bahamut::protocol::map::MakeSetActorPropertyByte(bahamut::hash::MurmurHash2("work.searchNumber"), number);
    const auto packet   = bahamut::protocol::map::BuildSetActorPropertyValuesPacket(directorId, "work/info", std::span(&expected, 1));
    REQUIRE(packet);
    return std::any_of(packets.begin(), packets.end(), [&](const auto& sent)
                       {
                           return sent.sourceId == directorId && std::equal(packet->payload.begin(), packet->payload.end(), sent.payload.begin(), sent.payload.end());
                       });
}

TEST_CASE("Hunt Guildleves count the carried item on their fifth row", "[map][guildleve][party][lua][database][map-runtime-content]")
{
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      player(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    const auto                     master = EnterRegionalGuildleve(app, player, 10929, 1280006, "Camp_Ironlake_Aetheryte", "upper_la_noscea");
    PrepareGuildlevePartyEntrant(app, member, true, true, true, 1280006, "Camp_Ironlake_Aetheryte");
    static_cast<void>(player.DrainPendingSessionSends());
    static_cast<void>(member.DrainPendingSessionSends());
    const auto held = [&app, master]
    {
        const auto* session = app.Runtime().Sessions().GetSession(0x100);
        REQUIRE(session);
        const auto director = std::find_if(session->directors.begin(), session->directors.end(), [master](const auto& row)
                                           {
                                               return row.actorId == master;
                                           });
        REQUIRE(director != session->directors.end());
        CHECK(director->scriptPath == "Guildleve/PrivateGLBattleHuntNormal");
        return director->guildleve->searchNumber;
    };
    ContentBeat(player);
    ContentBeat(player);
    CHECK(held() == std::uint8_t{ 0 });
    // The starting count went out with the run, before these beats.
    static_cast<void>(player.DrainPendingSessionSends());
    static_cast<void>(member.DrainPendingSessionSends());

    KillBattleNpc(app, 0x100, 60929009);
    ContentBeat(player);
    ContentBeat(player);
    CHECK(held() == std::uint8_t{ 1 });
    CHECK(SendsSearchNumber(player.DrainPendingSessionSends().clientSends, master, 1));
    CHECK(SendsSearchNumber(member.DrainPendingSessionSends().clientSends, master, 1));

    // A zone-in carries the held count again.
    REQUIRE(app.Runtime().ProcessSessionEnd(bahamut::ipc::SessionEnd{ 0x100, MakeDestination(0) }).Succeeded());
    const auto relog = player.Login();
    REQUIRE(relog.succeeded);
    CHECK(SendsProperty(relog.zoneInClientSends, "work.searchNumber"));
}

TEST_CASE("Guildleve stale participant caches detach without blocking the owner", "[map][guildleve][party][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    const bool                     missingMirror = GENERATE(false, true);
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    const auto                     master = EnterBloodshoreGuildleve(app, leader, 10861);
    PrepareGuildlevePartyEntrant(app, member, true, true);
    auto* entrant = app.Runtime().Sessions().GetSession(member.SessionId());
    REQUIRE(entrant);
    if (missingMirror)
    {
        std::erase_if(entrant->directors, [master](const auto& director)
                      {
                          return director.actorId == master;
                      });
        leader.TickContentUpdate();
    }
    else
    {
        ++entrant->contentParticipation->areaRegistrationGeneration;
        member.SeedHomePoint(kBloodshoreAetheryteId);
        REQUIRE(ConfirmTeleportCommand(member, true).succeeded);
    }
    CHECK_FALSE(entrant->contentParticipation);
    CHECK(SavedAttemptState(member.SessionId(), 10861) == 3U);
    REQUIRE(ConfirmTeleportCommand(leader, true).succeeded);
}

TEST_CASE("Guildleve participant cache sends changes and resyncs after link recovery", "[map][guildleve][party][continuity][lua][database][map-runtime-content]")
{
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    const auto                     master = EnterBloodshoreGuildleve(app, leader, 10861);
    PrepareGuildlevePartyEntrant(app, member, true, true);
    static_cast<void>(member.DrainPendingSessionSends());
    const auto projectionCount = [master](const bahamut::test::EventCallResult& result)
    {
        return std::count_if(result.clientSends.begin(), result.clientSends.end(), [master](const auto& packet)
                             {
                                 return packet.sourceId == master && packet.opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SetActorProperty);
                             });
    };
    leader.TickContentUpdate();
    CHECK(projectionCount(member.DrainPendingSessionSends()) == 0);
    static_cast<void>(app.Runtime().ProcessSessionLinkDead({ member.SessionId(), true }));
    leader.TickContentUpdate();
    CHECK(projectionCount(member.DrainPendingSessionSends()) == 0);
    static_cast<void>(app.Runtime().ProcessSessionLinkDead({ member.SessionId(), false }));
    CHECK(projectionCount(member.DrainPendingSessionSends()) > 0);
    leader.TickContentUpdate();
    CHECK(projectionCount(member.DrainPendingSessionSends()) == 0);
}

TEST_CASE("Guildleve detached terminal failure retries after its owner session ends", "[map][guildleve][party][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, 10861));
    PrepareGuildlevePartyEntrant(app, member, true, true);
    auto* entrant = app.Runtime().Sessions().GetSession(member.SessionId());
    REQUIRE(entrant);
    {
        RefuseFailedRegionalSave                    database;
        bahamut::db::testing::ScopedDatabaseInstall install(&database);
        const auto                                  ended = app.Runtime().ProcessSessionEnd(bahamut::ipc::SessionEnd{ leader.SessionId(), MakeDestination(150) });
        REQUIRE(ended.error == MapRuntimeError::None);
        CHECK(database.refusals != 0);
        REQUIRE(entrant->contentParticipation);
        CHECK(entrant->contentParticipation->guildleveDetachPending);
    }
    member.TickContentUpdate();
    CHECK_FALSE(entrant->contentParticipation);
    CHECK(SavedAttemptState(member.SessionId(), 10861) == 3U);
}

TEST_CASE("Guildleve party interactions and rewards settle each participant once", "[map][guildleve][party][bonus-chest][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    const auto                     staticData = bahamut::test::MapStaticDataWithCollectGuildleves();
    bahamut::test::TestApplication app{ staticData };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    app.Runtime().SetNormalLootDraw([]
                                    {
                                        return 0.0;
                                    });
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, 10863));
    PrepareGuildlevePartyEntrant(app, member, true, true);
    auto* owner   = app.Runtime().Sessions().GetSession(0x100);
    auto* entrant = app.Runtime().Sessions().GetSession(0x101);
    REQUIRE(owner);
    REQUIRE(entrant);
    const auto placement = LoadBloodshorePlacement(10863);
    REQUIRE(placement.interactionSources);
    for (const auto& source : *placement.interactionSources)
    {
        const auto& actors = owner->contentAreas.front().spawnedActors;
        const auto  actor  = std::find_if(actors.begin(), actors.end(), [&source](const auto& row)
                                          {
                                            return row.uniqueId == source.uniqueId;
                                          });
        REQUIRE(actor != actors.end());
        const auto move = BuildPositionUpdatePacket(member.SessionId(), static_cast<float>(actor->position.x), static_cast<float>(actor->position.y), static_cast<float>(actor->position.z), 0, 2);
        REQUIRE(move);
        REQUIRE(ProcessClientPacket(app.Runtime(), *move).Succeeded());
        REQUIRE(member.StartEvent(actor->actorId, "talkDefault", 2).succeeded);
        leader.TickContentUpdate();
        CHECK(entrant->character->regionalGuildleves.front().aimCurrent == owner->character->regionalGuildleves.front().aimCurrent);
    }
    REQUIRE(owner->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Completed);
    REQUIRE(entrant->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Completed);
    leader.TickContentUpdate();
    leader.TickContentUpdate();
    const auto position = owner->character->position;
    const auto move     = BuildPositionUpdatePacket(member.SessionId(), static_cast<float>(position.x), static_cast<float>(position.y), static_cast<float>(position.z), static_cast<float>(position.rotation), 2);
    REQUIRE(move);
    REQUIRE(ProcessClientPacket(app.Runtime(), *move).Succeeded());
    REQUIRE(owner->contentAreas.front().guildleveBonusChest);
    const auto chest = *owner->contentAreas.front().guildleveBonusChest;
    REQUIRE(chest.participantTransactions.size() == 1);
    CHECK(chest.transaction->markerName != chest.participantTransactions.at(member.SessionId())->markerName);
    const auto quantity = [](const CharacterCore& character, std::uint32_t itemId)
    {
        std::uint64_t total = 0;
        for (const auto& package : character.itemPackages)
        {
            for (const auto& item : package.items)
            {
                if (item.itemId == itemId)
                {
                    total += item.quantity;
                }
            }
        }
        return total;
    };
    const auto ownerGil  = quantity(*owner->character, 1000001);
    const auto memberGil = quantity(*entrant->character, 1000001);
    REQUIRE(member.StartEvent(chest.actorId, "talkDefault", 2).succeeded);
    CHECK(quantity(*entrant->character, 1000001) == memberGil + chest.rewards.front().second);
    CHECK(quantity(*owner->character, 1000001) == ownerGil);
    REQUIRE(member.StartEvent(chest.actorId, "talkDefault", 2).succeeded);
    CHECK(quantity(*entrant->character, 1000001) == memberGil + chest.rewards.front().second);
    REQUIRE(leader.StartEvent(chest.actorId, "talkDefault", 2).succeeded);
    REQUIRE(leader.StartEvent(chest.actorId, "talkDefault", 2).succeeded);
    CHECK(quantity(*owner->character, 1000001) == ownerGil + chest.rewards.front().second);
    const auto& actors = owner->contentAreas.front().spawnedActors;
    const auto  warp   = std::find_if(actors.begin(), actors.end(), [](const auto& row)
                                      {
                                       return row.actorClassId == 1200040;
                                      });
    REQUIRE(warp != actors.end());
    const auto warpId = warp->actorId;
    for (auto* player : { &member, &leader })
    {
        auto* session = app.Runtime().Sessions().GetSession(player->SessionId());
        REQUIRE(session);
        const auto before = quantity(*session->character, 1000001);
        const auto reward = session->character->regionalGuildleves.front().rewardGil;
        REQUIRE(player->StartEvent(warpId, "talkDefault", 2).succeeded);
        CHECK(session->character->regionalGuildleves.front().rewardClaimed);
        CHECK(quantity(*session->character, 1000001) == before + reward);
        REQUIRE(player->UpdateEvent(warpId, 2, LuaNumberTail(0)).succeeded);
        REQUIRE(player->StartEvent(warpId, "talkDefault", 2).succeeded);
        CHECK(quantity(*session->character, 1000001) == before + reward);
        REQUIRE(player->UpdateEvent(warpId, 2, LuaNumberTail(0)).succeeded);
    }
}

TEST_CASE("Guildleve leader departure continues until the last participant leaves", "[map][guildleve][party][continuity][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    const bool                     completeRun = GENERATE(false, true);
    const auto                     staticData  = bahamut::test::ProductionMapStaticData();
    bahamut::test::TestApplication app{ staticData };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, 10862));
    PrepareGuildlevePartyEntrant(app, member, true, true);
    auto* owner = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(owner);
    static_cast<void>(app.Runtime().Social().ProcessPartySync({ 0x100, 0x9000000000000042ULL, 0x101, { 0x101 } }));
    CHECK(owner->contentAreas.front().guildleveOwnerRemoved);
    CHECK(owner->contentAreas.front().guildleveReconnectDeadline == 0);
    CHECK(owner->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Active);
    CHECK(SavedAttemptState(leader.SessionId(), 10862) == 1U);
    if (completeRun)
    {
        REQUIRE(leader.Login().succeeded);
        REQUIRE(CompleteZoneIn(app.Runtime(), leader.SessionId()));
        owner = app.Runtime().Sessions().GetSession(leader.SessionId());
        REQUIRE(owner);
        CHECK(owner->character->currentContentInstanceId == 0);
        const auto targets = owner->contentAreas.front().spawnedActors;
        for (const auto& actor : targets)
        {
            if (actor.isBattleNpc && actor.isHostile)
            {
                app.DamageMob(actor.actorId, member.SessionId(), 65535);
                member.TickContentUpdate();
            }
        }
        ClearReleasedStage(app, member, leader.SessionId(), member.SessionId());
        CHECK(owner->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Completed);
        CHECK(std::any_of(owner->contentAreas.front().spawnedActors.begin(), owner->contentAreas.front().spawnedActors.end(), [](const auto& actor)
                          {
                              return actor.actorClassId == 1200040;
                          }));
        return;
    }
    static_cast<void>(app.Runtime().Social().ProcessPartySync({ 0x101, 0x9000000000000042ULL, 0x101, {} }));
    CHECK(owner->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Failed);
}

TEST_CASE("Continuing Guildleve helper receives one bonus chest after starter leaves", "[map][guildleve][party][continuity][bonus-chest][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    bahamut::test::TestApplication app{ bahamut::test::MapStaticDataWithCollectGuildleves() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    unsigned                       draws = 0;
    app.Runtime().SetNormalLootDraw([&]
                                    {
                                        ++draws;
                                        return 0.0;
                                    });
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, 10863));
    PrepareGuildlevePartyEntrant(app, member, true, true);
    auto* owner  = app.Runtime().Sessions().GetSession(0x100);
    auto* helper = app.Runtime().Sessions().GetSession(0x101);
    REQUIRE(owner);
    REQUIRE(helper);
    static_cast<void>(app.Runtime().Social().ProcessPartySync({ 0x100, 0x9000000000000042ULL, 0x101, { 0x101 } }));
    REQUIRE(owner->contentAreas.front().guildleveOwnerRemoved);
    const auto placement = LoadBloodshorePlacement(10863);
    REQUIRE(placement.interactionSources);
    for (const auto& source : *placement.interactionSources)
    {
        const auto& actors = owner->contentAreas.front().spawnedActors;
        const auto  actor  = std::find_if(actors.begin(), actors.end(), [&source](const auto& row)
                                          {
                                            return row.uniqueId == source.uniqueId;
                                          });
        REQUIRE(actor != actors.end());
        const auto move = BuildPositionUpdatePacket(member.SessionId(), static_cast<float>(actor->position.x), static_cast<float>(actor->position.y), static_cast<float>(actor->position.z), 0, 2);
        REQUIRE(move);
        REQUIRE(ProcessClientPacket(app.Runtime(), *move).Succeeded());
        REQUIRE(member.StartEvent(actor->actorId, "talkDefault", 2).succeeded);
    }
    REQUIRE(owner->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Completed);
    const auto nowMillis = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
    app.Runtime().TickContentUpdate(nowMillis);
    auto& area = owner->contentAreas.front();
    REQUIRE(area.guildleveBonusChest);
    CHECK(area.guildleveBonusChestRolled);
    const auto  chest = *area.guildleveBonusChest;
    const auto& rules = bahamut::map::data::guildleves::LoadBonusChestRules();
    CHECK(chest.registrationGeneration == helper->registrationGeneration);
    REQUIRE(chest.participantTransactions.size() == 1);
    CHECK(chest.participantTransactions.contains(member.SessionId()));
    CHECK_FALSE(chest.participantTransactions.contains(leader.SessionId()));
    const auto countChests = [&area, &rules]
    {
        return std::count_if(area.spawnedActors.begin(), area.spawnedActors.end(), [&rules](const auto& actor)
                             {
                                 return actor.actorClassId == rules.actorClassId;
                             });
    };
    CHECK(countChests() == 1);
    const auto spawned = std::find_if(area.spawnedActors.begin(), area.spawnedActors.end(), [&chest](const auto& actor)
                                      {
                                          return actor.actorId == chest.actorId;
                                      });
    REQUIRE(spawned != area.spawnedActors.end());
    // Leve 10863 has a captured chest position, which wins over the anchor offset.
    const auto* captured = bahamut::map::data::guildleves::FindBonusChestPosition(rules, 10863);
    REQUIRE(captured);
    CHECK(spawned->position.x == Catch::Approx(1146.280));
    CHECK(spawned->position.y == Catch::Approx(captured->y));
    CHECK(spawned->position.z == Catch::Approx(-753.401));
    CHECK(spawned->position.rotation == Catch::Approx(3.049));
    // A repeated completion signal must not roll or spawn again.
    const auto drawsAfterSpawn = draws;
    app.Runtime().TickContentUpdate(nowMillis + 1);
    app.Runtime().TickContentUpdate(nowMillis + 2);
    CHECK(draws == drawsAfterSpawn);
    CHECK(countChests() == 1);
    REQUIRE(area.guildleveBonusChest);
    CHECK(area.guildleveBonusChest->actorId == chest.actorId);
    const auto quantity = [](const CharacterCore& character, std::uint32_t itemId)
    {
        std::uint64_t total = 0;
        for (const auto& package : character.itemPackages)
        {
            for (const auto& item : package.items)
            {
                if (item.itemId == itemId)
                {
                    total += item.quantity;
                }
            }
        }
        return total;
    };
    const auto ownerGil  = quantity(*owner->character, 1000001);
    const auto helperGil = quantity(*helper->character, 1000001);
    REQUIRE(member.StartEvent(chest.actorId, "talkDefault", 2).succeeded);
    CHECK(quantity(*helper->character, 1000001) == helperGil + chest.rewards.front().second);
    static_cast<void>(leader.StartEvent(chest.actorId, "talkDefault", 2));
    CHECK(quantity(*owner->character, 1000001) == ownerGil);
}

TEST_CASE("Guildleve starter removed from the run gets no species drop from its kill", "[map][guildleve][party][continuity][loot][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    unsigned                       draws = 0;
    app.Runtime().SetNormalLootDraw([&]
                                    {
                                        ++draws;
                                        return 0.0;
                                    });
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, 10862));
    PrepareGuildlevePartyEntrant(app, member, true, true);
    auto* owner = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(owner);
    static_cast<void>(app.Runtime().Social().ProcessPartySync({ 0x100, 0x9000000000000042ULL, 0x101, { 0x101 } }));
    REQUIRE(owner->contentAreas.front().guildleveOwnerRemoved);
    // The starter stays in the zone, in a confirmed party of their own.
    REQUIRE(app.Runtime().Social().ProcessPartySync({ 0x100, 0x9000000000000043ULL, 0x100, { 0x100 } }).Succeeded());
    const auto& actors = owner->contentAreas.front().spawnedActors;
    const auto  target = std::find_if(actors.begin(), actors.end(), [&app](const auto& actor)
                                      {
                                         const auto* live = app.Runtime().Mobs().Get(actor.actorId);
                                         return actor.isBattleNpc && actor.isHostile && live && live->currentAIState != MobAIState::Dead;
                                      });
    REQUIRE(target != actors.end());
    const auto targetId                             = target->actorId;
    app.Runtime().Mobs().GetOrCreate(targetId).loot = std::make_shared<const data::mobs::LootDefinition>(
        data::mobs::LootDefinition{ { { 10007005U, 1U, 100.0 } } });
    const auto quantity = [owner]
    {
        std::uint64_t total = 0;
        for (const auto& package : owner->character->itemPackages)
        {
            for (const auto& item : package.items)
            {
                total += item.itemId == 10007005U ? item.quantity : 0U;
            }
        }
        return total;
    };
    const auto before = quantity();
    app.DamageMob(targetId, leader.SessionId(), 65535);
    const auto* killed = app.Runtime().Mobs().Get(targetId);
    CHECK((!killed || killed->currentAIState == MobAIState::Dead));
    CHECK(draws == 0U);
    CHECK(quantity() == before);
}

TEST_CASE("Departed-starter Guildleve chest skips a link-dead earlier helper", "[map][guildleve][party][continuity][bonus-chest][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    bahamut::test::TestApplication app{ bahamut::test::MapStaticDataWithCollectGuildleves() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      first(app, 0x101);
    bahamut::test::TestPlayer      second(app, 0x102);
    unsigned                       draws = 0;
    app.Runtime().SetNormalLootDraw([&]
                                    {
                                        ++draws;
                                        return 0.0;
                                    });
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, 10863));
    PrepareGuildlevePartyEntrant(app, first, true, true);
    PrepareGuildlevePartyEntrant(app, second, true, true);
    auto* owner     = app.Runtime().Sessions().GetSession(0x100);
    auto* earlier   = app.Runtime().Sessions().GetSession(0x101);
    auto* completer = app.Runtime().Sessions().GetSession(0x102);
    REQUIRE(owner);
    REQUIRE(earlier);
    REQUIRE(completer);
    auto& area = owner->contentAreas.front();
    REQUIRE(area.participants.size() == 2);
    REQUIRE(area.participants.front().sessionId == first.SessionId());
    static_cast<void>(app.Runtime().Social().ProcessPartySync({ 0x100, 0x9000000000000042ULL, 0x101, { 0x101, 0x102 } }));
    REQUIRE(area.guildleveOwnerRemoved);
    static_cast<void>(app.Runtime().ProcessSessionLinkDead({ first.SessionId(), true }));
    REQUIRE(earlier->isLinkDead);
    REQUIRE(area.participants.size() == 2);
    const auto placement = LoadBloodshorePlacement(10863);
    REQUIRE(placement.interactionSources);
    for (const auto& source : *placement.interactionSources)
    {
        const auto& actors = area.spawnedActors;
        const auto  actor  = std::find_if(actors.begin(), actors.end(), [&source](const auto& row)
                                          {
                                            return row.uniqueId == source.uniqueId;
                                          });
        REQUIRE(actor != actors.end());
        const auto move = BuildPositionUpdatePacket(second.SessionId(), static_cast<float>(actor->position.x), static_cast<float>(actor->position.y), static_cast<float>(actor->position.z), 0, 2);
        REQUIRE(move);
        REQUIRE(ProcessClientPacket(app.Runtime(), *move).Succeeded());
        REQUIRE(second.StartEvent(actor->actorId, "talkDefault", 2).succeeded);
    }
    REQUIRE(owner->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Completed);
    const auto nowMillis = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
    app.Runtime().TickContentUpdate(nowMillis);
    REQUIRE(area.guildleveBonusChest);
    const auto  chest = *area.guildleveBonusChest;
    const auto& rules = bahamut::map::data::guildleves::LoadBonusChestRules();
    CHECK(chest.registrationGeneration == completer->registrationGeneration);
    CHECK(chest.registrationGeneration != earlier->registrationGeneration);
    CHECK(chest.participantTransactions.contains(second.SessionId()));
    CHECK(std::count_if(area.spawnedActors.begin(), area.spawnedActors.end(), [&rules](const auto& actor)
                        {
                            return actor.actorClassId == rules.actorClassId;
                        }) == 1);
    const auto spawned = std::find_if(area.spawnedActors.begin(), area.spawnedActors.end(), [&chest](const auto& actor)
                                      {
                                          return actor.actorId == chest.actorId;
                                      });
    REQUIRE(spawned != area.spawnedActors.end());
    // Leve 10863 has a captured chest position, which wins over the anchor offset.
    const auto* captured = bahamut::map::data::guildleves::FindBonusChestPosition(rules, 10863);
    REQUIRE(captured);
    CHECK(spawned->position.x == Catch::Approx(1146.280));
    CHECK(spawned->position.y == Catch::Approx(captured->y));
    CHECK(spawned->position.z == Catch::Approx(-753.401));
    CHECK(spawned->position.rotation == Catch::Approx(3.049));
}

TEST_CASE("Guildleve empty field grace is shared and capped at the leve limit", "[map][guildleve][party][continuity][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    const bool                     nearLimit = GENERATE(false, true);
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, 10861));
    PrepareGuildlevePartyEntrant(app, member, true, true);
    auto* owner = app.Runtime().Sessions().GetSession(leader.SessionId());
    REQUIRE(owner);
    auto&      area = owner->contentAreas.front();
    const auto row  = bahamut::db::PreparedStmt("SELECT time_limit FROM guildleve WHERE id=?", 10861U);
    REQUIRE(row);
    REQUIRE(row->Next());
    const auto limit = (static_cast<std::uint64_t>(owner->character->regionalGuildleves.front().startTime) + row->Get<std::uint32_t>("time_limit") * 60ULL) * 1000;
    static_cast<void>(app.Runtime().ProcessSessionLinkDead({ leader.SessionId(), true }));
    CHECK(area.guildleveReconnectDeadline == 0);
    static_cast<void>(app.Runtime().ProcessSessionLinkDead({ member.SessionId(), true }));
    const auto initial = area.guildleveReconnectDeadline;
    REQUIRE(initial != 0);
    const auto now                  = nearLimit ? limit - 1000 : initial - 300000;
    area.guildleveReconnectDeadline = 0;
    app.Runtime().TickContentUpdate(now);
    const auto deadline = area.guildleveReconnectDeadline;
    CHECK(deadline == std::min<std::uint64_t>(now + 300000, limit));
    app.Runtime().TickContentUpdate(deadline - 1);
    CHECK(area.guildleveReconnectDeadline == deadline);
    CHECK(area.participants.size() == 1);
    CHECK(owner->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Active);
    app.Runtime().TickContentUpdate(deadline);
    CHECK(owner->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Failed);
}

TEST_CASE("Guildleve reservations survive same-map session admission for either role", "[map][guildleve][party][continuity][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    const auto                     reconnectId     = GENERATE(std::uint32_t{ 0x100 }, std::uint32_t{ 0x101 });
    const bool                     replaceDirectly = GENERATE(false, true);
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, 10862));
    PrepareGuildlevePartyEntrant(app, member, true, true);
    auto* before = app.Runtime().Sessions().GetSession(reconnectId);
    REQUIRE(before);
    const auto generation = before->registrationGeneration;
    const auto instance   = before->character->currentContentInstanceId;

    struct RunSnapshot
    {
        std::size_t                                          areaCount       = 0;
        std::uint32_t                                        contentAreaId   = 0;
        std::uint64_t                                        areaGeneration  = 0;
        std::uint32_t                                        ownerSessionId  = 0;
        std::uint32_t                                        instanceSlot    = 0;
        std::uint32_t                                        directorActorId = 0;
        std::uint32_t                                        privateAreaType = 0;
        std::string                                          areaName;
        std::uint16_t                                        guildleveId = 0;
        std::vector<std::pair<std::uint32_t, std::uint64_t>> actors;
        std::size_t                                          hostileWithMobRow     = 0;
        bool                                                 hasBackgroundWait     = false;
        std::uint64_t                                        backgroundCoroutineId = 0;

        bool operator==(const RunSnapshot&) const = default;
    };

    const auto snapshotRun = [&app, &leader]()
    {
        RunSnapshot snapshot;
        const auto* owner = app.Runtime().Sessions().GetSession(leader.SessionId());
        if (owner == nullptr || owner->contentAreas.empty())
        {
            return snapshot;
        }
        const auto& area               = owner->contentAreas.front();
        snapshot.areaCount             = owner->contentAreas.size();
        snapshot.contentAreaId         = area.contentAreaId;
        snapshot.areaGeneration        = area.registrationGeneration;
        snapshot.ownerSessionId        = area.ownerSessionId;
        snapshot.instanceSlot          = area.instanceSlot;
        snapshot.directorActorId       = area.directorActorId;
        snapshot.privateAreaType       = area.privateAreaType;
        snapshot.areaName              = area.areaName;
        snapshot.guildleveId           = area.guildleveId;
        snapshot.hasBackgroundWait     = owner->backgroundCoroutineWait.has_value();
        snapshot.backgroundCoroutineId = owner->backgroundCoroutineWait.has_value() ? owner->backgroundCoroutineWait->coroutineId : 0;
        for (const auto& actor : area.spawnedActors)
        {
            snapshot.actors.emplace_back(actor.actorId, actor.registrationGeneration);
            if (actor.isBattleNpc && actor.isHostile && app.Runtime().Mobs().Get(actor.actorId) != nullptr)
            {
                ++snapshot.hostileWithMobRow;
            }
        }
        return snapshot;
    };
    const RunSnapshot runBefore = snapshotRun();
    REQUIRE(runBefore.areaCount == 1);
    REQUIRE(runBefore.hostileWithMobRow > 0);
    if (!replaceDirectly)
    {
        const auto ended = app.Runtime().ProcessSessionEnd({ reconnectId, MakeDestination(0) });
        REQUIRE(ended.Succeeded());
        REQUIRE(app.Runtime().Sessions().GetSession(reconnectId));
        CHECK(app.Runtime().Sessions().GetSession(reconnectId)->guildleveSessionSuspended);
    }
    auto& reconnecting = reconnectId == leader.SessionId() ? leader : member;
    if (replaceDirectly)
    {
        const auto observerId     = reconnectId == leader.SessionId() ? member.SessionId() : leader.SessionId();
        const auto knowsReconnect = [&app, observerId, reconnectId]()
        {
            const auto* observer = app.Runtime().Sessions().GetSession(observerId);
            return observer != nullptr &&
                   std::find(observer->knownPlayerActorIds.begin(), observer->knownPlayerActorIds.end(), reconnectId) != observer->knownPlayerActorIds.end();
        };
        REQUIRE(knowsReconnect());
        static_cast<void>(app.Runtime().ProcessDrainPendingSends(observerId));
        const auto worldGeneration = before->worldRegistrationGeneration;

        const auto begun = app.Runtime().ProcessSessionBegin({ reconnectId, true, 0, worldGeneration });
        REQUIRE(begun.Succeeded());
        const auto* replacement = app.Runtime().Sessions().GetSession(reconnectId);
        REQUIRE(replacement);
        CHECK(replacement->registrationGeneration != 0);
        CHECK(replacement->registrationGeneration != generation);
        CHECK(replacement->worldRegistrationGeneration == worldGeneration);
        CHECK_FALSE(replacement->zoneInComplete);
        // Observed before LanguageCode, movement or acknowledgment.
        CHECK_FALSE(knowsReconnect());
        const auto observed = app.Runtime().ProcessDrainPendingSends(observerId);
        CHECK(FindOpcodeIndicesFromSourceToTarget(observed.clientSends, bahamut::protocol::MapServerOpcode::RemoveActor, reconnectId, observerId).size() == 1);
        CHECK(FindOpcodeIndicesFromSourceToTarget(observed.clientSends, bahamut::protocol::MapServerOpcode::AddActor, reconnectId, observerId).empty());
        CHECK(FindOpcodeIndicesFromSourceToTarget(observed.clientSends, bahamut::protocol::MapServerOpcode::ActorInstantiate, reconnectId, observerId).empty());
        REQUIRE(SendLanguageCode(app.Runtime(), reconnectId));
    }
    else
    {
        REQUIRE(reconnecting.Login().succeeded);
    }
    REQUIRE(CompleteZoneIn(app.Runtime(), reconnectId));
    if (replaceDirectly)
    {
        CHECK(snapshotRun() == runBefore);
    }
    const auto* resumed = app.Runtime().Sessions().GetSession(reconnectId);
    REQUIRE(resumed);
    CHECK(resumed->registrationGeneration != generation);
    CHECK_FALSE(resumed->guildleveSessionSuspended);
    CHECK(resumed->character->currentContentInstanceId == instance);
    CHECK(resumed->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Active);
    const auto* owner   = app.Runtime().Sessions().GetSession(leader.SessionId());
    const auto* entrant = app.Runtime().Sessions().GetSession(member.SessionId());
    REQUIRE(owner);
    REQUIRE(entrant);
    REQUIRE(entrant->contentParticipation);
    CHECK(entrant->contentParticipation->ownerRegistrationGeneration == owner->registrationGeneration);
    REQUIRE(owner->contentAreas.front().participants.size() == 1);
    CHECK(owner->contentAreas.front().participants.front().registrationGeneration == entrant->registrationGeneration);
    REQUIRE(entrant->guildleveParticipationView);
    CHECK(entrant->guildleveParticipationView() == &owner->contentAreas.front());
    const auto targets = owner->contentAreas.front().spawnedActors;
    for (const auto& actor : targets)
    {
        if (actor.isBattleNpc && actor.isHostile)
        {
            app.DamageMob(actor.actorId, member.SessionId(), 65535);
            leader.TickContentUpdate();
        }
    }
    ClearReleasedStage(app, leader, leader.SessionId(), member.SessionId());
    CHECK(owner->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Completed);
    CHECK(entrant->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Completed);
    CHECK(std::any_of(owner->contentAreas.front().spawnedActors.begin(), owner->contentAreas.front().spawnedActors.end(), [](const auto& actor)
                      {
                          return actor.actorClassId == 1200040;
                      }));
}

TEST_CASE("Guildleve admission rejects expired or party-removed reservations", "[map][guildleve][party][continuity][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    const bool                     expired = GENERATE(false, true);
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      leader(app, 0x100);
    bahamut::test::TestPlayer      member(app, 0x101);
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, 10861));
    PrepareGuildlevePartyEntrant(app, member, true, true);
    REQUIRE(app.Runtime().ProcessSessionEnd({ member.SessionId(), MakeDestination(0) }).Succeeded());
    auto* owner = app.Runtime().Sessions().GetSession(leader.SessionId());
    REQUIRE(owner);
    if (expired)
    {
        owner->contentAreas.front().guildleveReconnectDeadline = 1;
    }
    else
    {
        REQUIRE(app.Runtime().Social().ProcessPartySync({ 0x100, 0x9000000000000042ULL, 0x100, { 0x100 } }).Succeeded());
    }
    REQUIRE(app.Runtime().ProcessSessionBegin({ member.SessionId(), true }).Succeeded());
    const auto* entrant = app.Runtime().Sessions().GetSession(member.SessionId());
    REQUIRE(entrant);
    CHECK_FALSE(entrant->contentParticipation);
    CHECK(entrant->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Failed);
}

TEST_CASE("Guildleve bonus chests follow completion inventory and area lifetime", "[map][guildleve][bonus-chest][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    const auto scenario = GENERATE(0U, 1U, 2U, 3U, 4U, 5U, 6U);
    INFO("scenario: 0 failure, 1 opening, 2 full bag, 3 area close, 4 expiry, 5 unique item, 6 absent owner: " << scenario);
    auto staticData = std::make_shared<MapStaticData>(*bahamut::test::MapStaticDataWithCollectGuildleves());
    if (scenario == 5)
    {
        const auto item = std::find_if(staticData->items.begin(), staticData->items.end(), [](const auto& row)
                                       {
                                           return row.itemId == 8010523U;
                                       });
        REQUIRE(item != staticData->items.end());
        item->isRare = true; // Exercise unique-item policy with the fixed chest draw.
    }
    bahamut::test::TestApplication app{ staticData };
    bahamut::test::TestPlayer      player(app, 0x100);
    unsigned                       draws = 0;
    app.Runtime().SetNormalLootDraw([&]
                                    {
                                        ++draws;
                                        return 0.0;
                                    });
    static_cast<void>(EnterBloodshoreGuildleve(app, player, 10863));
    auto* session = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(session);
    CHECK_FALSE(session->contentAreas.front().guildleveBonusChest);
    if (scenario == 0)
    {
        REQUIRE(ConfirmTeleportCommand(player, true).succeeded);
        CHECK(session->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Failed);
        CHECK(session->contentAreas.empty());
        CHECK(draws == 0);
        return;
    }
    const auto placement = LoadBloodshorePlacement(10863);
    REQUIRE(placement.interactionSources);
    for (const auto& source : *placement.interactionSources)
    {
        const auto& actors = session->contentAreas.front().spawnedActors;
        const auto  actor  = std::find_if(actors.begin(), actors.end(), [&](const auto& row)
                                          {
                                            return row.uniqueId == source.uniqueId;
                                          });
        REQUIRE(actor != actors.end());
        const auto actorId  = actor->actorId;
        const auto position = actor->position;
        const auto move     = BuildPositionUpdatePacket(0x100, static_cast<float>(position.x), static_cast<float>(position.y), static_cast<float>(position.z), static_cast<float>(position.rotation), 2);
        REQUIRE(move);
        REQUIRE(ProcessClientPacket(app.Runtime(), *move).Succeeded());
        REQUIRE(player.StartEvent(actorId, "talkDefault", 2).succeeded);
    }
    REQUIRE(session->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Completed);
    if (scenario == 6)
    {
        // An in-place owner is absent from its area while stamped into another instance.
        const auto instanceId                        = session->character->currentContentInstanceId;
        session->character->currentContentInstanceId = instanceId + 1;
        player.TickContentUpdate();
        CHECK(session->contentAreas.front().guildleveBonusChestRolled);
        CHECK_FALSE(session->contentAreas.front().guildleveBonusChest);
        session->character->currentContentInstanceId = instanceId;
        player.TickContentUpdate();
        CHECK_FALSE(session->contentAreas.front().guildleveBonusChest);
        CHECK(draws == 0);
        return;
    }
    const auto nowMillis = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
    app.Runtime().TickContentUpdate(nowMillis);
    REQUIRE(session->contentAreas.front().guildleveBonusChest);
    const auto chest = *session->contentAreas.front().guildleveBonusChest;
    CHECK(chest.registrationGeneration == session->registrationGeneration);
    CHECK(chest.worldRegistrationGeneration == session->worldRegistrationGeneration);
    CHECK(chest.expiresAtMillis == nowMillis + 180000U);
    REQUIRE(chest.rewards.size() == 2);
    // Leve 10863 pays its per-leve gil override, not the tier formula.
    CHECK((chest.rewards[0] == std::pair<std::uint32_t, std::uint32_t>{ 1000001U, 676U }));
    CHECK((chest.rewards[1] == std::pair<std::uint32_t, std::uint32_t>{ 8010523U, 1U }));
    CHECK(chest.transaction->markerName.size() == 61);
    const auto& actors = session->contentAreas.front().spawnedActors;
    const auto  actor  = std::find_if(actors.begin(), actors.end(), [&](const auto& row)
                                      {
                                        return row.actorId == chest.actorId;
                                      });
    REQUIRE(actor != actors.end());
    REQUIRE(actor->eventConditions);
    const auto& conditions = *actor->eventConditions;
    REQUIRE(conditions.talkEventConditions.size() == 1);
    CHECK(conditions.talkEventConditions.front().priority == 4);
    CHECK(conditions.talkEventConditions.front().nonBlocking == 0);
    CHECK(conditions.talkEventConditions.front().conditionName == "talkDefault");
    REQUIRE(conditions.noticeEventConditions.size() == 1);
    CHECK(conditions.noticeEventConditions.front().unknown1 == 0);
    CHECK(conditions.noticeEventConditions.front().unknown2 == 1);
    CHECK(conditions.noticeEventConditions.front().conditionName == "noticeEvent");
    // The open-world run has no zone-in spawn. The content beat that spawns the chest streams it to its
    // owner and queues that burst, so the same-position move may find it already streamed.
    const auto position = session->character->position;
    const auto move     = BuildPositionUpdatePacket(0x100, static_cast<float>(position.x), static_cast<float>(position.y), static_cast<float>(position.z), static_cast<float>(position.rotation), 2);
    REQUIRE(move);
    auto       chestSends = app.Runtime().DrainPendingSessionSends(0x100);
    const auto replay     = ProcessClientPacket(app.Runtime(), *move);
    REQUIRE(replay.Succeeded());
    chestSends.insert(chestSends.end(), replay.clientSends.begin(), replay.clientSends.end());
    CHECK(ContainsAddActorFromSource(chestSends, chest.actorId));
    CHECK(std::any_of(chestSends.begin(), chestSends.end(), [&](const auto& packet)
                      {
                          return packet.header.sourceId == chest.actorId && HasOpcode(packet, bahamut::protocol::MapServerOpcode::ActorInstantiate) &&
                                 PayloadMatchesString(packet, 0x24, "GuildleveBonusTreasureBox");
                      }));
    CHECK(std::any_of(chestSends.begin(), chestSends.end(), [&](const auto& packet)
                      {
                          return packet.header.sourceId == chest.actorId && HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetTalkEventCondition) &&
                                 PayloadMatchesString(packet, 0x02, "talkDefault");
                      }));
    CHECK(std::find(session->streamedActorIds.begin(), session->streamedActorIds.end(), chest.actorId) != session->streamedActorIds.end());
    const auto quantity = [](const CharacterCore& character, std::uint32_t itemId)
    {
        std::uint32_t total = 0;
        for (const auto& package : character.itemPackages)
        {
            for (const auto& item : package.items)
            {
                if (item.itemId == itemId)
                {
                    total += item.quantity;
                }
            }
        }
        return total;
    };
    if (scenario == 5)
    {
        REQUIRE(app.Runtime().Inventory().ItemPackageAddItem(0x100, 0x100, kCharacterItemPackageNormal, 8010523U, 1, 1).Succeeded());
    }
    const auto itemBefore   = quantity(*session->character, 8010523U);
    const auto gilBefore    = quantity(*session->character, 1000001U);
    const auto fullMessages = [](const bahamut::test::EventCallResult& event)
    {
        return std::count_if(event.clientSends.begin(), event.clientSends.end(), [](const auto& packet)
                             {
                                 return (packet.opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::GameMessageWithActor1) ||
                                         packet.opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::GameMessageWithActor2)) &&
                                        packet.payload.size() >= 10 && ReadUInt16At(packet.payload, 8) == 60022;
                             });
    };
    if (scenario == 3)
    {
        REQUIRE(ConfirmTeleportCommand(player, true).succeeded);
        CHECK(session->contentAreas.empty());
        CHECK(std::find(session->streamedActorIds.begin(), session->streamedActorIds.end(), chest.actorId) == session->streamedActorIds.end());
        CHECK(quantity(*session->character, 8010523U) == itemBefore);
        return;
    }
    if (scenario == 4)
    {
        app.Runtime().TickContentUpdate(chest.expiresAtMillis);
        CHECK_FALSE(session->contentAreas.front().guildleveBonusChest);
        CHECK(std::none_of(session->contentAreas.front().spawnedActors.begin(), session->contentAreas.front().spawnedActors.end(), [&](const auto& actor)
                           {
                               return actor.actorId == chest.actorId;
                           }));
        CHECK(quantity(*session->character, 8010523U) == itemBefore);
        return;
    }
    if (scenario == 2)
    {
        const auto capacity = GetCharacterItemPackageCapacity(kCharacterItemPackageNormal);
        REQUIRE(capacity);
        const auto normal = std::find_if(session->character->itemPackages.begin(), session->character->itemPackages.end(), [](const auto& package)
                                         {
                                             return package.packageId == kCharacterItemPackageNormal;
                                         });
        REQUIRE(normal != session->character->itemPackages.end());
        REQUIRE(normal->items.size() < *capacity);
        const auto count = static_cast<std::uint32_t>(*capacity - normal->items.size());
        REQUIRE(app.Runtime().Inventory().ItemPackageAddItem(0x100, 0x100, kCharacterItemPackageNormal, 4070001U, count, 1).Succeeded());
        const auto refused = player.StartEvent(chest.actorId, "talkDefault", 2);
        REQUIRE(refused.succeeded);
        CHECK(fullMessages(refused) == 1);
        CHECK(chest.transaction->sharedStatus->status == NormalLootStatus::Unissued);
        CHECK(quantity(*session->character, 8010523U) == itemBefore);
        CHECK(quantity(*session->character, 1000001U) == gilBefore);
        CHECK(app.Runtime().PendingNormalLootCount() == 0);
        REQUIRE(app.Runtime().Inventory().ItemPackageRemoveItem(0x100, 0x100, kCharacterItemPackageNormal, 4070001U, 1, 1).Succeeded());
    }
    const auto opened = player.StartEvent(chest.actorId, "talkDefault", 2);
    REQUIRE(opened.succeeded);
    CHECK(fullMessages(opened) == 0);
    CHECK(chest.transaction->sharedStatus->status == NormalLootStatus::Terminal);
    const auto itemGranted = scenario == 5 ? 0U : 1U;
    CHECK(quantity(*session->character, 8010523U) == itemBefore + itemGranted);
    CHECK(quantity(*session->character, 1000001U) == gilBefore + 676);
    const auto saved = LoadCharacterCore(0x100);
    REQUIRE(saved.Succeeded());
    CHECK(quantity(*saved.character, 8010523U) == itemBefore + itemGranted);
    CHECK(quantity(*saved.character, 1000001U) == gilBefore + 676);
    const auto repeated = player.StartEvent(chest.actorId, "talkDefault", 2);
    REQUIRE(repeated.succeeded);
    CHECK(fullMessages(repeated) == 0);
    CHECK(quantity(*session->character, 8010523U) == itemBefore + itemGranted);
    CHECK(quantity(*session->character, 1000001U) == gilBefore + 676);
    CHECK(draws == 4);
    player.TickContentUpdate();
    REQUIRE(session->contentAreas.front().guildleveBonusChest);
    const auto bonusChestExpiry = session->contentAreas.front().guildleveBonusChest->expiresAtMillis;
    app.Runtime().TickContentUpdate(bonusChestExpiry);
    CHECK_FALSE(session->contentAreas.front().guildleveBonusChest);
}

// The client addresses normal loot as package 5 as well as 4, while the backend keeps the
// meld request items in package 5; Move and Waste must act on the loot list only.
TEST_CASE("A coffer's loot answers ItemRef package 5 Move and Waste without a party view", "[map][loot][coffer][lua][database][map-runtime-content]")
{
    using namespace bahamut::map;
    const bool waste = GENERATE(false, true);
    INFO("command: " << (waste ? "Waste" : "Move"));
    constexpr std::uint32_t        kFirstLoot  = 4020010U;
    constexpr std::uint32_t        kSecondLoot = 4030507U;
    constexpr std::uint32_t        kMeldFirst  = 10007005U;
    constexpr std::uint32_t        kMeldSecond = 3020403U;
    bahamut::test::TestApplication app{ bahamut::test::MapStaticDataWithCollectGuildleves() };
    bahamut::test::TestPlayer      player(app, 0x100);
    static_cast<void>(EnterBloodshoreGuildleve(app, player, 10863));
    auto* session = app.Runtime().Sessions().GetSession(0x100);
    REQUIRE((session && session->character));
    REQUIRE(session->contentAreas.size() == 1);
    auto& area = session->contentAreas.front();

    // The real coffer template and its raid state; the seeded run only names the loot, as a clear would.
    std::uint32_t ordinal = 1;
    for (const auto& actor : area.spawnedActors)
    {
        const auto member = actor.actorId & kContentActorMemberMask;
        if (member > kContentSpawnActorNumberBase)
        {
            ordinal = std::max(ordinal, member - kContentSpawnActorNumberBase + 1);
        }
    }
    // sql/actor_class.sql: @TALK_NOTICE_CONDITIONS, used by the coffer classes.
    const auto conditions = ParseActorEventConditions(R"({"talkEventConditions":[{"unknown1":4,"unknown2":0,"conditionName":"talkDefault"}],"noticeEventConditions":[{"unknown1":0,"unknown2":1,"conditionName":"noticeEvent"}]})");
    REQUIRE(conditions);
    MapContentActorState coffer;
    coffer.contentAreaId   = area.contentAreaId;
    coffer.actorId         = MakeContentSpawnActorId(area.parentZoneId, area.instanceSlot, ordinal);
    coffer.actorClassId    = 1200164U;
    coffer.uniqueId        = "InstanceRaidTreasureBox";
    coffer.classPath       = BuildScriptActorClientClassPath("/Chara/Npc/Object/TreasureBox/InstanceRaidTreasureBox");
    coffer.className       = BuildScriptActorClassName(coffer.classPath);
    coffer.position        = session->character->position;
    coffer.eventConditions = *conditions;
    area.spawnedActors.push_back(coffer);
    player.SeedStreamedActor(coffer.actorId);

    const auto seed = std::filesystem::temp_directory_path() / "bahamut_coffer_alias_tests" / "seed_run.lua";
    std::filesystem::create_directories(seed.parent_path());
    {
        std::ofstream out(seed, std::ios::binary | std::ios::trunc);
        // The opener is marked as already rewarded so only the loot release runs.
        out << "bahamut.instanceRaid.clearObjects[" << coffer.actorId << "] = { key = 'ifrit_hard', loot = { " << kFirstLoot << ", " << kSecondLoot
            << " }, opened = { [" << session->character->id << "] = true }, closed = false }\n";
    }
    auto* host = bahamut::map::MapEngineTestAccess::LuaHost(app.EngineForTest());
    REQUIRE(host != nullptr);
    REQUIRE(host->ExecuteScriptFile(seed).Succeeded());

    // Two meld request items the backend owns; neither command may touch them.
    REQUIRE(app.Runtime().Inventory().ItemPackageAddItem(0x100, 0x100, kCharacterItemPackageMeldRequest, kMeldFirst, 1, 1).Succeeded());
    REQUIRE(app.Runtime().Inventory().ItemPackageAddItem(0x100, 0x100, kCharacterItemPackageMeldRequest, kMeldSecond, 1, 1).Succeeded());
    const auto meldItems = [](const CharacterCore& character)
    {
        std::vector<std::array<std::uint64_t, 3>> rows;
        if (const auto* package = FindCharacterItemPackage(character, kCharacterItemPackageMeldRequest))
        {
            for (const auto& item : package->items)
            {
                rows.push_back({ item.serverItemId, item.itemId, item.quantity });
            }
        }
        return rows;
    };
    const auto meldBefore = meldItems(*session->character);
    REQUIRE(meldBefore.size() == 2);

    const auto released = player.StartEvent(coffer.actorId, "talkDefault", 2);
    REQUIRE(released.succeeded);
    CHECK(area.lootReleasedActorIds.size() == 1);
    CHECK(app.Runtime().PendingNormalLootCount() == 0);
    const auto* loot = FindCharacterItemPackage(*session->character, kCharacterItemPackageLoot);
    REQUIRE(loot != nullptr);
    REQUIRE(loot->items.size() == 2);
    const auto keptItem  = loot->items[0].itemId;
    const auto takenItem = loot->items[1].itemId;
    CHECK(meldItems(*session->character) == meldBefore);
    static_cast<void>(player.DrainPendingSessionSends());

    std::vector<std::uint8_t> params;
    bahamut::protocol::game::support::AppendLuaItemRef(params, session->ActorId(), 0, 1, static_cast<std::uint8_t>(kCharacterItemPackageMeldRequest));
    bahamut::protocol::game::support::AppendLuaEnd(params);
    const auto command = player.StartEvent(player.SessionId(), "commandRequest", 0, kStaticActorIdBase | (waste ? 24226U : 24223U), params);
    INFO(command.errorName);
    REQUIRE(command.succeeded);

    loot = FindCharacterItemPackage(*session->character, kCharacterItemPackageLoot);
    REQUIRE(loot != nullptr);
    REQUIRE(loot->items.size() == 1);
    CHECK(loot->items.front().itemId == keptItem);
    CHECK(player.ItemCount(kCharacterItemPackageNormal, takenItem) == (waste ? 0U : 1U));
    CHECK(player.ItemCount(kCharacterItemPackageNormal, keptItem) == 0U);
    CHECK(meldItems(*session->character) == meldBefore);

    const auto saved = LoadCharacterCore(0x100);
    REQUIRE(saved.Succeeded());
    const auto* savedLoot = FindCharacterItemPackage(*saved.character, kCharacterItemPackageLoot);
    REQUIRE(savedLoot != nullptr);
    REQUIRE(savedLoot->items.size() == 1);
    CHECK(savedLoot->items.front().itemId == keptItem);
    CHECK(meldItems(*saved.character) == meldBefore);

    // The loot list is republished with its removal; the meld request package is not.
    std::vector<bahamut::test::ClientSendView> sends   = command.clientSends;
    const auto                                 pending = player.DrainPendingSessionSends();
    sends.insert(sends.end(), pending.clientSends.begin(), pending.clientSends.end());
    const auto beginsPackage = [&](std::uint16_t packageId)
    {
        return std::any_of(sends.begin(), sends.end(), [&](const auto& send)
                           {
                               return send.opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::InventorySetBegin) &&
                                      send.payload.size() >= 8 && ReadUInt16At(send.payload, 6) == packageId;
                           });
    };
    CHECK(beginsPackage(kCharacterItemPackageLoot));
    CHECK_FALSE(beginsPackage(kCharacterItemPackageMeldRequest));
    CHECK(std::any_of(sends.begin(), sends.end(), [](const auto& send)
                      {
                          return send.opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::InventoryRemoveX01);
                      }));
}

TEST_CASE("A Return out of running normal content releases its group and leaves the area ticking", "[map][content][travel][database][map-runtime-content]")
{
    bahamut::map::CharacterCore character       = MakeCharacter();
    character.homepoint                         = 1280002U;
    character.unlockedAetherytes                = { character.homepoint };
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(std::move(character));
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    bool                       finish           = false;
    FakeMapLuaRuntime          luaRuntime;
    ConfigureContentFinishOnUpdate(luaRuntime, finish, bahamut::map::MakeNpcActorId(23001, 1));
    bahamut::map::SeededMapRuntime       runtime(zoneRegistry, luaRuntime);
    bahamut::map::AetheryteSpawnRegistry spawns;
    spawns.Install({ 1280002U, 23001U, bahamut::map::CharacterPosition{ 4.000, 0.000, 4.000, 0.000 } });
    runtime.SetAetheryteSpawns(std::move(spawns));
    REQUIRE(LandInOwnedContentArea(runtime) != nullptr);

    bahamut::map::MapLuaRuntimeAction warp;
    warp.kind                      = bahamut::map::MapLuaRuntimeActionKind::WorldManagerWarpToAetheryte;
    warp.actorId                   = 0x100;
    warp.aetheryteId               = 1280002U;
    warp.returnRequest             = true;
    luaRuntime.eventHookExecuted   = true;
    luaRuntime.eventRuntimeActions = { warp };
    const auto eventStart          = BuildEventStartPacket(0x100, 0x100, 0x100, 0, 0, 2, "warpTrigger", { 0x0F });
    REQUIRE(eventStart.has_value());
    const auto result = ProcessClientPacket(runtime, *eventStart);
    INFO(bahamut::map::ToString(result.error));
    REQUIRE(result.Succeeded());
    const auto* session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session);
    CHECK_FALSE(session->character->currentPrivateArea.has_value());
    REQUIRE(session->contentAreas.size() == 1);
    CHECK(session->contentAreas.front().ownerLeft);
    CHECK_FALSE(session->contentAreas.front().isFinished);
    CHECK(session->contentGroups.empty());
    CHECK(session->currentContentGroupId == 0);
    CHECK(NoDirectorHoldsContentGroup(*session));
}

// A zone change reverts a lost-on-zone status through the same teardown as expiry:
// the onLose hook runs for each script modifier.
TEST_CASE("A lost-on-zone status fires onLose for its modifier script", "[map][status][zone][map-runtime-content]")
{
    using namespace bahamut::map;
    auto              characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    ZoneRegistry      zoneRegistry     = MakeZoneRegistry({ 23001 });
    FakeMapLuaRuntime luaRuntime;
    luaRuntime.eventHookExecuted           = true;
    luaRuntime.productionPlayerStatusHooks = true;

    MapLuaRuntimeAction zoneChange;
    zoneChange.kind                = MapLuaRuntimeActionKind::WorldManagerDoZoneChange;
    zoneChange.actorId             = 0x100;
    zoneChange.destinationZoneId   = 23001;
    zoneChange.spawnType           = 2;
    zoneChange.destinationPosition = CharacterPosition{ 9.000, 8.000, 7.000, 1.500 };
    luaRuntime.eventRuntimeActions = { zoneChange };

    SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    PrimeLoggedInRuntime(runtime);
    MapSession* session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    REQUIRE(session->character.has_value());
    const auto accuracyOf = [](const MapSession& holder)
    {
        std::int32_t value = 0;
        for (const auto& modifier : holder.actorModifiers)
        {
            if (modifier.actorId == holder.ActorId() && modifier.modifierId == 15U)
            {
                value += modifier.value;
            }
        }
        return value;
    };
    const std::int32_t startingAccuracy = accuracyOf(*session);

    constexpr std::uint32_t kPoison = 223011U;
    constexpr std::uint32_t kBlind  = 223007U;
    for (const std::uint32_t fullId : { kPoison, kBlind })
    {
        REQUIRE(runtime.AddActorStatusEffect(0x100, 0x100, fullId, 1U, 17U, 0U, 0U).Succeeded());
        StatusEffect effect = *session->statusEffects.Get(ToEffectId(fullId - kCharacterStatusEffectIdBase));
        effect.flags        = status_effect_flag::kLostOnZone;
        REQUIRE(session->statusEffects.UpdateFields(effect));
    }
    REQUIRE(accuracyOf(*session) == startingAccuracy - 17);

    const auto eventStart = BuildEventStartPacket(0x100, 0x100, 0x100, 0, 0, 2, "warpTrigger", { 0x0F });
    REQUIRE(eventStart.has_value());
    const auto result = ProcessClientPacket(runtime, *eventStart);
    REQUIRE(result.Succeeded());

    const auto* after = runtime.Sessions().GetSession(0x100);
    REQUIRE(after != nullptr);
    CHECK_FALSE(after->statusEffects.Has(ToEffectId(kPoison - kCharacterStatusEffectIdBase)));
    CHECK_FALSE(after->statusEffects.Has(ToEffectId(kBlind - kCharacterStatusEffectIdBase)));
    CHECK(accuracyOf(*after) == startingAccuracy);
    // Poison and Blind carry modifier scripts; each loss reports the magnitude held.
    std::size_t poisonLoses = 0U;
    std::size_t blindLoses  = 0U;
    for (const auto& call : luaRuntime.effectHookCalls)
    {
        if (call.hook != "onLose")
        {
            continue;
        }
        if (call.statusId == kPoison - kCharacterStatusEffectIdBase)
        {
            ++poisonLoses;
            CHECK(call.magnitude == 17U);
        }
        if (call.statusId == kBlind - kCharacterStatusEffectIdBase)
        {
            ++blindLoses;
            CHECK(call.magnitude == 17U);
        }
    }
    CHECK(poisonLoses == 1U);
    CHECK(blindLoses == 1U);
}

// A party create into a zone other than the party's own: onCreate spawns a mob
// and then fails. Only this create's registrations unwind, no helper stays
// linked, and the destination slot is free for the next create.
TEST_CASE("A failed party content create into another zone unwinds and frees its slot", "[map][content][party][database][map-runtime-content]")
{
    using namespace bahamut::map;
    constexpr std::uint32_t              kSourceZoneId = 23001;
    std::vector<bahamut::test::TestChar> characters;
    characters.push_back(bahamut::test::TestChar::Create(MakeCharacter()));
    auto zones = MakeZoneRegistry({ kSourceZoneId });
    (void)zones.AddZone(MakeZone(kGroveZoneId, "fst0Field02"));
    FakeMapLuaRuntime lua;
    SeededMapRuntime  runtime(zones, lua);
    runtime.SetMobSpawnPoints(GroveBattleSpawnPoints());
    PrimeLoggedInRuntime(runtime);
    PrimeSecondSession(characters, runtime, 0x200);
    REQUIRE(CompleteZoneIn(runtime, 0x100));
    REQUIRE(CompleteZoneIn(runtime, 0x200));
    REQUIRE(runtime.Social().ProcessPartySync({ 0x100, 0x9000000000000042ULL, 0x100, { 0x100, 0x200 } }).Succeeded());

    MapLuaRuntimeAction create;
    create.kind                       = MapLuaRuntimeActionKind::ZoneCreateContentArea;
    create.actorId                    = MakeDirectorActorId(kSourceZoneId, 0);
    create.memberActorId              = 0x100;
    create.contentAreaClassPath       = "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    create.contentAreaContentScript   = "man0l01";
    create.contentAreaName            = std::string(kGroveAreaName);
    create.directorPath               = "Quest/QuestDirectorMan0l001";
    create.destinationZoneId          = kGroveZoneId;
    create.contentMaxPartySize        = 2;
    create.contentParticipantActorIds = { 0x200 };
    MapLuaRuntimeAction endEvent;
    endEvent.kind = MapLuaRuntimeActionKind::EndEvent;

    // The create renames this recorded Director and repoints the login Director at it.
    MapSession* owner = runtime.Sessions().GetSession(0x100);
    REQUIRE(owner != nullptr);
    owner->SetHp(1);
    runtime.Sessions().GetSession(0x200)->SetHp(1);
    MapDirectorState recorded;
    recorded.directorId = owner->nextDirectorId++;
    recorded.actorId    = create.actorId;
    recorded.zoneId     = kSourceZoneId;
    recorded.scriptPath = "Quest/Recorded";
    owner->directors.push_back(recorded);
    owner->RegisterDirector(owner->directors.back());
    owner->loginDirectorActorId = create.actorId;

    bool                       failCreate = true;
    std::vector<std::uint32_t> slots;
    std::vector<std::uint32_t> spawned;
    lua.contentHookExecuted          = true;
    lua.contentRuntimeActionsFactory = [&](const MapSession& session, std::uint32_t contentAreaId, std::string_view function)
    {
        std::vector<MapLuaRuntimeAction> actions;
        const auto                       area = std::find_if(
            session.contentAreas.begin(),
            session.contentAreas.end(),
            [contentAreaId](const MapContentAreaState& candidate)
            {
                return candidate.contentAreaId == contentAreaId;
            });
        if (function != "onCreate" || area == session.contentAreas.end())
        {
            return actions;
        }
        slots.push_back(area->instanceSlot);
        MapLuaRuntimeAction spawn = MakeGroveBattleSpawn(kGroveSentryBnpcId, 0, "");
        spawn.contentAreaId       = contentAreaId;
        spawn.actorId             = MakeContentBattleNpcActorId(kGroveZoneId, area->instanceSlot, kGroveSentryBnpcId);
        spawned.push_back(spawn.actorId);
        actions.push_back(spawn);
        if (failCreate)
        {
            MapLuaRuntimeAction invalid = spawn;
            invalid.battleNpcId         = 0;
            actions.push_back(invalid);
        }
        return actions;
    };

    const std::size_t directorsBefore = owner->directors.size();
    const auto        failed          = RunGroveEventActions(runtime, lua, { endEvent, create });
    INFO(failed.luaRuntimeStatus.message);
    CHECK_FALSE(failed.Succeeded());
    CHECK(failed.luaRuntimeStatus.message.find("ContentAreaSpawnBattleNpc") != std::string::npos);
    REQUIRE(slots.size() == 1);
    REQUIRE(spawned.size() == 1);

    owner = runtime.Sessions().GetSession(0x100);
    REQUIRE(owner != nullptr);
    CHECK(owner->contentAreas.empty());
    CHECK(owner->contentGroups.empty());
    CHECK(owner->currentContentGroupId == 0);
    CHECK(owner->loginDirectorActorId == create.actorId);
    CHECK_FALSE(owner->directorActorIdAliases.contains(create.actorId));
    REQUIRE(owner->directors.size() == directorsBefore);
    CHECK(owner->directors.front().actorId == recorded.actorId);
    CHECK(owner->directors.front().zoneId == kSourceZoneId);
    CHECK(owner->directors.front().scriptPath == "Quest/Recorded");
    CHECK_FALSE(owner->directors.front().hasContentGroup);
    CHECK(runtime.Mobs().Get(spawned.front()) == nullptr);
    const MapSession* helper = runtime.Sessions().GetSession(0x200);
    REQUIRE(helper != nullptr);
    CHECK_FALSE(helper->contentParticipation.has_value());
    CHECK(helper->directors.empty());
    CHECK(helper->character->currentZoneId == kSourceZoneId);
    CHECK_FALSE(helper->character->currentPrivateArea.has_value());

    // The released slot serves the next create, which starts with no inherited actors.
    failCreate    = false;
    const auto ok = RunGroveEventActions(runtime, lua, { endEvent, create });
    INFO(ok.luaRuntimeStatus.message);
    REQUIRE(ok.Succeeded());
    owner = runtime.Sessions().GetSession(0x100);
    REQUIRE(owner != nullptr);
    REQUIRE(owner->contentAreas.size() == 1);
    const MapContentAreaState& area = owner->contentAreas.front();
    REQUIRE(slots.size() == 2);
    CHECK(area.parentZoneId == kGroveZoneId);
    CHECK(area.instanceSlot == slots.front());
    CHECK(area.spawnedActors.size() == 1);
    CHECK(runtime.Mobs().Get(spawned.back()) != nullptr);
    REQUIRE(area.participants.size() == 1);
    CHECK(area.participants.front().sessionId == 0x200);
    CHECK(area.participants.front().returnZoneId == kSourceZoneId);
    helper = runtime.Sessions().GetSession(0x200);
    REQUIRE(helper != nullptr);
    REQUIRE(helper->contentParticipation.has_value());
    CHECK(helper->contentParticipation->contentAreaId == area.contentAreaId);
}

// The stamped source is the zone the party stands in. An owner whose session
// zone or character zone has drifted from it is refused before this create
// registers an area, takes a slot or links a helper.
TEST_CASE("A party content create refuses an owner whose zones disagree with the stamped source", "[map][content][party][database][map-runtime-content]")
{
    using namespace bahamut::map;
    constexpr std::uint32_t              kSourceZoneId = 23001;
    std::vector<bahamut::test::TestChar> characters;
    characters.push_back(bahamut::test::TestChar::Create(MakeCharacter()));
    auto zones = MakeZoneRegistry({ kSourceZoneId });
    (void)zones.AddZone(MakeZone(kGroveZoneId, "fst0Field02"));
    FakeMapLuaRuntime lua;
    SeededMapRuntime  runtime(zones, lua);
    PrimeLoggedInRuntime(runtime);
    PrimeSecondSession(characters, runtime, 0x200);
    REQUIRE(CompleteZoneIn(runtime, 0x100));
    REQUIRE(CompleteZoneIn(runtime, 0x200));
    REQUIRE(runtime.Social().ProcessPartySync({ 0x100, 0x9000000000000042ULL, 0x100, { 0x100, 0x200 } }).Succeeded());
    MapSession* owner = runtime.Sessions().GetSession(0x100);
    REQUIRE(owner != nullptr);
    owner->SetHp(1);
    runtime.Sessions().GetSession(0x200)->SetHp(1);

    std::string drift;
    SECTION("the session zone differs")
    {
        drift         = "session zone";
        owner->zoneId = kGroveZoneId;
    }
    SECTION("the character zone differs")
    {
        drift                           = "character zone";
        owner->character->currentZoneId = kGroveZoneId;
    }
    INFO(drift);

    MapLuaRuntimeAction create;
    create.kind                       = MapLuaRuntimeActionKind::ZoneCreateContentArea;
    create.actorId                    = MakeDirectorActorId(kSourceZoneId, 0);
    create.memberActorId              = 0x100;
    create.contentAreaClassPath       = "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    create.contentAreaContentScript   = "man0l01";
    create.contentAreaName            = std::string(kGroveAreaName);
    create.directorPath               = "Quest/QuestDirectorMan0l001";
    create.destinationZoneId          = kGroveZoneId;
    create.contentMaxPartySize        = 2;
    create.contentParticipantActorIds = { 0x200 };
    MapLuaRuntimeAction endEvent;
    endEvent.kind           = MapLuaRuntimeActionKind::EndEvent;
    lua.contentHookExecuted = true;

    const std::uint32_t nextContentAreaId = owner->nextContentAreaId;
    const std::size_t   directorCount     = owner->directors.size();
    const auto          refused           = RunGroveEventActions(runtime, lua, { endEvent, create });
    INFO(refused.luaRuntimeStatus.message);
    CHECK_FALSE(refused.Succeeded());
    CHECK(refused.luaRuntimeStatus.message.find("leaderOtherZone") != std::string::npos);
    CHECK(lua.contentHookCalls.empty());
    owner = runtime.Sessions().GetSession(0x100);
    REQUIRE(owner != nullptr);
    CHECK(owner->contentAreas.empty());
    CHECK(owner->nextContentAreaId == nextContentAreaId);
    CHECK(owner->directors.size() == directorCount);
    CHECK(owner->contentGroups.empty());
    const MapSession* helper = runtime.Sessions().GetSession(0x200);
    REQUIRE(helper != nullptr);
    CHECK_FALSE(helper->contentParticipation.has_value());
    CHECK(helper->directors.empty());
}

TEST_CASE("Admission closes a real suspended Guildleve owner", "[map][guildleve][database][admission][map-runtime-content]")
{
    using namespace bahamut::map;
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    app.Runtime().ConfigureAdmissionBarrier([]
                                            {
                                                return true;
                                            });
    bahamut::test::TestPlayer leader(app, 0x100);
    bahamut::test::TestPlayer member(app, 0x101);
    static_cast<void>(EnterBloodshoreGuildleve(app, leader, 10861));
    PrepareGuildlevePartyEntrant(app, member, true, true);
    auto* owner = app.Runtime().Sessions().GetSession(leader.SessionId());
    REQUIRE(owner);

    class FailRestOnce final : public bahamut::db::Database
    {
    public:
        explicit FailRestOnce(bahamut::db::Database& delegate)
        : delegate_(delegate)
        {
        }

        bool fail = false;

        std::unique_ptr<bahamut::db::ResultSet> Execute(const std::string& query, const std::vector<bahamut::db::BoundValue>& params) override
        {
            if (fail && query == kSaveRestedExperienceSql)
            {
                fail = false;
                return nullptr;
            }
            return delegate_.Execute(query, params);
        }

        std::string GetVersion() override
        {
            return delegate_.GetVersion();
        }

        std::string GetDriverVersion() override
        {
            return delegate_.GetDriverVersion();
        }

    private:
        bahamut::db::Database& delegate_;
    } database(bahamut::db::GetDatabase());

    bool failedLogout = false;
    SECTION("successful normal logout leaves suspended content")
    {
    }
    SECTION("failed exact logout plan remains with the suspended writer")
    {
        failedLogout = true;
    }
    database.fail = failedLogout;
    bahamut::db::testing::ScopedDatabaseInstall installed(&database);
    const auto                                  admissionStatus = owner->admissionStatus;
    REQUIRE(owner->incomingZoneRequestId.Valid());
    bahamut::ipc::SessionEnd end{ leader.SessionId() };
    end.requestId                   = owner->incomingZoneRequestId;
    end.worldRegistrationGeneration = admissionStatus.worldRegistrationGeneration;
    end.admissionStatus             = admissionStatus;
    CHECK((app.Runtime().ProcessSessionEnd(end).error == MapRuntimeError::None) == !failedLogout);
    owner = app.Runtime().Sessions().GetSession(leader.SessionId());
    REQUIRE(owner);
    REQUIRE(owner->guildleveSessionSuspended);
    const bahamut::ipc::AdmissionId barrier{ 9501, 9502 };
    const auto                      challenge = app.Runtime().QueryAdmission({ leader.SessionId(), barrier });
    REQUIRE(challenge);
    const bahamut::ipc::MapAdmissionConfirm confirm{ leader.SessionId(), barrier, challenge->incarnation, challenge->challenge };
    const auto                              result = app.Runtime().ConfirmAdmission(confirm);
    REQUIRE(result);
    REQUIRE(result->ready);
    CHECK_FALSE(app.Runtime().Sessions().Contains(leader.SessionId()));
    CHECK(SavedAttemptState(leader.SessionId(), 10861) == static_cast<std::uint8_t>(CharacterRegionalGuildleve::AttemptState::Failed));
    member.TickContentUpdate();
    CHECK_FALSE(app.Runtime().Sessions().Contains(leader.SessionId()));
    CHECK(app.Runtime().ConfirmAdmission(confirm)->grant == result->grant);
}

static std::uint64_t RecruitmentContentNow()
{
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                          std::chrono::system_clock::now().time_since_epoch())
                                          .count());
}

static void BeginRecruitmentObserver(bahamut::test::TestApplication& app, bahamut::tests::harness::RecruitmentContentFixture& ipc)
{
    bahamut::test::PlayerSpec spec;
    spec.sessionId = 0x102;
    spec.name      = "Recruitment Observer";
    spec.zoneId    = 130;
    app.RegisterCharacter(bahamut::test::MakeTestCharacter(spec));
    static_cast<void>(ipc.Begin(spec.sessionId, spec.zoneId));
    bahamut::test::TestPlayer observer(app, spec.sessionId);
    REQUIRE(observer.FinishLogin().succeeded);
    REQUIRE(observer.CompleteZoneIn().succeeded);
    REQUIRE_FALSE(bahamut::map::IsRecruitmentContentRestricted(app.Runtime().Sessions(), spec.sessionId));
}

TEST_CASE("Recruitment holds defer real Guildleve owner start", "[map][ipc][recruitment][guildleve][lua][database][map-runtime-content]")
{
    using namespace bahamut;
    using namespace bahamut::map;
    test::PlayerSpec spare;
    spare.sessionId = 0x900;
    tests::harness::ScopedCharacterInterfaceDatabase dbInterface(test::MakeTestCharacter(spare));
    test::TestApplication                            app{ test::ProductionMapStaticData() };
    tests::harness::RecruitmentContentFixture        ipc(app.Runtime(), { 130 });
    test::TestPlayer                                 owner(app, 0x100);
    const bool                                       warp   = GENERATE(false, true);
    const auto                                       master = EnterRegionalGuildleve(app, owner, 10861, kBloodshoreAetheryteId, "Camp_Bloodshore_Aetheryte", "eastern_la_noscea", &ipc, !warp, warp);
    BeginRecruitmentObserver(app, ipc);
    auto* session = app.Runtime().Sessions().GetSession(owner.SessionId());
    REQUIRE(session);
    auto&      engine = app.EngineForTest();
    const auto now    = RecruitmentContentNow();
    bahamut::map::MapEngineTestAccess::InitializeRuntimeCadence(engine, now);
    if (warp)
    {
        REQUIRE_FALSE(IsRecruitmentContentRestricted(app.Runtime().Sessions(), owner.SessionId()));
        REQUIRE(master != 0);
        static_cast<void>(bahamut::map::MapEngineTestAccess::Poll(engine, MapGameplayPollKind::Runtime, now, ipc.endpoint.client));
    }
    else
    {
        REQUIRE_FALSE(IsRecruitmentContentRestricted(app.Runtime().Sessions(), owner.SessionId()));
        REQUIRE(SavedAttemptState(owner.SessionId(), 10861) == 0);
    }
    static_cast<void>(ipc.TakeMap());
    const auto camp        = test::ProductionScriptActorId(130, "Camp_Bloodshore_Aetheryte");
    const auto command     = ipc.Acquire(warp ? 0x102 : owner.SessionId(), warp ? owner.SessionId() : 0x102);
    const auto position    = session->character->position;
    const auto returnPoint = session->character->contentReturn;
    const auto calls       = dbInterface.db.calls().size();
    const auto saves       = dbInterface.db.callsMatching(kSaveCharacterRegionalGuildleveSql).size();
    if (!warp)
    {
        const auto packet = BuildEventUpdatePacket(owner.SessionId(), camp, 0, 0, 0, 2, LuaNumberTail(3));
        REQUIRE(packet);
        ipc.Relay(owner.SessionId(), *packet);
    }
    CHECK(bahamut::map::MapEngineTestAccess::Poll(engine, MapGameplayPollKind::Runtime, now + 4000, ipc.endpoint.client).resultCode == MapGameplayPollResultCode::Deferred);
    CHECK(dbInterface.db.calls().size() == calls);
    CHECK(session->contentAreas.empty());
    CHECK(session->character->currentContentInstanceId == 0);
    CHECK_FALSE(session->character->currentPrivateArea);
    CHECK(session->character->contentReturn.has_value() == returnPoint.has_value());
    CHECK(session->character->position.x == position.x);
    CHECK(session->character->position.z == position.z);
    CHECK(ipc.TakeMap().empty());
    if (!warp)
    {
        CHECK(owner.FindDirector("Guildleve/PrivateGLBattleSweepNormal") == 0);
        CHECK(SavedAttemptState(owner.SessionId(), 10861) == 0);
    }
    ipc.Release(command, engine, now + 4000);
    const auto startedMaster = owner.FindDirector("Guildleve/PrivateGLBattleSweepNormal");
    REQUIRE(startedMaster != 0);
    if (!warp)
    {
        CHECK(SavedAttemptState(owner.SessionId(), 10861) == 0);
        static_cast<void>(bahamut::map::MapEngineTestAccess::Poll(engine, MapGameplayPollKind::Runtime, now + 4001, ipc.endpoint.client));
        static_cast<void>(bahamut::map::MapEngineTestAccess::Poll(engine, MapGameplayPollKind::Runtime, now + 7001, ipc.endpoint.client));
    }
    CHECK(SavedAttemptState(owner.SessionId(), 10861) == 1);
    CHECK(dbInterface.db.callsMatching(kSaveCharacterRegionalGuildleveSql).size() == saves + 1);
    if (warp)
    {
        CHECK(session->contentAreas.size() == 1);
        CHECK(owner.CurrentPrivateAreaName().empty());
        CHECK_FALSE(session->character->contentReturn.has_value());
    }
    const auto startedSaves = dbInterface.db.callsMatching(kSaveCharacterRegionalGuildleveSql).size();
    static_cast<void>(bahamut::map::MapEngineTestAccess::Poll(engine, MapGameplayPollKind::Runtime, now + 7002, ipc.endpoint.client));
    CHECK(dbInterface.db.callsMatching(kSaveCharacterRegionalGuildleveSql).size() == startedSaves);
    REQUIRE(IsRecruitmentContentRestricted(app.Runtime().Sessions(), owner.SessionId()));
    static_cast<void>(ipc.TakeMap());
    const auto denied = ipc.Acquire(owner.SessionId(), 0x102, ipc::kRecruitmentStatusPoster, ipc::kRecruitmentStatusRestricted);
    ipc.Release(denied, engine, now + 7002);
}

TEST_CASE("Recruitment holds defer synchronous Guildleve helper admission", "[map][ipc][recruitment][guildleve][party][lua][database][map-runtime-content]")
{
    using namespace bahamut;
    using namespace bahamut::map;
    const bool       eligible = GENERATE(false, true);
    test::PlayerSpec spare;
    spare.sessionId = 0x900;
    tests::harness::ScopedCharacterInterfaceDatabase dbInterface(test::MakeTestCharacter(spare));
    test::TestApplication                            app{ test::ProductionMapStaticData() };
    tests::harness::RecruitmentContentFixture        ipc(app.Runtime(), { 130 });
    test::TestPlayer                                 owner(app, 0x100);
    test::TestPlayer                                 member(app, 0x101);
    const auto                                       master = EnterRegionalGuildleve(app, owner, 10861, kBloodshoreAetheryteId, "Camp_Bloodshore_Aetheryte", "eastern_la_noscea", &ipc);
    PrepareGuildlevePartyEntrant(app, member, eligible, true, false, kBloodshoreAetheryteId, "Camp_Bloodshore_Aetheryte", 0, &ipc, true);
    auto* leader  = app.Runtime().Sessions().GetSession(owner.SessionId());
    auto* entrant = app.Runtime().Sessions().GetSession(member.SessionId());
    REQUIRE(leader);
    REQUIRE(entrant);
    REQUIRE(IsRecruitmentContentRestricted(app.Runtime().Sessions(), owner.SessionId()));
    REQUIRE_FALSE(IsRecruitmentContentRestricted(app.Runtime().Sessions(), member.SessionId()));
    static_cast<void>(ipc.TakeMap());
    const auto camp    = test::ProductionScriptActorId(130, "Camp_Bloodshore_Aetheryte");
    const auto command = ipc.Acquire(member.SessionId(), owner.SessionId());
    const auto saves   = dbInterface.db.callsMatching(kSaveCharacterRegionalGuildleveSql).size();
    const auto calls   = dbInterface.db.calls().size();
    const auto packet  = BuildEventUpdatePacket(member.SessionId(), camp, 0, 0, 0, 2, LuaNumberTail(-1));
    REQUIRE(packet);
    ipc.Relay(member.SessionId(), *packet);
    auto&      engine = app.EngineForTest();
    const auto now    = RecruitmentContentNow();
    bahamut::map::MapEngineTestAccess::InitializeRuntimeCadence(engine, now);
    CHECK(bahamut::map::MapEngineTestAccess::Poll(engine, MapGameplayPollKind::Runtime, now + 1000, ipc.endpoint.client).resultCode == MapGameplayPollResultCode::Deferred);
    CHECK(dbInterface.db.calls().size() == calls);
    CHECK_FALSE(entrant->contentParticipation);
    CHECK(leader->contentAreas.front().participants.empty());
    CHECK(member.FindDirector("Guildleve/PrivateGLBattleSweepNormal") == 0);
    CHECK(ipc.TakeMap().empty());
    if (eligible)
    {
        CHECK(SavedAttemptState(member.SessionId(), 10861) == 0);
    }
    const auto        admittedReplies = ipc.Release(command, engine, now + 1000);
    const std::string fallback        = "eventGLSelect";
    for (const auto& envelope : admittedReplies)
    {
        if (const auto* packets = std::get_if<ipc::ClientBoundPackets>(&envelope.message))
        {
            CHECK(std::search(packets->stream.begin(), packets->stream.end(), fallback.begin(), fallback.end()) == packets->stream.end());
        }
    }
    // The released choice opens the join prompt. Accepting it admits the member.
    const auto join = BuildEventUpdatePacket(member.SessionId(), camp, 0, 0, 0, 2, LuaNumberTail(1));
    REQUIRE(join);
    ipc.Relay(member.SessionId(), *join);
    static_cast<void>(bahamut::map::MapEngineTestAccess::Poll(engine, MapGameplayPollKind::Runtime, now + 2000, ipc.endpoint.client));
    REQUIRE(entrant->contentParticipation);
    CHECK(leader->contentAreas.front().participants.size() == 1);
    CHECK(member.FindDirector("Guildleve/PrivateGLBattleSweepNormal") == master);
    CHECK(entrant->character->currentContentInstanceId == leader->character->currentContentInstanceId);
    // Joining saves nothing. A member holding the leve links it later from the camp menu.
    CHECK(dbInterface.db.callsMatching(kSaveCharacterRegionalGuildleveSql).size() == saves);
    if (eligible)
    {
        CHECK(SavedAttemptState(member.SessionId(), 10861) == 0);
    }
    else
    {
        CHECK(entrant->character->regionalGuildleves.empty());
    }
    const auto admittedSaves = dbInterface.db.callsMatching(kSaveCharacterRegionalGuildleveSql).size();
    static_cast<void>(bahamut::map::MapEngineTestAccess::Poll(engine, MapGameplayPollKind::Runtime, now + 1001, ipc.endpoint.client));
    CHECK(leader->contentAreas.front().participants.size() == 1);
    CHECK(dbInterface.db.callsMatching(kSaveCharacterRegionalGuildleveSql).size() == admittedSaves);
}

TEST_CASE("Recruitment deferred entry cannot cross registration replacement", "[map][ipc][recruitment][guildleve][party][continuity][lua][database][map-runtime-content]")
{
    using namespace bahamut;
    using namespace bahamut::map;
    const auto                                actor = GENERATE(std::uint32_t{ 0x100 }, std::uint32_t{ 0x101 });
    test::TestApplication                     app{ test::ProductionMapStaticData() };
    tests::harness::RecruitmentContentFixture ipc(app.Runtime(), { 130 });
    test::TestPlayer                          owner(app, 0x100);
    test::TestPlayer                          member(app, 0x101);
    static_cast<void>(EnterRegionalGuildleve(app, owner, 10861, kBloodshoreAetheryteId, "Camp_Bloodshore_Aetheryte", "eastern_la_noscea", &ipc));
    PrepareGuildlevePartyEntrant(app, member, true, true, true, kBloodshoreAetheryteId, "Camp_Bloodshore_Aetheryte", 0, &ipc);
    BeginRecruitmentObserver(app, ipc);
    REQUIRE(IsRecruitmentContentRestricted(app.Runtime().Sessions(), actor));
    const auto oldScope = ipc.registry.CaptureIpcScope(actor);
    const auto local    = app.Runtime().Sessions().GetSession(actor)->registrationGeneration;
    const auto instance = app.Runtime().Sessions().GetSession(actor)->character->currentContentInstanceId;
    auto&      player   = actor == owner.SessionId() ? owner : member;
    REQUIRE(player.StartEvent(actor, "commandContent", 0, kTeleportCommandActorId, LuaNumberTail(1)).succeeded);
    const auto command = ipc.Acquire(0x102, actor);
    const auto stale   = BuildEventUpdatePacket(actor, actor, 0, 0, 0, 0, LuaNumberTail(1));
    REQUIRE(stale);
    ipc.Relay(actor, *stale);
    const auto replacement = ipc.Admit(actor, 130);
    REQUIRE(replacement.action == world::WorldClientSessionAction::WaitingForSave);
    REQUIRE(replacement.backendSend);
    REQUIRE(std::holds_alternative<ipc::SessionEnd>(replacement.backendSend->message));
    static_cast<void>(ipc.endpoint.server.DispatchScopedBackendSends(ipc.context, std::vector<world::BackendSend>{ *replacement.backendSend }));
    ipc.endpoint.FlushWorld();
    ipc.endpoint.client.PumpIncoming(ipc.endpoint.now);
    CHECK(app.Runtime().Sessions().GetSession(actor)->registrationGeneration == local);
    CHECK_FALSE(app.Runtime().Sessions().GetSession(actor)->guildleveSessionSuspended);
    auto&      engine = app.EngineForTest();
    const auto now    = RecruitmentContentNow();
    bahamut::map::MapEngineTestAccess::InitializeRuntimeCadence(engine, now);
    const auto released = ipc.Release(command, engine, now);
    CHECK(std::count_if(released.begin(), released.end(), [actor](const auto& envelope)
                        {
                            const auto* packets = std::get_if<ipc::ClientBoundPackets>(&envelope.message);
                            return packets && packets->sessionId == actor && !packets->unsolicited;
                        }) == 1);
    REQUIRE(ipc.registry.GetRetiringMapOwner(actor));
    ipc.endpoint.server.PumpIncoming(ipc.context, ipc.endpoint.now, [](const std::string&)
                                     {
                                     });
    CHECK_FALSE(ipc.registry.GetRetiringMapOwner(actor));
    const auto admission = ipc.registry.ResumeWaitingAdmission(ipc.channels.at(std::to_string(actor)), ipc.routes);
    REQUIRE(admission.Succeeded());
    REQUIRE(admission.backendSend);
    REQUIRE(std::holds_alternative<ipc::SessionBegin>(admission.backendSend->message));
    static_cast<void>(ipc.endpoint.server.DispatchScopedBackendSends(ipc.context, std::vector<world::BackendSend>{ *admission.backendSend }));
    ipc.endpoint.FlushWorld();
    ipc.endpoint.client.PumpIncoming(ipc.endpoint.now);
    auto* resumed = app.Runtime().Sessions().GetSession(actor);
    REQUIRE(resumed);
    CHECK(resumed->registrationGeneration != local);
    CHECK(resumed->worldRegistrationGeneration != oldScope.worldRegistrationGeneration);
    REQUIRE(player.FinishLogin().succeeded);
    REQUIRE(player.CompleteZoneIn().succeeded);
    CHECK(resumed->character->currentContentInstanceId == instance);
    REQUIRE(resumed->character->regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Active);
    ipc.Settle();
    static_cast<void>(ipc.TakeMap());
    const auto newer      = ipc.Acquire(0x102, actor);
    auto       oldRelease = command;
    oldRelease.phase      = ipc::kRecruitmentStatusRelease;
    ipc.Queue(ipc.registry.CaptureIpcPeerScope({ "127.0.0.1", 1989 }), oldRelease);
    CHECK(ipc.endpoint.client.GameplayHeld());
    ipc.Release(newer, engine, now);
}

// A Garuda run is kept in the content run table under its area's run id. Ending
// the duty and entering again in the same host must leave only the new run.
TEST_CASE("Garuda duty timeout clears its run before a retry", "[map][content][lua][garuda][map-runtime-content]")
{
    constexpr std::uint32_t kCoerthasCentralHighlands = 143;

    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::PlayerSpec      spec;
    spec.sessionId      = 0x100;
    spec.zoneId         = kCoerthasCentralHighlands;
    spec.position       = { 1010.000, 299.740, -70.000, 2.400 };
    spec.mainSkill      = 3;
    spec.mainSkillLevel = 50;
    spec.gmLevel        = 3;
    app.RegisterCharacter(bahamut::test::MakeTestCharacter(spec));
    bahamut::test::TestPlayer player(app, spec.sessionId);
    REQUIRE(player.Login().succeeded);
    REQUIRE(player.CompleteZoneIn().succeeded);

    auto session = [&]() -> bahamut::map::MapSession&
    {
        bahamut::map::MapSession* found = app.Runtime().Sessions().GetSession(spec.sessionId);
        REQUIRE(found != nullptr);
        REQUIRE(found->character.has_value());
        return *found;
    };
    auto runField = [&](const std::string& key, const std::string& field)
    {
        return app.LuaGlobalNumber("bahamut.content.runs[" + key + "]." + field);
    };
    auto actorField = [&](double actorId, const std::string& field)
    {
        // byActor is keyed by the numeric actor ID, so it needs a bracketed index.
        return app.LuaGlobalNumber("bahamut.content.byActor[" + std::to_string(static_cast<std::uint32_t>(actorId)) + "]." + field);
    };
    // The run table is keyed by the area's run id.
    auto enterDuty = [&]() -> std::string
    {
        REQUIRE(player.SendChat("!raid garuda_hard").succeeded);
        bahamut::map::MapSession& entered = session();
        REQUIRE(entered.contentAreas.size() == 1);
        return std::to_string(entered.contentAreas.front().runId);
    };

    const std::string first = enterDuty();
    REQUIRE(CompleteZoneIn(app.Runtime(), spec.sessionId));
    INFO("first run key " << first);
    REQUIRE(runField(first, "t").has_value());
    const auto firstBoss = runField(first, "bossId");
    REQUIRE(firstBoss.has_value());
    REQUIRE(actorField(*firstBoss, "t").has_value());

    // The duty limit is 1800 ticks; with no raid event to take the failure, the
    // run exits 20 ticks later on its own.
    constexpr int kTickLimit = 1800 + 20 + 10;
    int           ticks      = 0;
    for (; ticks < kTickLimit; ++ticks)
    {
        const bahamut::map::MapSession& live = session();
        if (live.contentAreas.empty() || live.contentAreas.front().isFinished)
        {
            break;
        }
        player.TickContentUpdate();
    }
    INFO("ticks before the duty ended " << ticks);
    REQUIRE(ticks < kTickLimit);
    REQUIRE(CompleteZoneIn(app.Runtime(), spec.sessionId));
    REQUIRE(player.CurrentPrivateAreaType() == 0);

    CHECK_FALSE(runField(first, "t").has_value());
    CHECK_FALSE(actorField(*firstBoss, "t").has_value());

    const std::string second = enterDuty();
    INFO("second run key " << second);
    CHECK(second != first);
    CHECK(runField(second, "t").has_value());
    CHECK_FALSE(runField(first, "t").has_value());
}

static std::filesystem::path ContentLifecycleScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" /
           "map_runtime_content_lifecycle";
}

// Real sol2 host over the lifecycle fixture, which loads the production content
// base. A mode picks the probe area onLogin creates; the probes report back
// through globals and through bahamut.content.runs.
class ContentLifecycleHarness
{
public:
    ContentLifecycleHarness()
    : characterInterface_(MakeCharacter())
    , zoneRegistry_(MakeZoneRegistry())
    , host_(ContentLifecycleScriptsRoot())
    , luaRuntime_(host_)
    , runtime_(zoneRegistry_, luaRuntime_)
    {
    }

    ContentLifecycleHarness(const ContentLifecycleHarness&)            = delete;
    ContentLifecycleHarness& operator=(const ContentLifecycleHarness&) = delete;

    void Call(const char* function, double argument)
    {
        const std::array<bahamut::lua::LuaCallbackArgument, 1> arguments = {
            bahamut::lua::LuaCallbackArgument::Number(argument)
        };
        const bahamut::lua::LuaHostStatus result = host_.CallGlobalFunction(function, arguments);
        REQUIRE(result.Succeeded());
    }

    bahamut::map::MapRuntimeResult Login(double mode)
    {
        Call("setLifecycleMode", mode);
        const std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
        REQUIRE(login.has_value());
        const std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
        REQUIRE(bytes.has_value());
        return RunControlThenClientStream(
            runtime_,
            runtime_.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
            *bytes);
    }

    bahamut::map::MapSession& Session()
    {
        bahamut::map::MapSession* session = runtime_.Sessions().GetSession(0x100);
        REQUIRE(session != nullptr);
        return *session;
    }

    // The tick skips an area until its owner arrives; these probes never warp.
    void Arrive(std::size_t index)
    {
        bahamut::map::MapSession& session = Session();
        REQUIRE(index < session.contentAreas.size());
        session.contentAreas[index].warpComplete = true;
    }

    void Tick()
    {
        now_ += 1000;
        runtime_.TickContentUpdate(now_);
    }

    std::optional<double> Number(const std::string& name) const
    {
        return host_.GetGlobalNumber(name);
    }

    std::optional<double> RunMarker(std::uint64_t runId) const
    {
        return host_.GetGlobalNumber("bahamut.content.runs[" + std::to_string(runId) + "].marker");
    }

    bahamut::lua::LuaHost& Host()
    {
        return host_;
    }

    bahamut::map::MapRuntime& Runtime()
    {
        return runtime_;
    }

    // Adds an unlogged trust template row to the fixture database.
    void AddTrustTemplate(std::uint32_t templateId)
    {
        bahamut::map::CharacterCore row = characterInterface_.db.character();
        row.id                          = templateId;
        row.name                        = "Template Trust";
        characterInterface_.db.AddCharacter(std::move(row));
    }

private:
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface_;
    bahamut::map::ZoneRegistry                                zoneRegistry_;
    bahamut::lua::LuaHost                                     host_;
    bahamut::map::LuaHostMapRuntime                           luaRuntime_;
    bahamut::map::SeededMapRuntime                            runtime_;
    std::uint64_t                                             now_ = 1000;
};

TEST_CASE("Content run ids name each run and reach the area and director", "[map][content][lua][map-runtime-content]")
{
    ContentLifecycleHarness harness;
    REQUIRE(harness.Login(1).Succeeded());
    REQUIRE(harness.Session().contentAreas.size() == 1);
    const std::uint64_t firstRunId = harness.Session().contentAreas.front().runId;
    CHECK(firstRunId != 0);
    CHECK(harness.Number("LIFECYCLE_AREA_RUN_ID") == static_cast<double>(firstRunId));
    CHECK(harness.Number("LIFECYCLE_DIRECTOR_RUN_ID") == static_cast<double>(firstRunId));
    CHECK(harness.RunMarker(firstRunId) == 77.0);

    // The same owner starts a second run in the update that finishes the first.
    harness.Arrive(0);
    harness.Call("armLifecycleFinish", 2);
    harness.Tick();

    const bahamut::map::MapSession& session = harness.Session();
    REQUIRE(session.contentAreas.size() == 2);
    CHECK(session.contentAreas[0].isFinished);
    CHECK_FALSE(session.contentAreas[1].isFinished);
    const std::uint64_t secondRunId = session.contentAreas[1].runId;
    CHECK(secondRunId > firstRunId);
    CHECK(harness.Number("LIFECYCLE_AREA_RUN_ID") == static_cast<double>(secondRunId));
    CHECK(harness.Number("LIFECYCLE_DIRECTOR_RUN_ID") == static_cast<double>(secondRunId));
}

TEST_CASE("Content onDestroy fires once when a duty finishes", "[map][content][lua][map-runtime-content]")
{
    ContentLifecycleHarness harness;
    REQUIRE(harness.Login(1).Succeeded());
    const std::uint64_t runId = harness.Session().contentAreas.front().runId;
    CHECK_FALSE(harness.Number("LIFECYCLE_DESTROYS").has_value());

    harness.Arrive(0);
    harness.Call("armLifecycleFinish", 1);
    harness.Tick();
    CHECK(harness.Session().contentAreas.front().isFinished);
    CHECK(harness.Number("LIFECYCLE_DESTROYS") == 1.0);
    CHECK(harness.Number("LIFECYCLE_DESTROY_RUN_ID") == static_cast<double>(runId));
    CHECK_FALSE(harness.RunMarker(runId).has_value());

    harness.Tick();
    CHECK(harness.Number("LIFECYCLE_DESTROYS") == 1.0);
}

TEST_CASE("Content onDestroy fires once when onCreate fails", "[map][content][lua][map-runtime-content]")
{
    ContentLifecycleHarness              harness;
    const bahamut::map::MapRuntimeResult result = harness.Login(2);

    CHECK_FALSE(result.Succeeded());
    CHECK(result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed);
    CHECK(harness.Session().contentAreas.empty());
    CHECK(harness.Number("LIFECYCLE_FAIL_DESTROYS") == 1.0);
    CHECK(harness.Number("LIFECYCLE_FAIL_RUN_ID").value_or(0.0) != 0.0);
}

TEST_CASE("Content onDestroy fires once when a finished onCreate then fails", "[map][content][lua][map-runtime-content]")
{
    ContentLifecycleHarness              harness;
    const bahamut::map::MapRuntimeResult result = harness.Login(6);

    CHECK_FALSE(result.Succeeded());
    CHECK(harness.Session().contentAreas.empty());
    CHECK(harness.Number("LIFECYCLE_FINISH_FAIL_DESTROYS") == 1.0);
}

TEST_CASE("Content onDestroy fires once when the session ends", "[map][content][lua][map-runtime-content]")
{
    ContentLifecycleHarness harness;
    REQUIRE(harness.Login(1).Succeeded());
    CHECK_FALSE(harness.Number("LIFECYCLE_DESTROYS").has_value());

    REQUIRE(harness.Runtime().ProcessSessionEnd(bahamut::ipc::SessionEnd{ 0x100, MakeDestination(0) }).Succeeded());
    CHECK(harness.Number("LIFECYCLE_DESTROYS") == 1.0);
}

TEST_CASE("The default content onDestroy clears the run when the session ends", "[map][content][lua][map-runtime-content]")
{
    ContentLifecycleHarness harness;
    REQUIRE(harness.Login(5).Succeeded());
    const std::uint64_t runId = harness.Session().contentAreas.front().runId;
    CHECK(harness.RunMarker(runId) == 55.0);

    REQUIRE(harness.Runtime().ProcessSessionEnd(bahamut::ipc::SessionEnd{ 0x100, MakeDestination(0) }).Succeeded());
    CHECK_FALSE(harness.RunMarker(runId).has_value());
}

TEST_CASE("A declared content script is honored over the create call script", "[map][content][lua][map-runtime-content]")
{
    ContentLifecycleHarness harness;
    REQUIRE(harness.Login(3).Succeeded());

    REQUIRE(harness.Session().contentAreas.size() == 1);
    CHECK(harness.Session().contentAreas.front().contentScript == "Probe/Unrelated");
    CHECK(harness.Number("LIFECYCLE_ROUTED_CREATES") == 1.0);
}

TEST_CASE("An exclusive content area refuses a second area", "[map][content][lua][map-runtime-content]")
{
    ContentLifecycleHarness harness;
    REQUIRE(harness.Login(4).Succeeded());
    REQUIRE(harness.Session().contentAreas.size() == 1);
    CHECK_FALSE(harness.Session().contentAreas.front().tickBeforeArrival);

    harness.Arrive(0);
    harness.Call("armLifecycleSecond", 1);
    harness.Tick();

    CHECK(harness.Session().contentAreas.size() == 1);
    CHECK(harness.Number("LIFECYCLE_EXCLUSIVE_CREATES") == 1.0);
}

TEST_CASE("A no-trust content area dismisses trusts and refuses new ones while it lasts", "[map][content][lua][map-runtime-content][map-trust]")
{
    constexpr std::uint32_t kTemplateId = 0x300;
    constexpr std::uint64_t kNow        = 100000;

    // 1 is the probe area, 2 to 4 are the Gridania, Limsa Lominsa and Ul'dah openings.
    const int opening = GENERATE(1, 2, 3, 4);

    ContentLifecycleHarness harness;
    harness.AddTrustTemplate(kTemplateId);
    REQUIRE(harness.Login(1).Succeeded());
    REQUIRE(CompleteZoneIn(harness.Runtime(), 0x100));
    harness.Arrive(0);

    // Ordinary content leaves trusts alone.
    REQUIRE(harness.Runtime().SpawnTrust(0x100, kTemplateId, kNow).has_value());
    REQUIRE(harness.Runtime().SpawnTrust(0x100, kTemplateId, kNow).has_value());
    REQUIRE(harness.Runtime().TrustsOf(0x100).size() == 2);
    harness.Tick();
    CHECK(harness.Runtime().TrustsOf(0x100).size() == 2);

    // The opening's start dismisses them.
    harness.Call("armLifecycleOpening", opening);
    harness.Tick();
    REQUIRE(harness.Session().contentAreas.size() == 2);
    CHECK(harness.Session().contentAreas[1].noTrusts);
    CHECK(harness.Runtime().TrustsOf(0x100).empty());

    // A spawn inside the opening is refused.
    CHECK_FALSE(harness.Runtime().SpawnTrust(0x100, kTemplateId, kNow).has_value());
    CHECK(harness.Runtime().TrustsOf(0x100).empty());

    // Once the opening ends the leader may summon again.
    harness.Arrive(1);
    harness.Call("armLifecycleOpeningFinish", 1);
    harness.Tick();
    REQUIRE(harness.Session().contentAreas[1].isFinished);
    CHECK(harness.Runtime().SpawnTrust(0x100, kTemplateId, kNow).has_value());
}

TEST_CASE("Content that declares no trait keeps trusts and allows summons", "[map][content][lua][map-runtime-content][map-trust]")
{
    constexpr std::uint32_t kTemplateId = 0x300;
    constexpr std::uint64_t kNow        = 100000;

    ContentLifecycleHarness harness;
    harness.AddTrustTemplate(kTemplateId);
    REQUIRE(harness.Login(1).Succeeded());
    REQUIRE(CompleteZoneIn(harness.Runtime(), 0x100));
    harness.Arrive(0);
    REQUIRE(harness.Runtime().SpawnTrust(0x100, kTemplateId, kNow).has_value());

    harness.Call("armLifecycleOpening", 5);
    harness.Tick();
    REQUIRE(harness.Session().contentAreas.size() == 2);
    CHECK_FALSE(harness.Session().contentAreas[1].noTrusts);
    CHECK(harness.Runtime().TrustsOf(0x100).size() == 1);
    CHECK(harness.Runtime().SpawnTrust(0x100, kTemplateId, kNow).has_value());
}

TEST_CASE("A reloaded content script finds the run its predecessor began", "[map][content][lua][map-runtime-content]")
{
    ContentLifecycleHarness harness;
    REQUIRE(harness.Login(1).Succeeded());
    const std::uint64_t runId = harness.Session().contentAreas.front().runId;
    CHECK(harness.Number("LIFECYCLE_CHUNK_LOADS") == 1.0);

    harness.Host().ClearScriptCacheEntry("instances/quests/Probe/LifecycleDuty");
    harness.Arrive(0);
    harness.Tick();

    CHECK(harness.Number("LIFECYCLE_CHUNK_LOADS") == 2.0);
    CHECK(harness.Number("LIFECYCLE_SEEN_MARKER") == 77.0);
    CHECK(harness.RunMarker(runId) == 77.0);
}

// Speeds: xivl-decomp:config/monster_movement_speeds.json
TEST_CASE("Content battle spawn without override uses the class speeds", "[map][map-runtime-content]")
{
    constexpr std::uint32_t kHareClassId           = 2104009U;
    constexpr std::uint32_t kMovementSpeedModifier = 61U;

    bahamut::map::SetMonsterSpeeds(bahamut::map::DecodeMonsterSpeeds(bahamut::map::data::ReadFile("data/monster_speeds.yaml")));
    const std::uint32_t actorId =
        bahamut::map::MakeContentBattleNpcActorId(kGroveZoneId, 0, kGroveCompanionBnpcId);
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(kGroveZoneId));
    bahamut::map::ZoneRegistry zoneRegistry;
    (void)zoneRegistry.AddZone(MakeZone(kGroveZoneId, "fst0Field02"));

    const bahamut::map::MobSpawnPoints       spawnPoints = GroveBattleSpawnPoints();
    bahamut::map::MapContentBattleSpawnPoint hare        = *spawnPoints.FindByBattleNpcId(kGroveCompanionBnpcId);
    hare.actorClassId                                    = kHareClassId;
    hare.classPath                                       = "/Chara/Npc/Monster/Rodent/HareStandard";
    hare.propertyFlags                                   = 23;

    FakeMapLuaRuntime              luaRuntime;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(bahamut::map::MobSpawnPoints({ hare }));
    BAHAMUT_REQUIRE(PrimeGroveContentSession(runtime) != nullptr, "class speed session should prime");

    bahamut::map::MapLuaRuntimeAction spawn = MakeGroveBattleSpawn(kGroveCompanionBnpcId, 0, "");
    spawn.contentActorClassId               = kHareClassId;
    BAHAMUT_REQUIRE(RunGroveEventActions(runtime, luaRuntime, { spawn }).Succeeded(), "class speed spawn should apply");

    bahamut::map::MapSession* session          = runtime.Sessions().GetSession(0x100);
    session->character->currentPrivateArea     = std::string(kGroveAreaName);
    session->character->currentPrivateAreaType = 1;
    std::optional<bahamut::protocol::SubPacket> move =
        BuildPositionUpdatePacket(0x100, 1882.422F, 34.153F, -1018.115F, 1.392F, 2);
    BAHAMUT_REQUIRE(move.has_value(), "class speed move packet should build");

    const auto speeds = [actorId](const std::vector<bahamut::protocol::SubPacket>& sends)
    {
        std::vector<float> result;
        for (const bahamut::protocol::SubPacket& packet : sends)
        {
            if (packet.header.sourceId != actorId || !HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorSpeed))
            {
                continue;
            }
            bahamut::protocol::ByteReader reader(std::span<const std::uint8_t>(packet.payload).subspan(0x80));
            const std::uint32_t           count = reader.ReadUInt32().value_or(0U);
            bahamut::protocol::ByteReader bands(packet.payload);
            for (std::uint32_t index = 0; index < count; ++index)
            {
                result.push_back(bands.ReadFloat32().value_or(-1.0F));
                static_cast<void>(bands.ReadUInt32());
            }
        }
        return result;
    };
    CHECK(speeds(ProcessClientPacket(runtime, *move).clientSends) == std::vector<float>{ 0.0F, 1.2F, 3.7F });

    bahamut::map::MapLuaRuntimeAction mod;
    mod.kind          = bahamut::map::MapLuaRuntimeActionKind::ContentActorSetMod;
    mod.actorId       = actorId;
    mod.modifierId    = kMovementSpeedModifier;
    mod.modifierValue = 0;
    CHECK(speeds(RunGroveEventActions(runtime, luaRuntime, { mod }).clientSends) == std::vector<float>{ 0.0F, 0.0F, 0.0F });
    const bahamut::map::MobState* mob = runtime.Mobs().Get(actorId);
    BAHAMUT_REQUIRE((mob != nullptr && mob->walkSpeed == 0.0 && mob->movementSpeed == 0.0), "an override of 0 should stay immobile");
}
