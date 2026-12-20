#include <catch2/catch_test_macros.hpp>

#include "harness/require.h"
#include "harness/starter_actions.h"
#include "harness/test_game_messages.h"
#include "map/map_runtime_inventory.h"
#include "map_runtime_tests_common.h"
#include "utils/charutils.h"

#include "actor/script/script_actor_init_params.h"
#include "lua/items.h"
#include "lua/lua_host.h"
#include "lua/lua_host_runtime.h"
#include "mob/mob_parts.h"
#include "tests/map/item_change_saves.h"

#include <filesystem>

// The helpers defined in this file are used by this domain only, so they
// carry internal linkage; anything a second domain needs lives in
// map_runtime_tests_common.h instead of being copied here.

TEST_CASE("Login runtime plans and applies zone in", "[map][map-runtime-login]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login runtime setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login runtime stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "login runtime stream should process");
    BAHAMUT_REQUIRE(result.bytesRead == bytes->size(), "login runtime should report consumed bytes");
    BAHAMUT_REQUIRE(result.events.size() == 2, "login runtime should keep packet events");
    BAHAMUT_REQUIRE(result.zoneInPlans.size() == 1, "login runtime should produce one zone-in plan");
    BAHAMUT_REQUIRE(result.zoneInPlans[0].kind == bahamut::map::ZoneInKind::Login, "login runtime should plan login zone-in");
    BAHAMUT_REQUIRE(result.zoneInPlans[0].spawnType == bahamut::map::kLoginZoneInSpawnType, "login runtime should use login spawn type");
    BAHAMUT_REQUIRE(result.zoneInDispatchIntents.size() == 25, "login runtime should emit zone-in dispatch intents");
    BAHAMUT_REQUIRE(result.zoneInDispatchIntents[0].kind == bahamut::map::ZoneInDispatchIntentKind::SetActorIsZoningPacket, "login runtime should start dispatch with zoning packet");
    BAHAMUT_REQUIRE(result.zoneInDispatchIntents.back().kind == bahamut::map::ZoneInDispatchIntentKind::CallLuaOnZoneIn, "login runtime should end dispatch with onZoneIn callback");
    BAHAMUT_REQUIRE(result.zoneInRuntimeActions.size() == 6, "login runtime should apply modeled instance, save, and Lua tail actions");
    BAHAMUT_REQUIRE(result.zoneInRuntimeActions[0].kind == bahamut::map::ZoneInDispatchRuntimeActionKind::SendInstanceUpdate, "login runtime should first apply SendZoneInPackets instance update");
    BAHAMUT_REQUIRE(!result.zoneInRuntimeActions[0].force, "login runtime first instance update should not be forced");
    BAHAMUT_REQUIRE(result.zoneInRuntimeActions[1].kind == bahamut::map::ZoneInDispatchRuntimeActionKind::SavePlayerPosition, "login runtime should save player position after zone packets");
    BAHAMUT_REQUIRE(result.zoneInRuntimeActions[2].kind == bahamut::map::ZoneInDispatchRuntimeActionKind::ClearInstance, "login runtime should apply ClearInstance after zone packets");
    BAHAMUT_REQUIRE(result.zoneInRuntimeActions[3].kind == bahamut::map::ZoneInDispatchRuntimeActionKind::SendInstanceUpdate, "login runtime should apply forced post-clear instance update");
    BAHAMUT_REQUIRE(result.zoneInRuntimeActions[3].force, "login runtime post-clear instance update should be forced");
    BAHAMUT_REQUIRE(result.zoneInRuntimeActions[4].kind == bahamut::map::ZoneInDispatchRuntimeActionKind::UnlockUpdates, "login runtime should apply update unlock");
    BAHAMUT_REQUIRE(result.zoneInRuntimeActions[5].kind == bahamut::map::ZoneInDispatchRuntimeActionKind::CallLuaOnZoneIn, "login runtime should queue onZoneIn action");
    BAHAMUT_REQUIRE(result.zoneInClientSends.size() == 82, "login runtime should materialize known zone-in, player-spawn, item package, equipment, inventory, player-init, and static actor packets");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[0], bahamut::protocol::MapServerOpcode::ChangeShadowActorFlag), "login runtime client sends should start with zoning packet");
    BAHAMUT_REQUIRE(result.zoneInClientSends[0].header.targetId == 0x100, "login runtime client sends should target the session id");
    BAHAMUT_REQUIRE(CountOpcode(result.zoneInClientSends, bahamut::protocol::MapServerOpcode::DeleteAllActors) == 0, "login runtime should not send transfer actor cleanup");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[1], bahamut::protocol::MapServerOpcode::SetDalamud), "login runtime should send Dalamud state before map selection");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[2], bahamut::protocol::MapServerOpcode::SetMusic), "login runtime should send zone music before map selection");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[3], bahamut::protocol::MapServerOpcode::SetWeather), "login runtime should send weather before map selection");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[4], bahamut::protocol::MapServerOpcode::SetMap), "login runtime should select map before player spawn");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[5], bahamut::protocol::MapServerOpcode::AddActor), "login runtime should splice player spawn after SetMap");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[27], bahamut::protocol::MapServerOpcode::ActorInstantiate), "login runtime should send ActorInstantiate before inventory");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[28], bahamut::protocol::MapServerOpcode::InventoryBeginChange), "login runtime should send inventory begin after player spawn");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[29], bahamut::protocol::MapServerOpcode::InventorySetBegin), "login runtime should send first item package after inventory begin");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[41], bahamut::protocol::MapServerOpcode::InventorySetBegin), "login runtime should send equipment update after item packages");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[43], bahamut::protocol::MapServerOpcode::InventoryEndChange), "login runtime should send inventory end after item package slots");
    BAHAMUT_REQUIRE(result.deferredZoneInDispatchIntents.empty(), "login runtime should fully materialize player packet tails");
    BAHAMUT_REQUIRE(session != nullptr, "login runtime should keep session");
    BAHAMUT_REQUIRE((session != nullptr && session->loginReady), "login runtime should mark login ready");
    BAHAMUT_REQUIRE((session != nullptr && session->zoneId == 23001), "login runtime should keep session zone");
    BAHAMUT_REQUIRE((session != nullptr && session->instanceClearCount == 1), "login runtime should apply ClearInstance once");
    BAHAMUT_REQUIRE((session != nullptr && session->instanceUpdateCount == 2), "login runtime should apply both instance updates");
    BAHAMUT_REQUIRE((session != nullptr && session->lastInstanceUpdateForced), "login runtime should record forced post-clear instance update");
    BAHAMUT_REQUIRE((session != nullptr && session->updatesUnlockCount == 1), "login runtime should apply update unlock once");
    BAHAMUT_REQUIRE((session != nullptr && session->zoneInLuaCallCount == 1), "login runtime should queue onZoneIn once");
    BAHAMUT_REQUIRE((session != nullptr && session->lastZoneInLuaZoneId == 23001), "login runtime should preserve onZoneIn zone id");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "login runtime should keep loaded character");
    BAHAMUT_REQUIRE((session != nullptr && session->character->destinationZoneId == 0), "login runtime should leave destination cleared");
    BAHAMUT_REQUIRE(runtime.Players().PlayerCount() == 1, "login runtime should add player to live registry");
    BAHAMUT_REQUIRE(runtime.Players().ZonePlayerCount(23001) == 1, "login runtime should index player by zone");
    BAHAMUT_REQUIRE(runtime.Players().GetPlayer(0x100) != nullptr, "login runtime should expose live player");
    BAHAMUT_REQUIRE(characterInterface.db.callsMatching(bahamut::map::kGetCharacterCoreSql).size() == 1, "login runtime should load character once");
}

TEST_CASE("Login fills a level 50 marauder to its recalculated maximums", "[map][map-runtime-login]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.parameters.mainSkill        = bahamut::ClassId::Mrd;
    character.parameters.mainSkillLevel   = 50;
    character.classLevels.thm             = 0;
    character.classLevels.mrd             = 50;
    // Stale persisted resources, as saved before the level or gear that raised them.
    character.parameters.hpMax = 1900;
    character.parameters.hp    = 400;
    character.parameters.mpMax = 1000;
    character.parameters.mp    = 30;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(character);
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "marauder login packet should build");
    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "marauder login stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    BAHAMUT_REQUIRE(result.Succeeded(), "marauder login stream should process");

    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "marauder login should keep the session");
    const auto expected = bahamut::map::CalculatePlayerResourceGrowth(bahamut::ClassId::Mrd, 50);
    BAHAMUT_REQUIRE(expected.has_value(), "marauder level 50 growth should exist");
    const auto& parameters = session->character->parameters;
    BAHAMUT_REQUIRE(parameters.hpMax > expected->hp, "login should recalculate the level 50 HP maximum");
    BAHAMUT_REQUIRE(parameters.mpMax >= expected->mp, "login should recalculate the level 50 MP maximum");
    BAHAMUT_REQUIRE(parameters.hp == parameters.hpMax, "login should start at maximum HP");
    BAHAMUT_REQUIRE(parameters.mp == parameters.mpMax, "login should start at maximum MP");
}

TEST_CASE("Interrupted starter login repairs missing loadout", "[map][map-runtime-login]")
{
    bahamut::map::CharacterCore character = MakeCharacter(184);
    character.initialTown                 = 3;
    character.tribe                       = 1;
    character.playTime                    = 1;
    character.parameters.mainSkill        = bahamut::ClassId::Gla;
    character.parameters.mainSkillLevel   = 1;
    character.currentJob                  = bahamut::ClassId::Gla;

    for (bahamut::map::CharacterItemPackage& itemPackage : character.itemPackages)
    {
        if (itemPackage.packageId == bahamut::map::kCharacterItemPackageNormal)
        {
            bahamut::map::CharacterInventoryItem undershirt;
            undershirt.serverItemId = 5001;
            undershirt.itemId       = 8040001;
            undershirt.quantity     = 1;
            undershirt.quality      = 1;

            bahamut::map::CharacterInventoryItem undergarment;
            undergarment.serverItemId = 5002;
            undergarment.itemId       = 8060001;
            undergarment.quantity     = 1;
            undergarment.quality      = 1;

            itemPackage.items = { undershirt, undergarment };
        }
    }

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry({ 184 });
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.itemDataEntries = {
        bahamut::map::MapLuaItemEntry{ .itemId = 4030010, .maxStack = 1, .durability = 87840 },
        bahamut::map::MapLuaItemEntry{ .itemId = 8031120, .maxStack = 1, .durability = 25020 },
        bahamut::map::MapLuaItemEntry{ .itemId = 8050245, .maxStack = 1, .durability = 11120 },
        bahamut::map::MapLuaItemEntry{ .itemId = 8080601, .maxStack = 1, .durability = 11120 },
        bahamut::map::MapLuaItemEntry{ .itemId = 8090307, .maxStack = 1, .durability = 18070 }
    };
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    bahamut::map::MapRuntimeResult result =
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true });
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(result.Succeeded(), "starter loadout repair should process session begin");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "starter loadout repair should keep loaded character");
    BAHAMUT_REQUIRE(session->character->activeEquipment.entries.size() == 7, "starter loadout repair should build complete starter equipment");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db).size() == 12, "starter loadout repair should add missing class items and persist equipment");

    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[0].kind == bahamut::map::ItemChangeKind::AddItem, "starter loadout repair should add missing weapon first");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[0].item.itemId == 4030010, "starter loadout repair should add Gladiator weapon");
    BAHAMUT_REQUIRE((SavedItemChangeCalls(characterInterface.db)[0].item.modifiers.has_value() && SavedItemChangeCalls(characterInterface.db)[0].item.modifiers->durability == 87840), "starter loadout repair should persist full weapon condition");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[1].kind == bahamut::map::ItemChangeKind::EquipItem, "starter loadout repair should persist weapon equipment");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[1].packageId == 3, "starter loadout repair should key class equipment to Gladiator");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[8].kind == bahamut::map::ItemChangeKind::AddItem, "starter loadout repair should add missing class gear");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[8].item.itemId == 8090307, "starter loadout repair should add Gladiator waist gear");
    BAHAMUT_REQUIRE((SavedItemChangeCalls(characterInterface.db)[8].item.modifiers.has_value() && SavedItemChangeCalls(characterInterface.db)[8].item.modifiers->durability == 18070), "starter loadout repair should persist full waist condition");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[9].kind == bahamut::map::ItemChangeKind::EquipItem, "starter loadout repair should persist waist equipment");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[9].packageId == 3, "starter loadout repair should key waist equipment to Gladiator");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[10].kind == bahamut::map::ItemChangeKind::EquipItem, "starter loadout repair should persist common undershirt");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[10].packageId == 0, "starter loadout repair should key undershirt to common class");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[11].slot == 11, "starter loadout repair should persist undergarment slot");
    BAHAMUT_REQUIRE(session->character->itemPackages[0].items.size() == 7, "starter loadout repair should keep seven starter items in normal package");
}

TEST_CASE("Login runtime appends forced instance actor spawn", "[map][map-runtime-login]")
{
    bahamut::map::CharacterCore character =
        bahamut::test::MakeTestCharacter(2, 0x100, "Aldric");
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(std::move(character));
    bahamut::map::ZoneRegistry     zoneRegistry = bahamut::test::ProductionZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    std::vector<bahamut::map::ScriptActorSpawnDefinition> actorSpawns =
        bahamut::test::ProductionActorSpawnDefinitions(166);
    const std::size_t actorSpawnCount = actorSpawns.size();
    runtime.SetForcedInstanceActorSpawn(std::move(actorSpawns));
    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "forced instance actor replay setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "forced instance actor spawn stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    BAHAMUT_REQUIRE(result.Succeeded(), "forced instance actor replay login should process");
    BAHAMUT_REQUIRE(result.zoneInRuntimeActions.size() == 6, "forced instance actor spawn should keep runtime tail");
    BAHAMUT_REQUIRE(result.zoneInRuntimeActions[3].kind == bahamut::map::ZoneInDispatchRuntimeActionKind::SendInstanceUpdate, "forced instance actor spawn should use the post-clear instance update");
    BAHAMUT_REQUIRE(result.zoneInRuntimeActions[3].force, "forced instance actor spawn should run only on the forced update");

    constexpr std::size_t kSpawnPacketCount = 55;
    BAHAMUT_REQUIRE(actorSpawnCount == 3, "forced instance actor spawn should use three Gridania static actors");
    BAHAMUT_REQUIRE(result.zoneInClientSends.size() == 139, "forced instance actor replay should append to the Gridania login bundle");
    BAHAMUT_REQUIRE(result.zoneInClientSends.size() >= kSpawnPacketCount, "forced instance actor spawn should append a packet suffix");

    const std::size_t spawnStart = result.zoneInClientSends.size() - kSpawnPacketCount;

    BAHAMUT_REQUIRE(spawnStart == 84, "forced instance actor spawn should follow the core zone-in bundle");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[spawnStart], bahamut::protocol::MapServerOpcode::AddActor), "forced instance actor spawn should start with AddActor");
    BAHAMUT_REQUIRE(result.zoneInClientSends[spawnStart].header.sourceId == bahamut::map::MakeNpcActorId(166, 2), "forced instance actor spawn should start with Gridania Yda actor id");
}

TEST_CASE("Ambient mob spawns visible and ticked", "[map][map-runtime-login]")
{
    bahamut::map::CharacterCore character =
        bahamut::test::MakeTestCharacter(2, 0x100, "Aldric");
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(std::move(character));
    bahamut::map::ZoneRegistry     zoneRegistry = bahamut::test::ProductionZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    std::vector<bahamut::map::ScriptActorSpawnDefinition> templates =
        bahamut::test::ProductionActorSpawnDefinitions(166);
    BAHAMUT_REQUIRE(!templates.empty(), "zone-166 spawn templates should exist");

    constexpr std::uint32_t kZone166 = 166;
    constexpr std::uint32_t kActorNumber =
        bahamut::map::kAmbientMobActorNumberBase + 7;
    const std::uint32_t kActorId = bahamut::map::MakeNpcActorId(kZone166, kActorNumber);

    bahamut::map::AmbientMobSpawn spawn;
    spawn.spawn             = templates[0]; // a valid zone-166 spawn bundle
    spawn.spawn.actorId     = kActorId;
    spawn.spawn.actorNumber = kActorNumber;
    spawn.spawn.zoneId      = kZone166;
    spawn.spawn.battleKind  = bahamut::map::ScriptActorBattleKind::HostileBattleNpc;
    spawn.poolOverrides     = { 50, 4, 4, 4, 4, 4, 4, 4 };
    spawn.isCaster          = false;
    spawn.behaviorFlags     = bahamut::map::MobBehaviorFlags::Aggressive;
    runtime.SetAmbientMobSpawns({ spawn });

    const bahamut::map::MobState* mob = runtime.Mobs().Get(kActorId);
    const bool                    aiRegistered =
        mob != nullptr && mob->zoneId == kZone166 &&
        mob->classId == spawn.spawn.actorClassId && mob->hp == 50 &&
        mob->hpMax == 50 && mob->mp == 4 && mob->mpMax == 4 &&
        mob->level == 1 && mob->strength == 4 && mob->vitality == 4 &&
        mob->dexterity == 4 && mob->intelligence == 4 && mob->mind == 4 &&
        mob->piety == 4 &&
        mob->behaviorFlags == bahamut::map::MobBehaviorFlags::Aggressive;

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        (login.has_value())
            ? MakeStream({ *login })
            : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "ambient mob login stream should build");
    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);

    bool                                spawnedToClient = false;
    const bahamut::protocol::SubPacket* initPacket      = nullptr;
    for (const bahamut::protocol::SubPacket& packet : result.zoneInClientSends)
    {
        if (packet.header.sourceId != kActorId)
        {
            continue;
        }
        if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::AddActor))
        {
            spawnedToClient = true;
        }
        else if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorProperty) && initPacket == nullptr)
        {
            initPacket = &packet;
        }
    }

    std::optional<PropertyView> hpProperty =
        initPacket != nullptr ? FindProperty(*initPacket, "charaWork.parameterSave.hp[0]") : std::nullopt;
    std::optional<PropertyView> hpMaxProperty =
        initPacket != nullptr ? FindProperty(*initPacket, "charaWork.parameterSave.hpMax[0]") : std::nullopt;
    std::optional<PropertyView> mpProperty =
        initPacket != nullptr ? FindProperty(*initPacket, "charaWork.parameterSave.mp") : std::nullopt;
    std::optional<PropertyView> mpMaxProperty =
        initPacket != nullptr ? FindProperty(*initPacket, "charaWork.parameterSave.mpMax") : std::nullopt;
    std::optional<PropertyView> levelProperty =
        initPacket != nullptr ? FindProperty(*initPacket, "charaWork.parameterSave.state_mainSkillLevel") : std::nullopt;

    BAHAMUT_REQUIRE(result.Succeeded(), "ambient mob login should process");
    BAHAMUT_REQUIRE(aiRegistered, "SetAmbientMobSpawns should register resolved level, resources, and attributes");
    BAHAMUT_REQUIRE(spawnedToClient, "a player zoning into the zone should receive the ambient mob AddActor");
    BAHAMUT_REQUIRE(initPacket != nullptr, "a player zoning into the zone should receive the ambient mob init properties");
    BAHAMUT_REQUIRE((hpProperty.has_value() && ReadUInt16At(initPacket->payload, hpProperty->valueOffset) == 50), "ambient mob init properties should carry the composed hp");
    BAHAMUT_REQUIRE((hpMaxProperty.has_value() && ReadUInt16At(initPacket->payload, hpMaxProperty->valueOffset) == 50), "ambient mob init properties should carry the composed hpMax");
    BAHAMUT_REQUIRE((mpProperty.has_value() && ReadUInt16At(initPacket->payload, mpProperty->valueOffset) == 4), "ambient mob init properties should carry the composed mp");
    BAHAMUT_REQUIRE((mpMaxProperty.has_value() && ReadUInt16At(initPacket->payload, mpMaxProperty->valueOffset) == 4), "ambient mob init properties should carry the composed mpMax");
    BAHAMUT_REQUIRE((levelProperty.has_value() && ReadUInt16At(initPacket->payload, levelProperty->valueOffset) == 1), "ambient mob init properties should carry the resolved level");
}

TEST_CASE("Ambient mob operator lifecycle preserves identity and routing", "[map][map-runtime-login]")
{
    bahamut::map::CharacterCore primary =
        bahamut::test::MakeTestCharacter(2, 0x100, "Aldric");
    bahamut::map::CharacterCore peer =
        bahamut::test::MakeTestCharacter(2, 0x200, "Naoki");
    bahamut::map::CharacterCore other =
        bahamut::test::MakeTestCharacter(2, 0x300, "Foreign");
    bahamut::map::CharacterCore otherTwo =
        bahamut::test::MakeTestCharacter(2, 0x400, "Foreign Two");
    bahamut::map::CharacterCore otherThree =
        bahamut::test::MakeTestCharacter(2, 0x500, "Foreign Three");
    bahamut::map::CharacterCore otherFour =
        bahamut::test::MakeTestCharacter(2, 0x600, "Foreign Four");
    const bahamut::map::CharacterPosition spawnPosition = primary.position;

    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(std::move(primary)));
    characterFixtures.push_back(bahamut::test::TestChar::Create(std::move(peer)));
    characterFixtures.push_back(bahamut::test::TestChar::Create(std::move(other)));
    characterFixtures.push_back(bahamut::test::TestChar::Create(std::move(otherTwo)));
    characterFixtures.push_back(bahamut::test::TestChar::Create(std::move(otherThree)));
    characterFixtures.push_back(bahamut::test::TestChar::Create(std::move(otherFour)));

    FakeMapLuaRuntime luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;
    const bahamut::map::ZoneRegistry zoneRegistry =
        bahamut::test::ProductionZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    const auto templates = bahamut::test::ProductionActorSpawnDefinitions(166);
    BAHAMUT_REQUIRE(!templates.empty(), "ambient lifecycle should have a spawn template");

    constexpr std::uint32_t kBnpcId  = 123;
    const std::uint32_t     kActorId = bahamut::map::MakeNpcActorId(
        166, bahamut::map::kAmbientMobActorNumberBase + 17);
    bahamut::map::AmbientMobSpawn spawn;
    spawn.bnpcId            = kBnpcId;
    spawn.spawn             = templates[0];
    spawn.spawn.actorId     = kActorId;
    spawn.spawn.actorNumber = bahamut::map::kAmbientMobActorNumberBase + 17;
    spawn.spawn.zoneId      = 166;
    spawn.spawn.position    = spawnPosition;
    spawn.spawn.battleKind  = bahamut::map::ScriptActorBattleKind::HostileBattleNpc;
    spawn.poolOverrides     = { 50, 4, 4, 4, 4, 4, 4, 4 };
    runtime.SetAmbientMobSpawns({ spawn });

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
        return RunControlThenClientStream(
            runtime,
            std::move(control),
            *bytes);
    };
    auto hasOpcodeFrom = [](const std::vector<bahamut::protocol::SubPacket>& packets,
                            bahamut::protocol::MapServerOpcode               opcode,
                            std::uint32_t                                    actorId)
    {
        return std::any_of(
            packets.begin(), packets.end(), [opcode, actorId](const bahamut::protocol::SubPacket& packet)
            {
                return HasOpcode(packet, opcode) && packet.header.sourceId == actorId;
            });
    };

    luaRuntime.runtimeActions.clear();
    const auto firstLogin = login(0x100);
    BAHAMUT_REQUIRE(firstLogin.Succeeded(), "ambient lifecycle initial login should process");
    BAHAMUT_REQUIRE(runtime.Mobs().Get(kActorId) != nullptr, "ambient lifecycle should begin active");

    luaRuntime.runtimeActions = {
        bahamut::map::MapLuaRuntimeAction{
            .kind        = bahamut::map::MapLuaRuntimeActionKind::WorldManagerDespawnAmbientMob,
            .battleNpcId = kBnpcId }
    };
    const auto peerLogin = login(0x200);
    BAHAMUT_REQUIRE(peerLogin.Succeeded(), "ambient lifecycle despawn should process");
    BAHAMUT_REQUIRE(runtime.Mobs().Get(kActorId) == nullptr, "ambient lifecycle despawn should remove active mob");
    const auto removeResult = runtime.ProcessDrainPendingSends(0x100);
    BAHAMUT_REQUIRE(hasOpcodeFrom(removeResult.clientSends, bahamut::protocol::MapServerOpcode::RemoveActor, kActorId), "ambient lifecycle should route RemoveActor to streamed session");

    luaRuntime.runtimeActions = {
        bahamut::map::MapLuaRuntimeAction{
            .kind        = bahamut::map::MapLuaRuntimeActionKind::WorldManagerSpawnAmbientMob,
            .battleNpcId = kBnpcId }
    };
    const auto respawnLogin = login(0x300);
    BAHAMUT_REQUIRE(respawnLogin.Succeeded(), (respawnLogin.luaRuntimeStatus.message.empty() ? "ambient lifecycle respawn should process" : respawnLogin.luaRuntimeStatus.message));
    BAHAMUT_REQUIRE(runtime.Mobs().Get(kActorId) != nullptr, "ambient lifecycle respawn should restore mob");
    const auto peerSends    = runtime.ProcessDrainPendingSends(0x200);
    const auto primarySends = runtime.ProcessDrainPendingSends(0x100);
    BAHAMUT_REQUIRE(hasOpcodeFrom(peerSends.clientSends, bahamut::protocol::MapServerOpcode::AddActor, kActorId), "ambient lifecycle respawn should AddActor to peer");
    BAHAMUT_REQUIRE(hasOpcodeFrom(primarySends.clientSends, bahamut::protocol::MapServerOpcode::AddActor, kActorId), "ambient lifecycle respawn should AddActor to original session");

    luaRuntime.runtimeActions = {
        bahamut::map::MapLuaRuntimeAction{
            .kind        = bahamut::map::MapLuaRuntimeActionKind::WorldManagerSpawnAmbientMob,
            .battleNpcId = kBnpcId }
    };
    const auto duplicateSpawn = login(0x400);
    BAHAMUT_REQUIRE(runtime.Mobs().Get(kActorId) != nullptr, "duplicate ambient spawn should retain active mob");
    BAHAMUT_REQUIRE((!duplicateSpawn.Succeeded() && duplicateSpawn.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed), "duplicate ambient spawn should fail without mutating active state");
    BAHAMUT_REQUIRE(!runtime.HasPendingSessionSends(0x400), "duplicate ambient spawn should not route foreign packets");

    luaRuntime.runtimeActions = {
        bahamut::map::MapLuaRuntimeAction{
            .kind        = bahamut::map::MapLuaRuntimeActionKind::WorldManagerDespawnAmbientMob,
            .battleNpcId = kBnpcId }
    };
    const auto secondDespawn = login(0x500);
    BAHAMUT_REQUIRE(secondDespawn.Succeeded(), "second ambient despawn should process");
    BAHAMUT_REQUIRE(runtime.Mobs().Get(kActorId) == nullptr, "ambient lifecycle second despawn should remove active mob");
    const auto secondRemove = runtime.ProcessDrainPendingSends(0x200);
    BAHAMUT_REQUIRE(hasOpcodeFrom(secondRemove.clientSends, bahamut::protocol::MapServerOpcode::RemoveActor, kActorId), "ambient lifecycle should route second RemoveActor to peer");

    luaRuntime.runtimeActions = {
        bahamut::map::MapLuaRuntimeAction{
            .kind        = bahamut::map::MapLuaRuntimeActionKind::WorldManagerDespawnAmbientMob,
            .battleNpcId = kBnpcId }
    };
    const auto inactive = login(0x600);
    BAHAMUT_REQUIRE(runtime.Mobs().Get(kActorId) == nullptr, "inactive ambient despawn should remain inactive");
    BAHAMUT_REQUIRE(inactive.Succeeded(), "inactive ambient despawn should cancel pending respawn state");
    BAHAMUT_REQUIRE(!runtime.HasPendingSessionSends(0x600), "inactive ambient despawn should not route a removal packet");
}

static std::vector<bahamut::map::ScriptActorSpawnDefinition> MakePrivateAreaFilterRoster()
{
    const std::vector<bahamut::map::ScriptActorSpawnDefinition> templates =
        bahamut::test::ProductionActorSpawnDefinitions(166);
    const bahamut::map::ScriptActorSpawnDefinition& base = templates[0];

    bahamut::map::ScriptActorSpawnDefinition publicActor = base;
    publicActor.actorId                                  = bahamut::map::MakeNpcActorId(166, 101);
    publicActor.actorNumber                              = 101;
    publicActor.uniqueId                                 = "PublicTownNpc";

    bahamut::map::ScriptActorSpawnDefinition pastLevelOneActor = base;
    pastLevelOneActor.actorId                                  = bahamut::map::MakeNpcActorId(166, 102);
    pastLevelOneActor.actorNumber                              = 102;
    pastLevelOneActor.uniqueId                                 = "PastCastLevelOneNpc";
    pastLevelOneActor.privateAreaName                          = "PrivateAreaMasterPast";
    pastLevelOneActor.privateAreaLevel                         = 1;

    bahamut::map::ScriptActorSpawnDefinition pastLevelTwoActor = base;
    pastLevelTwoActor.actorId                                  = bahamut::map::MakeNpcActorId(166, 103);
    pastLevelTwoActor.actorNumber                              = 103;
    pastLevelTwoActor.uniqueId                                 = "PastCastLevelTwoNpc";
    pastLevelTwoActor.privateAreaName                          = "PrivateAreaMasterPast";
    pastLevelTwoActor.privateAreaLevel                         = 2;

    return { publicActor, pastLevelOneActor, pastLevelTwoActor };
}

static std::vector<bahamut::map::ScriptActorSpawnDefinition> MakePrivateAreaArrivalRoster(
    std::uint32_t zoneId,
    std::uint32_t privateAreaLevel,
    std::size_t   actorCount)
{
    const std::vector<bahamut::map::ScriptActorSpawnDefinition> templates =
        bahamut::test::ProductionActorSpawnDefinitions(166);
    const bahamut::map::ScriptActorSpawnDefinition& base = templates[0];

    std::vector<bahamut::map::ScriptActorSpawnDefinition> roster;
    roster.reserve(actorCount + 2);
    for (std::size_t index = 0; index < actorCount; ++index)
    {
        bahamut::map::ScriptActorSpawnDefinition actor = base;
        actor.actorNumber                              = static_cast<std::uint32_t>(101 + index);
        actor.actorId                                  = bahamut::map::MakeNpcActorId(zoneId, actor.actorNumber);
        actor.uniqueId                                 = "PrivateAreaNpc" + std::to_string(index);
        actor.zoneId                                   = zoneId;
        actor.privateAreaName                          = "PrivateAreaMasterPast";
        actor.privateAreaLevel                         = privateAreaLevel;
        roster.push_back(std::move(actor));
    }

    bahamut::map::ScriptActorSpawnDefinition publicDecoy = base;
    publicDecoy.actorNumber                              = 501;
    publicDecoy.actorId                                  = bahamut::map::MakeNpcActorId(zoneId, publicDecoy.actorNumber);
    publicDecoy.uniqueId                                 = "PublicDecoy";
    publicDecoy.zoneId                                   = zoneId;
    roster.push_back(std::move(publicDecoy));

    bahamut::map::ScriptActorSpawnDefinition otherLevelDecoy = base;
    otherLevelDecoy.actorNumber                              = 502;
    otherLevelDecoy.actorId                                  = bahamut::map::MakeNpcActorId(zoneId, otherLevelDecoy.actorNumber);
    otherLevelDecoy.uniqueId                                 = "OtherPrivateAreaLevelDecoy";
    otherLevelDecoy.zoneId                                   = zoneId;
    otherLevelDecoy.privateAreaName                          = "PrivateAreaMasterPast";
    otherLevelDecoy.privateAreaLevel                         = privateAreaLevel + 1;
    roster.push_back(std::move(otherLevelDecoy));

    return roster;
}

TEST_CASE("Forced instance actor spawn filters to matching private area", "[map][map-runtime-login]")
{
    bahamut::map::CharacterCore character =
        bahamut::test::MakeTestCharacter(2, 0x100, "Aldric");
    character.currentPrivateArea     = "PrivateAreaMasterPast";
    character.currentPrivateAreaType = 1;
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(std::move(character));
    bahamut::map::ZoneRegistry     zoneRegistry = bahamut::test::ProductionZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    runtime.SetForcedInstanceActorSpawn(MakePrivateAreaFilterRoster());

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        (login.has_value())
            ? MakeStream({ *login })
            : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "private-area replay filter login stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);

    BAHAMUT_REQUIRE(result.Succeeded(), "private-area replay filter login should process");
    BAHAMUT_REQUIRE(!ContainsAddActorFromSource(result.zoneInClientSends, bahamut::map::MakeNpcActorId(166, 101)), "a PrivateAreaMasterPast level-1 session should not see the public row");
    BAHAMUT_REQUIRE(ContainsAddActorFromSource(result.zoneInClientSends, bahamut::map::MakeNpcActorId(166, 102)), "a PrivateAreaMasterPast level-1 session should see the matching PA row");
    BAHAMUT_REQUIRE(!ContainsAddActorFromSource(result.zoneInClientSends, bahamut::map::MakeNpcActorId(166, 103)), "a PrivateAreaMasterPast level-1 session should not see a different level's PA row");
}

TEST_CASE("Forced instance actor spawn filters to public for public session", "[map][map-runtime-login]")
{
    bahamut::map::CharacterCore character =
        bahamut::test::MakeTestCharacter(2, 0x100, "Aldric");
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(std::move(character));
    bahamut::map::ZoneRegistry     zoneRegistry = bahamut::test::ProductionZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    runtime.SetForcedInstanceActorSpawn(MakePrivateAreaFilterRoster());

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        (login.has_value())
            ? MakeStream({ *login })
            : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "public replay filter login stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);

    BAHAMUT_REQUIRE(result.Succeeded(), "public replay filter login should process");
    BAHAMUT_REQUIRE(ContainsAddActorFromSource(result.zoneInClientSends, bahamut::map::MakeNpcActorId(166, 101)), "a public session should see the public row");
    BAHAMUT_REQUIRE(!ContainsAddActorFromSource(result.zoneInClientSends, bahamut::map::MakeNpcActorId(166, 102)), "a public session should not see a PrivateAreaMasterPast row");
    BAHAMUT_REQUIRE(!ContainsAddActorFromSource(result.zoneInClientSends, bahamut::map::MakeNpcActorId(166, 103)), "a public session should not see a different level's PrivateAreaMasterPast row");
}

TEST_CASE("Zone in spawn gates far actor then streams on approach", "[map][map-runtime-login]")
{
    bahamut::map::CharacterCore character =
        bahamut::test::MakeTestCharacter(2, 0x100, "Aldric");
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(std::move(character));
    bahamut::map::ZoneRegistry     zoneRegistry = bahamut::test::ProductionZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    const std::vector<bahamut::map::ScriptActorSpawnDefinition> templates =
        bahamut::test::ProductionActorSpawnDefinitions(166);

    bahamut::map::ScriptActorSpawnDefinition nearActor = templates[0];

    bahamut::map::ScriptActorSpawnDefinition farActor = templates[0];
    farActor.actorNumber                              = 201;
    farActor.actorId                                  = bahamut::map::MakeNpcActorId(166, farActor.actorNumber);
    farActor.uniqueId                                 = "FarZoneInActor";
    farActor.position.x += 200.0;

    runtime.SetForcedInstanceActorSpawn({ nearActor, farActor });

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    loginBytes =
        (login.has_value())
            ? MakeStream({ *login })
            : std::nullopt;
    BAHAMUT_REQUIRE(loginBytes.has_value(), "zone-in proximity gate login stream should build");

    bahamut::map::QuestEnpc enpc;
    enpc.actorClassId  = farActor.actorClassId;
    enpc.questFlagType = 1; // Map "!" marker
    enpc.isTalkEnabled = true;
    bahamut::map::Quest quest;
    quest.questId = 110003;
    static_cast<void>(quest.state.AddEnpc(enpc));

    bahamut::map::MapRuntimeResult sessionBeginResult =
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true });
    bahamut::map::MapSession* preLoginSession = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(preLoginSession != nullptr, "zone-in proximity gate session-begin should create a session");
    preLoginSession->activeQuests.emplace(quest.questId, std::move(quest));

    bahamut::map::MapRuntimeResult loginResult =
        RunControlThenClientStream(runtime, std::move(sessionBeginResult), *loginBytes);
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(loginResult.Succeeded(), "zone-in proximity gate login should process");
    BAHAMUT_REQUIRE(ContainsAddActorFromSource(loginResult.zoneInClientSends, nearActor.actorId), "zone-in burst should still ship the near actor");
    BAHAMUT_REQUIRE(!ContainsAddActorFromSource(loginResult.zoneInClientSends, farActor.actorId), "zone-in burst should gate out the far actor by proximity");
    BAHAMUT_REQUIRE(CountOpcode(loginResult.zoneInClientSends, bahamut::protocol::MapServerOpcode::SetActorQuestGraphic) == 0, "zone-in burst should not ship the continuous streamer's quest-icon rider even with quest data already live");
    BAHAMUT_REQUIRE((session != nullptr && std::find(session->streamedActorIds.begin(), session->streamedActorIds.end(), nearActor.actorId) != session->streamedActorIds.end()), "zone-in should record the shipped near actor as streamed");
    BAHAMUT_REQUIRE((session != nullptr && std::find(session->streamedActorIds.begin(), session->streamedActorIds.end(), farActor.actorId) == session->streamedActorIds.end()), "zone-in should not mark the culled far actor as streamed, or it would never catch up later");

    std::optional<bahamut::protocol::SubPacket> approach = BuildPositionUpdatePacket(
        0x100,
        static_cast<float>(farActor.position.x),
        static_cast<float>(farActor.position.y),
        static_cast<float>(farActor.position.z),
        1.5F,
        2);
    BAHAMUT_REQUIRE(approach.has_value(), "zone-in proximity gate approach packet should build");

    bahamut::map::MapRuntimeResult approachResult = ProcessClientPacket(runtime, *approach);
    session                                       = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(approachResult.Succeeded(), "zone-in proximity gate approach should process");
    BAHAMUT_REQUIRE(ContainsAddActorFromSource(approachResult.clientSends, farActor.actorId), "the continuous streamer should deliver the far actor once the player closes within radius");
    BAHAMUT_REQUIRE(CountOpcode(approachResult.clientSends, bahamut::protocol::MapServerOpcode::SetActorQuestGraphic) == 1, "the continuous streamer should re-assert the far actor's quest-icon rider");
    BAHAMUT_REQUIRE((session != nullptr && std::find(session->streamedActorIds.begin(), session->streamedActorIds.end(), farActor.actorId) != session->streamedActorIds.end()), "the far actor should be recorded as streamed once delivered");
}

// Positional specs use zone manifest order: battle NPC, pool, class, unique ID.
struct ContentStreamActorSpec
{
    std::uint32_t    battleNpcId;
    std::uint32_t    poolId;
    std::uint32_t    actorClassId;
    std::string_view uniqueId;
    // The defaults are the battle-NPC roster shape every earlier case seeds;
    // a spawnActor content actor overrides both.
    bool             isBattleNpc = true;
    std::string_view displayName;
};

// Puts a logged-in session inside a content area holding the given actors and
// returns the runtime result of one position update (which drives the stream).
struct ContentStreamFixture
{
    bahamut::map::MapSession*  session = nullptr;
    std::vector<std::uint32_t> actorIds;
    bool                       ready = false;
};

static ContentStreamFixture SeedContentAreaStreamSession(
    bahamut::map::MapRuntime&               runtime,
    std::uint32_t                           zoneId,
    std::string_view                        areaName,
    std::span<const ContentStreamActorSpec> specs)
{
    ContentStreamFixture fixture;

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    loginBytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    if (!loginBytes.has_value())
    {
        return fixture;
    }

    bahamut::map::MapRuntimeResult loginResult = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *loginBytes);
    if (!loginResult.Succeeded())
    {
        return fixture;
    }

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    if (session == nullptr || !session->character.has_value())
    {
        return fixture;
    }
    fixture.session = session;

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = 0;
    contentArea.ownerSessionId  = 0x100;
    contentArea.starterActorId  = session->character->id;
    contentArea.parentZoneId    = zoneId;
    contentArea.privateAreaType = 1;
    contentArea.areaName        = std::string(areaName);
    contentArea.directorActorId = bahamut::map::MakeDirectorActorId(zoneId, 0);

    for (const ContentStreamActorSpec& spec : specs)
    {
        bahamut::map::MapContentActorState actor;
        actor.contentAreaId = 0;
        actor.actorNumber   = spec.battleNpcId;
        actor.actorId       = bahamut::map::MakeContentBattleNpcActorId(
            zoneId, contentArea.instanceSlot, spec.battleNpcId);
        actor.actorClassId    = spec.actorClassId;
        actor.battleNpcId     = spec.battleNpcId;
        actor.battleNpcPoolId = spec.poolId;
        actor.isBattleNpc     = spec.isBattleNpc;
        actor.uniqueId        = std::string(spec.uniqueId);
        if (!spec.displayName.empty())
        {
            actor.customDisplayName = std::string(spec.displayName);
        }
        actor.position = bahamut::map::CharacterPosition{ 0.000, 0.000, 0.000, 0.000 };
        fixture.actorIds.push_back(actor.actorId);
        contentArea.spawnedActorIds.push_back(actor.actorId);
        contentArea.spawnedActors.push_back(std::move(actor));
    }

    session->contentAreas.push_back(std::move(contentArea));
    session->character->currentPrivateArea     = std::string(areaName);
    session->character->currentPrivateAreaType = 1;

    fixture.ready = true;
    return fixture;
}

// Position updates stream an unseen coliseum actor without sending it twice.
TEST_CASE("Continuous stream late spawns Man0u1 coliseum actor", "[map][map-runtime-login]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(209));
    bahamut::map::ZoneRegistry zoneRegistry;
    (void)zoneRegistry.AddZone(MakeZone(209, "wil0Town01a"));
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    constexpr ContentStreamActorSpec kSpecs[] = {
        { 209000, 16, 2280157, "Tourney_Gladiator" },
    };
    ContentStreamFixture fixture =
        SeedContentAreaStreamSession(runtime, 209, "SimpleContentMan0u101", kSpecs);
    BAHAMUT_REQUIRE(fixture.ready, "coliseum content stream fixture should seed");

    const std::uint32_t     gladiatorActorId = fixture.actorIds[0];
    bahamut::map::MobState& mob              = runtime.Mobs().GetOrCreate(gladiatorActorId);
    mob.actorId                              = gladiatorActorId;
    mob.zoneId                               = 209;
    mob.hp                                   = 700;
    mob.hpMax                                = 1000;
    mob.position                             = bahamut::map::CharacterPosition{ -170.794, 174.984, 160.326, -1.580 };

    std::optional<bahamut::protocol::SubPacket> move =
        BuildPositionUpdatePacket(0x100, -199.878F, 175.024F, 160.217F, 1.549F, 2);
    BAHAMUT_REQUIRE(move.has_value(), "coliseum content stream move packet should build");

    bahamut::map::MapRuntimeResult firstResult = ProcessClientPacket(runtime, *move);
    BAHAMUT_REQUIRE(firstResult.Succeeded(), "coliseum content stream tick should process");
    BAHAMUT_REQUIRE(ContainsAddActorFromSource(firstResult.clientSends, gladiatorActorId), "a session inside the coliseum content area should receive the gladiator");
    BAHAMUT_REQUIRE(std::find(fixture.session->streamedActorIds.begin(), fixture.session->streamedActorIds.end(), gladiatorActorId) != fixture.session->streamedActorIds.end(), "the streamed gladiator should be recorded");

    bahamut::map::MapRuntimeResult secondResult = ProcessClientPacket(runtime, *move);
    BAHAMUT_REQUIRE(secondResult.Succeeded(), "coliseum content stream repeat tick should process");
    BAHAMUT_REQUIRE(!ContainsAddActorFromSource(secondResult.clientSends, gladiatorActorId), "the content stream should not re-send an actor it already delivered");
}

// The escort area needs a metadata row per spawned class or the definition
// builder drops the actor.
TEST_CASE("Continuous stream late spawns Man0u1 escort actors", "[map][map-runtime-login]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(170));
    bahamut::map::ZoneRegistry zoneRegistry;
    (void)zoneRegistry.AddZone(MakeZone(170, "wil0Field01"));
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    constexpr ContentStreamActorSpec kSpecs[] = {
        { 170000, 17, 2290008, "Escort_Flhaminn" },
        { 170001, 18, 2204010, "Chinchilla" },
        { 170009, 13, 1290003, "Escort_Ring" },
    };
    ContentStreamFixture fixture =
        SeedContentAreaStreamSession(runtime, 170, "SimpleContentMan0u102", kSpecs);
    BAHAMUT_REQUIRE(fixture.ready, "escort content stream fixture should seed");

    std::optional<bahamut::protocol::SubPacket> move =
        BuildPositionUpdatePacket(0x100, -34.5F, 183.0F, -68.9F, 0.0F, 2);
    BAHAMUT_REQUIRE(move.has_value(), "escort content stream move packet should build");

    bahamut::map::MapRuntimeResult result = ProcessClientPacket(runtime, *move);
    BAHAMUT_REQUIRE(result.Succeeded(), "escort content stream tick should process");

    for (std::uint32_t actorId : fixture.actorIds)
    {
        BAHAMUT_REQUIRE(ContainsAddActorFromSource(result.clientSends, actorId), "every escort content actor should reach the client");
    }
}

// The deck duel area needs a metadata row per duelist class or the definition
// builder drops the actor and the player watches an invisible pair fight.
TEST_CASE("Continuous stream late spawns Man2l0 duel actors", "[map][map-runtime-login]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(192));
    bahamut::map::ZoneRegistry zoneRegistry;
    (void)zoneRegistry.AddZone(MakeZone(192, "ocn1Battle01"));
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    constexpr ContentStreamActorSpec kSpecs[] = {
        { 192000, 22, 2290011, "Emerick" },
        { 192001, 23, 2290012, "Merodaulyn" },
    };
    ContentStreamFixture fixture =
        SeedContentAreaStreamSession(runtime, 192, "SimpleContentMan2l001", kSpecs);
    BAHAMUT_REQUIRE(fixture.ready, "deck duel content stream fixture should seed");

    const std::uint32_t     emerickActorId = fixture.actorIds[0];
    bahamut::map::MobState& emerick        = runtime.Mobs().GetOrCreate(emerickActorId);
    emerick.actorId                        = emerickActorId;
    emerick.zoneId                         = 192;
    emerick.hp                             = 1500;
    emerick.hpMax                          = 1500;
    emerick.position                       = bahamut::map::CharacterPosition{ 1823.832, 16.352, 1841.809, 0.004 };

    const std::uint32_t     merodaulynActorId = fixture.actorIds[1];
    bahamut::map::MobState& merodaulyn        = runtime.Mobs().GetOrCreate(merodaulynActorId);
    merodaulyn.actorId                        = merodaulynActorId;
    merodaulyn.zoneId                         = 192;
    merodaulyn.hp                             = 1500;
    merodaulyn.hpMax                          = 1500;
    merodaulyn.position                       = bahamut::map::CharacterPosition{ 1823.838, 16.352, 1843.863, -3.137 };

    std::optional<bahamut::protocol::SubPacket> move =
        BuildPositionUpdatePacket(0x100, 1829.296F, 16.347F, 1825.281F, -0.023F, 2);
    BAHAMUT_REQUIRE(move.has_value(), "deck duel content stream move packet should build");

    bahamut::map::MapRuntimeResult firstResult = ProcessClientPacket(runtime, *move);
    BAHAMUT_REQUIRE(firstResult.Succeeded(), "deck duel content stream tick should process");
    for (std::uint32_t actorId : fixture.actorIds)
    {
        BAHAMUT_REQUIRE(ContainsAddActorFromSource(firstResult.clientSends, actorId), "a session inside the deck duel content area should receive both duelists");
        BAHAMUT_REQUIRE(std::find(fixture.session->streamedActorIds.begin(), fixture.session->streamedActorIds.end(), actorId) != fixture.session->streamedActorIds.end(), "each streamed duelist should be recorded");
    }

    bahamut::map::MapRuntimeResult secondResult = ProcessClientPacket(runtime, *move);
    BAHAMUT_REQUIRE(secondResult.Succeeded(), "deck duel content stream repeat tick should process");
    BAHAMUT_REQUIRE((!ContainsAddActorFromSource(secondResult.clientSends, emerickActorId) && !ContainsAddActorFromSource(secondResult.clientSends, merodaulynActorId)), "the content stream should not re-send a duelist it already delivered");
}

// The Spirit of the Wood area needs a metadata row per roster class or the
// definition builder drops the actor and the player fights an invisible
// elemental beside invisible allies.
TEST_CASE("Continuous stream late spawns Man2g0 fight actors", "[map][map-runtime-login]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(153));
    bahamut::map::ZoneRegistry zoneRegistry;
    (void)zoneRegistry.AddZone(MakeZone(153, "fst0Field04"));
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    constexpr ContentStreamActorSpec kSpecs[] = {
        { 153000, 24, 2290015, "Grinnaux" },
        { 153001, 25, 2290016, "Handeloup" },
        { 153002, 26, 2290017, "Tkebbe" },
        { 153003, 27, 1000608, "Spirit_Of_The_Wood" },
        { 153007, 28, 2290099, "Oapppesi" },
    };
    ContentStreamFixture fixture =
        SeedContentAreaStreamSession(runtime, 153, "SimpleContentMan2g001", kSpecs);
    BAHAMUT_REQUIRE(fixture.ready, "Spirit of the Wood content stream fixture should seed");

    struct RosterSeed
    {
        bahamut::map::CharacterPosition position;
        std::uint32_t                   hp;
    };

    // Positions and hp are the authored spawn and template
    // rows for spawns 153000-153003 and 153007.
    const std::array<RosterSeed, 5> kRoster = { {
        { bahamut::map::CharacterPosition{ -2009.278, -11.894, -931.778, -2.419 }, 1500 },
        { bahamut::map::CharacterPosition{ -2008.337, -11.846, -933.208, -2.243 }, 1500 },
        { bahamut::map::CharacterPosition{ -2007.933, -11.759, -935.472, -1.849 }, 1500 },
        { bahamut::map::CharacterPosition{ -2017.339, -11.072, -947.748, 0.039 }, 900 },
        { bahamut::map::CharacterPosition{ -2013.375, -11.986, -926.686, -2.953 }, 1500 },
    } };

    for (std::size_t index = 0; index < kRoster.size(); ++index)
    {
        bahamut::map::MobState& mob =
            runtime.Mobs().GetOrCreate(fixture.actorIds[index]);
        mob.actorId  = fixture.actorIds[index];
        mob.zoneId   = 153;
        mob.hp       = kRoster[index].hp;
        mob.hpMax    = kRoster[index].hp;
        mob.position = kRoster[index].position;
    }

    // The duty entry point, inside the 50-yalm stream radius of all five.
    std::optional<bahamut::protocol::SubPacket> move =
        BuildPositionUpdatePacket(0x100, -2011.420F, -11.679F, -916.309F, -2.815F, 2);
    BAHAMUT_REQUIRE(move.has_value(), "Spirit of the Wood content stream move packet should build");

    bahamut::map::MapRuntimeResult firstResult = ProcessClientPacket(runtime, *move);
    BAHAMUT_REQUIRE(firstResult.Succeeded(), "Spirit of the Wood content stream tick should process");
    for (std::uint32_t actorId : fixture.actorIds)
    {
        BAHAMUT_REQUIRE(ContainsAddActorFromSource(firstResult.clientSends, actorId), "a session inside the Spirit of the Wood area should receive every roster actor");
        BAHAMUT_REQUIRE(std::find(fixture.session->streamedActorIds.begin(), fixture.session->streamedActorIds.end(), actorId) != fixture.session->streamedActorIds.end(), "each streamed roster actor should be recorded");
    }

    // O-App-Pesi has no actor_class_graphic row, so the spawn metadata array
    // is the gear on the wire; a placeholder there is an untextured mannequin.
    constexpr std::size_t              kMainHandAppearanceSlot = 5;
    constexpr std::size_t              kBodyAppearanceSlot     = 13;
    const std::optional<std::uint32_t> oAppPesiMainHand        = FindSetActorAppearanceSlotFromSource(
        firstResult.clientSends,
        fixture.actorIds[4],
        kMainHandAppearanceSlot);
    const std::optional<std::uint32_t> oAppPesiBody = FindSetActorAppearanceSlotFromSource(
        firstResult.clientSends,
        fixture.actorIds[4],
        kBodyAppearanceSlot);
    BAHAMUT_REQUIRE((oAppPesiMainHand.has_value() && *oAppPesiMainHand == 347081758U), "O-App-Pesi should stream main hand 347081758 in the MainHand appearance slot");
    BAHAMUT_REQUIRE((oAppPesiBody.has_value() && *oAppPesiBody == 1921U), "O-App-Pesi should stream 1921 in the Body appearance slot");

    bahamut::map::MapRuntimeResult secondResult = ProcessClientPacket(runtime, *move);
    BAHAMUT_REQUIRE(secondResult.Succeeded(), "Spirit of the Wood content stream repeat tick should process");
    for (std::uint32_t actorId : fixture.actorIds)
    {
        BAHAMUT_REQUIRE(!ContainsAddActorFromSource(secondResult.clientSends, actorId), "the content stream should not re-send a roster actor it already delivered");
    }
}

// Zone 170 carries the escort area as well, so this case also proves the
// second area resolves its own metadata arm rather than the escort's.
TEST_CASE("Continuous stream late spawns Man2u0 fight actors", "[map][map-runtime-login]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(170));
    bahamut::map::ZoneRegistry zoneRegistry;
    (void)zoneRegistry.AddZone(MakeZone(170, "wil0Field01"));
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    constexpr ContentStreamActorSpec kSpecs[] = {
        { 170010, 10, 2290003, "Niellefresne" },
        { 170011, 29, 2290014, "Greinfarr" },
        { 170012, 30, 2202106, "Minemite" },
    };
    ContentStreamFixture fixture =
        SeedContentAreaStreamSession(runtime, 170, "SimpleContentMan2u001", kSpecs);
    BAHAMUT_REQUIRE(fixture.ready, "minemite fight content stream fixture should seed");

    struct RosterSeed
    {
        bahamut::map::CharacterPosition position;
        std::uint32_t                   hp;
    };

    // Positions and hp are the authored spawn and template
    // rows for Niellefresne, Greinfarr and the first Minemite.
    const std::array<RosterSeed, 3> kRoster = { {
        { bahamut::map::CharacterPosition{ -119.108, 215.858, -770.667, 0.604 }, 2000 },
        { bahamut::map::CharacterPosition{ -116.000, 215.623, -764.000, -2.634 }, 3000 },
        { bahamut::map::CharacterPosition{ -94.500, 215.811, -768.500, -1.571 }, 420 },
    } };

    for (std::size_t index = 0; index < kRoster.size(); ++index)
    {
        bahamut::map::MobState& mob =
            runtime.Mobs().GetOrCreate(fixture.actorIds[index]);
        mob.actorId  = fixture.actorIds[index];
        mob.zoneId   = 170;
        mob.hp       = kRoster[index].hp;
        mob.hpMax    = kRoster[index].hp;
        mob.position = kRoster[index].position;
    }

    // The duty landing point, inside the 50-yalm stream radius of all three.
    std::optional<bahamut::protocol::SubPacket> move =
        BuildPositionUpdatePacket(0x100, -117.242F, 215.653F, -769.757F, 1.442F, 2);
    BAHAMUT_REQUIRE(move.has_value(), "minemite fight content stream move packet should build");

    bahamut::map::MapRuntimeResult firstResult = ProcessClientPacket(runtime, *move);
    BAHAMUT_REQUIRE(firstResult.Succeeded(), "minemite fight content stream tick should process");

    for (std::uint32_t actorId : fixture.actorIds)
    {
        BAHAMUT_REQUIRE(ContainsAddActorFromSource(firstResult.clientSends, actorId), "a session inside the minemite fight area should receive every roster actor");
        BAHAMUT_REQUIRE(std::find(fixture.session->streamedActorIds.begin(), fixture.session->streamedActorIds.end(), actorId) != fixture.session->streamedActorIds.end(), "each streamed minemite fight actor should be recorded");
    }

    bahamut::map::MapRuntimeResult secondResult = ProcessClientPacket(runtime, *move);
    BAHAMUT_REQUIRE(secondResult.Succeeded(), "minemite fight content stream repeat tick should process");
    for (std::uint32_t actorId : fixture.actorIds)
    {
        BAHAMUT_REQUIRE(!ContainsAddActorFromSource(secondResult.clientSends, actorId), "the content stream should not re-send a minemite fight actor it already delivered");
    }
}

static void ExpectEscortRingStreamsExitAndCautionCircles(
    const bahamut::map::MapRuntimeResult& result,
    std::uint32_t                         ringActorId,
    std::string_view                      label)
{
    // The ring streams class 1290003's radii as outward exit and caution
    // circles; the 0x016F payload is radius at 0x00, direction flag at 0x10
    // (0x11 outwards), silent at 0x12 and the name at 0x13.
    constexpr std::size_t  kCircleRadiusOffset = 0x00;
    constexpr std::size_t  kCircleFlagOffset   = 0x10;
    constexpr std::size_t  kCircleSilentOffset = 0x12;
    constexpr std::size_t  kCircleNameOffset   = 0x13;
    constexpr std::uint8_t kCircleOutwardsFlag = 0x11;
    constexpr std::size_t  kStatusTypeOffset   = 0x04;
    constexpr std::size_t  kStatusNameOffset   = 0x05;

    const auto namedAt = [](const bahamut::protocol::SubPacket& packet,
                            std::size_t                         offset,
                            std::string_view                    name)
    {
        return PayloadMatchesString(packet, offset, name) &&
               packet.payload.size() > offset + name.size() &&
               packet.payload[offset + name.size()] == 0;
    };

    std::size_t                circleCount   = 0;
    std::size_t                pushEnables   = 0;
    bool                       exitCircle    = false;
    bool                       cautionCircle = false;
    bool                       exitEnable    = false;
    bool                       cautionEnable = false;
    std::optional<std::size_t> firstCircle;
    std::optional<std::size_t> exitCircleIndex;
    std::optional<std::size_t> cautionCircleIndex;
    std::optional<std::size_t> ringInstantiate;
    for (std::size_t index = 0; index < result.clientSends.size(); ++index)
    {
        const bahamut::protocol::SubPacket& packet = result.clientSends[index];
        if (packet.header.sourceId != ringActorId)
        {
            continue;
        }
        if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetPushEventConditionWithCircle))
        {
            ++circleCount;
            if (!firstCircle.has_value())
            {
                firstCircle = index;
            }
            const std::optional<float> radius = ReadFloat32At(packet.payload, kCircleRadiusOffset);
            const bool                 outwardSilent =
                ReadUInt8At(packet.payload, kCircleFlagOffset) == kCircleOutwardsFlag &&
                ReadUInt8At(packet.payload, kCircleSilentOffset) == 1;
            if (namedAt(packet, kCircleNameOffset, "exit"))
            {
                exitCircleIndex = exitCircleIndex.value_or(index);
                exitCircle      = exitCircle || (radius == 60.0F && outwardSilent);
            }
            else if (namedAt(packet, kCircleNameOffset, "caution"))
            {
                cautionCircleIndex = cautionCircleIndex.value_or(index);
                cautionCircle      = cautionCircle || (radius == 50.0F && outwardSilent);
            }
        }
        else if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetEventStatus) &&
                 ReadUInt8At(packet.payload, kStatusTypeOffset) == bahamut::protocol::map::kSetEventStatusPush)
        {
            ++pushEnables;
            const bool enabled = ReadUInt8At(packet.payload, 0x00) == 1;
            exitEnable         = exitEnable || (enabled && namedAt(packet, kStatusNameOffset, "exit"));
            cautionEnable      = cautionEnable || (enabled && namedAt(packet, kStatusNameOffset, "caution"));
        }
        else if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::ActorInstantiate) &&
                 !ringInstantiate.has_value())
        {
            ringInstantiate = index;
        }
    }

    const std::string prefix = std::string(label) + ": ";
    BAHAMUT_REQUIRE(circleCount == 2, prefix + "the escort ring should stream exactly two push circles");
    BAHAMUT_REQUIRE(exitCircle, prefix + "the escort ring should stream an outward silent exit circle of radius 60");
    BAHAMUT_REQUIRE(cautionCircle, prefix + "the escort ring should stream an outward silent caution circle of radius 50");
    BAHAMUT_REQUIRE((exitCircleIndex.has_value() && cautionCircleIndex.has_value() && *exitCircleIndex < *cautionCircleIndex), prefix + "the escort ring exit circle should precede its caution circle");
    BAHAMUT_REQUIRE((pushEnables == 2 && exitEnable && cautionEnable), prefix + "the escort ring should enable exactly its exit and caution pushes");
    BAHAMUT_REQUIRE((firstCircle.has_value() && ringInstantiate.has_value() && *firstCircle < *ringInstantiate), prefix + "the escort ring circles should precede its ActorInstantiate");
}

// Zone 151 needs a spawn arm, or the whole man206 roster spawns server-side
// and reaches no client. The sylph proves a spawnActor station and the companion
// the pool-87 battle row stream from the same arm; the SNpc spawnActor shape
// stays covered by TestCompanionSpawnBandResolvesInEveryContentArea.
TEST_CASE("Continuous stream late spawns Man206 grove actors", "[map][map-runtime-login]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(151));
    bahamut::map::ZoneRegistry zoneRegistry;
    (void)zoneRegistry.AddZone(MakeZone(151, "fst0Field02"));
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    constexpr ContentStreamActorSpec kSpecs[] = {
        { 151000, 83, 2280004, "Man206_North_Retiarius_1" },
        { 151010, 0, 1001085, "Almxio", false, {} },
        { 151008, 87, 1070005, "Path_Companion", true, "Momo" },
        { 151007, 13, 1290003, "Escort_Ring" },
    };
    ContentStreamFixture fixture =
        SeedContentAreaStreamSession(runtime, 151, "SimpleContentMan20601", kSpecs);
    BAHAMUT_REQUIRE(fixture.ready, "grove content stream fixture should seed");

    // The imperial's spawn point, the first row of the zone's slot band.
    bahamut::map::MobState& soldier =
        runtime.Mobs().GetOrCreate(fixture.actorIds[0]);
    soldier.actorId  = fixture.actorIds[0];
    soldier.zoneId   = 151;
    soldier.hp       = 700;
    soldier.hpMax    = 700;
    soldier.position = bahamut::map::CharacterPosition{ 2045.685, 32.202, -1066.061, -2.886 };

    // The duty landing point.
    std::optional<bahamut::protocol::SubPacket> move =
        BuildPositionUpdatePacket(0x100, 1882.422F, 34.153F, -1018.115F, 1.392F, 2);
    BAHAMUT_REQUIRE(move.has_value(), "grove content stream move packet should build");

    bahamut::map::MapRuntimeResult firstResult = ProcessClientPacket(runtime, *move);
    BAHAMUT_REQUIRE(firstResult.Succeeded(), "grove content stream tick should process");

    for (std::uint32_t actorId : fixture.actorIds)
    {
        BAHAMUT_REQUIRE(ContainsAddActorFromSource(firstResult.clientSends, actorId), "a session inside the grove area should receive every roster actor");
        BAHAMUT_REQUIRE(std::find(fixture.session->streamedActorIds.begin(), fixture.session->streamedActorIds.end(), actorId) != fixture.session->streamedActorIds.end(), "each streamed grove actor should be recorded");
    }

    ExpectEscortRingStreamsExitAndCautionCircles(firstResult, fixture.actorIds[3], "grove");

    bahamut::map::MapRuntimeResult secondResult = ProcessClientPacket(runtime, *move);
    BAHAMUT_REQUIRE(secondResult.Succeeded(), "grove content stream repeat tick should process");
    for (std::uint32_t actorId : fixture.actorIds)
    {
        BAHAMUT_REQUIRE(!ContainsAddActorFromSource(secondResult.clientSends, actorId), "the content stream should not re-send a grove actor it already delivered");
    }
}

// Without a zone 171 spawn arm the man300 mesa roster spawns server-side and
// reaches no client. Both shamans ship wire charaWork.property[3], which the
// index+1 reading maps to the client's isPropertyEnabled(4) (inference); the
// fighter ships the battle bit instead. Every crowd talker streams talkDefault.
TEST_CASE("Continuous stream late spawns Man300 mesa actors", "[map][map-runtime-login]")
{
    static constexpr std::size_t kTalkConditionNameOffset = 0x02;

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(171));
    bahamut::map::ZoneRegistry zoneRegistry;
    (void)zoneRegistry.AddZone(MakeZone(171, "wil0Field02"));
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    constexpr ContentStreamActorSpec kSpecs[] = {
        { 171000, 88, 2206404, "Man300_Ixali_Swordfighter_1" },
        { 171010, 0, 1001098, "Man300_Able_Bodied_Amaljaa", false, {} },
        { 171004, 87, 1070005, "Path_Companion", true, "Momo" },
        { 171011, 0, 1001095, "Man300_Loyal_Ixal", false, {} },
        { 171012, 0, 1001050, "Man300_Nananoby", false, {} },
    };
    ContentStreamFixture fixture =
        SeedContentAreaStreamSession(runtime, 171, "SimpleContentMan30001", kSpecs);
    BAHAMUT_REQUIRE(fixture.ready, "mesa content stream fixture should seed");

    // The first swordfighter's spawn point and hp come from the current
    // mob-pool and Eastern Thanalan YAML owners.
    const std::uint32_t     fighterActorId = fixture.actorIds[0];
    const std::uint32_t     shamanActorId  = fixture.actorIds[1];
    bahamut::map::MobState& fighter        = runtime.Mobs().GetOrCreate(fighterActorId);
    fighter.actorId                        = fighterActorId;
    fighter.zoneId                         = 171;
    fighter.hp                             = 2400;
    fighter.hpMax                          = 2400;
    fighter.position                       = bahamut::map::CharacterPosition{ 995.138, 251.290, -238.078, 2.332 };

    // The duty landing point.
    std::optional<bahamut::protocol::SubPacket> move =
        BuildPositionUpdatePacket(0x100, 1001.755F, 252.750F, -280.197F, 1.010F, 2);
    BAHAMUT_REQUIRE(move.has_value(), "mesa content stream move packet should build");

    bahamut::map::MapRuntimeResult firstResult = ProcessClientPacket(runtime, *move);
    BAHAMUT_REQUIRE(firstResult.Succeeded(), "mesa content stream tick should process");

    for (std::uint32_t actorId : fixture.actorIds)
    {
        BAHAMUT_REQUIRE(ContainsAddActorFromSource(firstResult.clientSends, actorId), "a session inside the mesa area should receive every roster actor");
        BAHAMUT_REQUIRE(std::find(fixture.session->streamedActorIds.begin(), fixture.session->streamedActorIds.end(), actorId) != fixture.session->streamedActorIds.end(), "each streamed mesa actor should be recorded");
    }

    // The first SetActorProperty an actor streams is its /_init property group.
    const auto initPacketFor = [&firstResult](std::uint32_t actorId) -> const bahamut::protocol::SubPacket*
    {
        const auto found = std::find_if(
            firstResult.clientSends.begin(),
            firstResult.clientSends.end(),
            [actorId](const bahamut::protocol::SubPacket& packet)
            {
                return packet.header.sourceId == actorId &&
                       HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorProperty);
            });
        return found == firstResult.clientSends.end() ? nullptr : &*found;
    };

    const std::uint32_t                ixalShamanActorId = fixture.actorIds[3];
    const std::uint32_t                nananobyActorId   = fixture.actorIds[4];
    const std::array<std::uint32_t, 2> shamanActorIds    = { shamanActorId, ixalShamanActorId };
    for (std::uint32_t actorId : shamanActorIds)
    {
        const bahamut::protocol::SubPacket* shamanInit = initPacketFor(actorId);
        BAHAMUT_REQUIRE(shamanInit != nullptr, "each shaman should stream its init properties");
        const std::optional<PropertyView> shamanProperty3 =
            FindProperty(*shamanInit, "charaWork.property[3]");
        BAHAMUT_REQUIRE((shamanProperty3.has_value() && ReadUInt8At(shamanInit->payload, shamanProperty3->valueOffset) == 1), "each shaman's init properties should set wire charaWork.property[3]");
        BAHAMUT_REQUIRE(!FindProperty(*shamanInit, "charaWork.property[2]").has_value(), "a shaman should not stream the battle-character bit charaWork.property[2]");
    }

    const bahamut::protocol::SubPacket* fighterInit  = initPacketFor(fighterActorId);
    const bahamut::protocol::SubPacket* nananobyInit = initPacketFor(nananobyActorId);
    BAHAMUT_REQUIRE(fighterInit != nullptr, "the fighter should stream its init properties");
    BAHAMUT_REQUIRE(nananobyInit != nullptr, "Nananoby should stream its init properties");
    BAHAMUT_REQUIRE(FindProperty(*fighterInit, "charaWork.property[2]").has_value(), "the fighter should stream the battle-character bit charaWork.property[2]");
    BAHAMUT_REQUIRE(!FindProperty(*fighterInit, "charaWork.property[3]").has_value(), "the fighter should not stream wire charaWork.property[3]");
    BAHAMUT_REQUIRE(!FindProperty(*nananobyInit, "charaWork.property[3]").has_value(), "a flags-19 talker should not stream wire charaWork.property[3]");

    const std::array<std::uint32_t, 3> talkerActorIds = { shamanActorId, ixalShamanActorId, nananobyActorId };
    for (std::uint32_t actorId : talkerActorIds)
    {
        const bool hasTalkDefault = std::any_of(
            firstResult.clientSends.begin(),
            firstResult.clientSends.end(),
            [actorId](const bahamut::protocol::SubPacket& packet)
            {
                return packet.header.sourceId == actorId &&
                       HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetTalkEventCondition) &&
                       PayloadMatchesString(packet, kTalkConditionNameOffset, "talkDefault");
            });
        BAHAMUT_REQUIRE(hasTalkDefault, "each mesa crowd talker should stream a talkDefault SetTalkEventCondition");
    }

    bahamut::map::MapRuntimeResult secondResult = ProcessClientPacket(runtime, *move);
    BAHAMUT_REQUIRE(secondResult.Succeeded(), "mesa content stream repeat tick should process");
    for (std::uint32_t actorId : fixture.actorIds)
    {
        BAHAMUT_REQUIRE(!ContainsAddActorFromSource(secondResult.clientSends, actorId), "the content stream should not re-send a mesa actor it already delivered");
    }
}

// The man308 Bowl roster mixes three spawn shapes: the hostile captive and
// the lancer stream the battle bit, the named Parley captive is a flags-27
// talker shipping wire charaWork.property[3] like the mesa shamans, and the
// companion resolves through the class band.
TEST_CASE("Continuous stream late spawns Man308 bowl actors", "[map][map-runtime-login]")
{
    static constexpr std::size_t kTalkConditionNameOffset = 0x02;

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(240));
    bahamut::map::ZoneRegistry zoneRegistry;
    (void)zoneRegistry.AddZone(MakeZone(240, "wil0Field05a"));
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    constexpr ContentStreamActorSpec kSpecs[] = {
        { 240001, 91, 2289001, "Man308_Tempered_Captive_1" },
        { 240010, 0, 1700004, "Man308_Tempered_Lalafell_Maid", false, {} },
        { 240000, 87, 1070005, "Path_Companion", true, "Momo" },
        { 240004, 94, 2206508, "Man308_Amaljaa_Lancer_1" },
    };
    ContentStreamFixture fixture =
        SeedContentAreaStreamSession(runtime, 240, "SimpleContentMan30803", kSpecs);
    BAHAMUT_REQUIRE(fixture.ready, "bowl content stream fixture should seed");

    const std::uint32_t captiveActorId = fixture.actorIds[0];
    const std::uint32_t maidActorId    = fixture.actorIds[1];
    const std::uint32_t lancerActorId  = fixture.actorIds[3];

    // The quest's bowlEntry landing point.
    std::optional<bahamut::protocol::SubPacket> move =
        BuildPositionUpdatePacket(0x100, 2533.785F, 249.349F, 2213.483F, -1.758F, 2);
    BAHAMUT_REQUIRE(move.has_value(), "bowl content stream move packet should build");

    bahamut::map::MapRuntimeResult firstResult = ProcessClientPacket(runtime, *move);
    BAHAMUT_REQUIRE(firstResult.Succeeded(), "bowl content stream tick should process");

    for (std::uint32_t actorId : fixture.actorIds)
    {
        BAHAMUT_REQUIRE(ContainsAddActorFromSource(firstResult.clientSends, actorId), "a session inside the bowl area should receive every roster actor");
        BAHAMUT_REQUIRE(std::find(fixture.session->streamedActorIds.begin(), fixture.session->streamedActorIds.end(), actorId) != fixture.session->streamedActorIds.end(), "each streamed bowl actor should be recorded");
    }

    // The first SetActorProperty an actor streams is its /_init property group.
    const auto initPacketFor = [&firstResult](std::uint32_t actorId) -> const bahamut::protocol::SubPacket*
    {
        const auto found = std::find_if(
            firstResult.clientSends.begin(),
            firstResult.clientSends.end(),
            [actorId](const bahamut::protocol::SubPacket& packet)
            {
                return packet.header.sourceId == actorId &&
                       HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorProperty);
            });
        return found == firstResult.clientSends.end() ? nullptr : &*found;
    };

    const bahamut::protocol::SubPacket* maidInit = initPacketFor(maidActorId);
    BAHAMUT_REQUIRE(maidInit != nullptr, "the named captive should stream its init properties");
    const std::optional<PropertyView> maidProperty3 =
        FindProperty(*maidInit, "charaWork.property[3]");
    BAHAMUT_REQUIRE((maidProperty3.has_value() && ReadUInt8At(maidInit->payload, maidProperty3->valueOffset) == 1), "the named captive's init properties should set wire charaWork.property[3]");
    BAHAMUT_REQUIRE(!FindProperty(*maidInit, "charaWork.property[2]").has_value(), "the named captive should not stream the battle-character bit charaWork.property[2]");

    const std::array<std::uint32_t, 2> hostileActorIds = { captiveActorId, lancerActorId };
    for (std::uint32_t actorId : hostileActorIds)
    {
        const bahamut::protocol::SubPacket* hostileInit = initPacketFor(actorId);
        BAHAMUT_REQUIRE(hostileInit != nullptr, "each bowl hostile should stream its init properties");
        BAHAMUT_REQUIRE(FindProperty(*hostileInit, "charaWork.property[2]").has_value(), "each bowl hostile should stream the battle-character bit charaWork.property[2]");
        BAHAMUT_REQUIRE(!FindProperty(*hostileInit, "charaWork.property[3]").has_value(), "a bowl hostile should not stream wire charaWork.property[3]");
    }

    const bool maidTalkDefault = std::any_of(
        firstResult.clientSends.begin(),
        firstResult.clientSends.end(),
        [maidActorId](const bahamut::protocol::SubPacket& packet)
        {
            return packet.header.sourceId == maidActorId &&
                   HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetTalkEventCondition) &&
                   PayloadMatchesString(packet, kTalkConditionNameOffset, "talkDefault");
        });
    BAHAMUT_REQUIRE(maidTalkDefault, "the named captive should stream a talkDefault SetTalkEventCondition");

    bahamut::map::MapRuntimeResult secondResult = ProcessClientPacket(runtime, *move);
    BAHAMUT_REQUIRE(secondResult.Succeeded(), "bowl content stream repeat tick should process");
    for (std::uint32_t actorId : fixture.actorIds)
    {
        BAHAMUT_REQUIRE(!ContainsAddActorFromSource(secondResult.clientSends, actorId), "the content stream should not re-send a bowl actor it already delivered");
    }
}

// The cave exit is a content-spawned 1090189 with no quest ENpc overlay, so
// its pushDefault circle streams enabled from the spawn record itself; the
// prisoners beside it stay talk-only.
TEST_CASE("Continuous stream Man308 cell cave exit carries push circle", "[map][map-runtime-login]")
{
    static constexpr std::size_t kTalkConditionNameOffset = 0x02;
    // 0x016F: radius at 0x00, direction flag at 0x10 (0x01 inwards), silent
    // at 0x12, name at 0x13. 0x0136: enabled at 0x00, type at 0x04, name at 0x05.
    constexpr std::size_t  kCircleRadiusOffset = 0x00;
    constexpr std::size_t  kCircleFlagOffset   = 0x10;
    constexpr std::size_t  kCircleSilentOffset = 0x12;
    constexpr std::size_t  kCircleNameOffset   = 0x13;
    constexpr std::uint8_t kCircleInwardsFlag  = 0x01;
    constexpr std::size_t  kStatusTypeOffset   = 0x04;
    constexpr std::size_t  kStatusNameOffset   = 0x05;

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(174));
    bahamut::map::ZoneRegistry zoneRegistry;
    (void)zoneRegistry.AddZone(MakeZone(174, "wil0Field05"));
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    constexpr ContentStreamActorSpec kSpecs[] = {
        { 174010, 0, 1001390, "Man308_Cloudy_Eyed_Prisoner", false, {} },
        { 174011, 0, 1090189, "Man308_Cave_Exit_Trigger", false, {} },
    };
    ContentStreamFixture fixture =
        SeedContentAreaStreamSession(runtime, 174, "SimpleContentMan30802", kSpecs);
    BAHAMUT_REQUIRE(fixture.ready, "cell content stream fixture should seed");

    const std::uint32_t prisonerActorId = fixture.actorIds[0];
    const std::uint32_t triggerActorId  = fixture.actorIds[1];

    // The quest's cellEntry landing point.
    std::optional<bahamut::protocol::SubPacket> move =
        BuildPositionUpdatePacket(0x100, 1000.714F, 308.565F, 985.779F, 1.541F, 2);
    BAHAMUT_REQUIRE(move.has_value(), "cell content stream move packet should build");

    bahamut::map::MapRuntimeResult result = ProcessClientPacket(runtime, *move);
    BAHAMUT_REQUIRE(result.Succeeded(), "cell content stream tick should process");
    for (std::uint32_t actorId : fixture.actorIds)
    {
        BAHAMUT_REQUIRE(ContainsAddActorFromSource(result.clientSends, actorId), "a session inside the cell area should receive every roster actor");
    }

    const auto namedAt = [](const bahamut::protocol::SubPacket& packet,
                            std::size_t                         offset,
                            std::string_view                    name)
    {
        return PayloadMatchesString(packet, offset, name) &&
               packet.payload.size() > offset + name.size() &&
               packet.payload[offset + name.size()] == 0;
    };

    std::size_t triggerCircles  = 0;
    std::size_t prisonerCircles = 0;
    bool        pushDefault     = false;
    bool        pushEnabled     = false;
    bool        prisonerTalk    = false;
    for (const bahamut::protocol::SubPacket& packet : result.clientSends)
    {
        if (packet.header.sourceId == prisonerActorId)
        {
            if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetPushEventConditionWithCircle))
            {
                ++prisonerCircles;
            }
            else if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetTalkEventCondition))
            {
                prisonerTalk = prisonerTalk || PayloadMatchesString(packet, kTalkConditionNameOffset, "talkDefault");
            }
            continue;
        }
        if (packet.header.sourceId != triggerActorId)
        {
            continue;
        }
        if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetPushEventConditionWithCircle))
        {
            ++triggerCircles;
            pushDefault = pushDefault ||
                          (namedAt(packet, kCircleNameOffset, "pushDefault") &&
                           ReadFloat32At(packet.payload, kCircleRadiusOffset) == 6.0F &&
                           ReadUInt8At(packet.payload, kCircleFlagOffset) == kCircleInwardsFlag &&
                           ReadUInt8At(packet.payload, kCircleSilentOffset) == 0);
        }
        else if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetEventStatus) &&
                 ReadUInt8At(packet.payload, kStatusTypeOffset) == bahamut::protocol::map::kSetEventStatusPush)
        {
            pushEnabled = pushEnabled ||
                          (ReadUInt8At(packet.payload, 0x00) == 1 && namedAt(packet, kStatusNameOffset, "pushDefault"));
        }
    }

    BAHAMUT_REQUIRE(triggerCircles == 1, "the cave exit should stream exactly one push circle");
    BAHAMUT_REQUIRE(pushDefault, "the cave exit should stream an inward audible pushDefault circle of radius 6");
    BAHAMUT_REQUIRE(pushEnabled, "the cave exit should enable its pushDefault push");
    BAHAMUT_REQUIRE(prisonerCircles == 0, "a cell prisoner should stream no push circle");
    BAHAMUT_REQUIRE(prisonerTalk, "a cell prisoner should stream a talkDefault SetTalkEventCondition");
}

// A station talk reaches the quest's prog-20 section only when the client has
// a talkDefault condition for the sylph; a notice condition offers no Talk.
TEST_CASE("Man206 grove stations stream a talk default condition", "[map][map-runtime-login]")
{
    static constexpr std::size_t kTalkConditionNameOffset = 0x02;

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(151));
    bahamut::map::ZoneRegistry zoneRegistry;
    (void)zoneRegistry.AddZone(MakeZone(151, "fst0Field02"));
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    // All five station classes, in spawn-record order.
    constexpr ContentStreamActorSpec kSpecs[] = {
        { 151010, 0, 1001085, "Almxio", false, {} },
        { 151011, 0, 1001086, "Zoxio", false, {} },
        { 151012, 0, 1001178, "Diluxio", false, {} },
        { 151013, 0, 1001237, "Flaxio", false, {} },
        { 151014, 0, 1001238, "Dokixia", false, {} },
    };
    ContentStreamFixture fixture =
        SeedContentAreaStreamSession(runtime, 151, "SimpleContentMan20601", kSpecs);
    BAHAMUT_REQUIRE(fixture.ready, "grove station content stream fixture should seed");

    std::optional<bahamut::protocol::SubPacket> move =
        BuildPositionUpdatePacket(0x100, 1882.422F, 34.153F, -1018.115F, 1.392F, 2);
    BAHAMUT_REQUIRE(move.has_value(), "grove station move packet should build");

    bahamut::map::MapRuntimeResult result = ProcessClientPacket(runtime, *move);
    BAHAMUT_REQUIRE(result.Succeeded(), "grove station stream tick should process");

    for (std::uint32_t actorId : fixture.actorIds)
    {
        const bool hasTalkDefault = std::any_of(
            result.clientSends.begin(),
            result.clientSends.end(),
            [actorId](const bahamut::protocol::SubPacket& packet)
            {
                return packet.header.sourceId == actorId &&
                       HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetTalkEventCondition) &&
                       PayloadMatchesString(packet, kTalkConditionNameOffset, "talkDefault");
            });
        BAHAMUT_REQUIRE(hasTalkDefault, "each grove station should stream a talkDefault SetTalkEventCondition");
    }
}

// The man402 search roster shares zone 151 with the man206 grove, so only the
// area name selects its arm. The scout's talk is the aftermath fallback trigger.
TEST_CASE("Continuous stream late spawns Man402 nine ivies actors", "[map][map-runtime-login]")
{
    static constexpr std::size_t kTalkConditionNameOffset = 0x02;

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(151));
    bahamut::map::ZoneRegistry zoneRegistry;
    (void)zoneRegistry.AddZone(MakeZone(151, "fst0Field02"));
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    constexpr ContentStreamActorSpec kSpecs[] = {
        { 151011, 97, 2201417, "Man402_Bloodhound_1" },
        { 151020, 0, 1001239, "Man402_Wounded_Rebel_Warrior", false, {} },
        { 151009, 87, 1070005, "Path_Companion", true, "Momo" },
        { 151010, 13, 1290003, "Escort_Ring" },
    };
    ContentStreamFixture fixture =
        SeedContentAreaStreamSession(runtime, 151, "SimpleContentMan40201", kSpecs);
    BAHAMUT_REQUIRE(fixture.ready, "nine ivies content stream fixture should seed");

    const std::uint32_t houndActorId = fixture.actorIds[0];
    const std::uint32_t scoutActorId = fixture.actorIds[1];

    // The duty landing point.
    std::optional<bahamut::protocol::SubPacket> move =
        BuildPositionUpdatePacket(0x100, 1970.677F, 34.220F, -1465.982F, 3.033F, 2);
    BAHAMUT_REQUIRE(move.has_value(), "nine ivies content stream move packet should build");

    bahamut::map::MapRuntimeResult firstResult = ProcessClientPacket(runtime, *move);
    BAHAMUT_REQUIRE(firstResult.Succeeded(), "nine ivies content stream tick should process");

    for (std::uint32_t actorId : fixture.actorIds)
    {
        BAHAMUT_REQUIRE(ContainsAddActorFromSource(firstResult.clientSends, actorId), "a session inside the nine ivies area should receive every roster actor");
        BAHAMUT_REQUIRE(std::find(fixture.session->streamedActorIds.begin(), fixture.session->streamedActorIds.end(), actorId) != fixture.session->streamedActorIds.end(), "each streamed nine ivies actor should be recorded");
    }

    const bool scoutTalkDefault = std::any_of(
        firstResult.clientSends.begin(),
        firstResult.clientSends.end(),
        [scoutActorId](const bahamut::protocol::SubPacket& packet)
        {
            return packet.header.sourceId == scoutActorId &&
                   HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetTalkEventCondition) &&
                   PayloadMatchesString(packet, kTalkConditionNameOffset, "talkDefault");
        });
    BAHAMUT_REQUIRE(scoutTalkDefault, "the wounded scout should stream a talkDefault SetTalkEventCondition");

    // The first SetActorProperty an actor streams is its /_init property group.
    const auto houndInit = std::find_if(
        firstResult.clientSends.begin(),
        firstResult.clientSends.end(),
        [houndActorId](const bahamut::protocol::SubPacket& packet)
        {
            return packet.header.sourceId == houndActorId &&
                   HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorProperty);
        });
    BAHAMUT_REQUIRE(houndInit != firstResult.clientSends.end(), "the bloodhound should stream its init properties");
    BAHAMUT_REQUIRE(FindProperty(*houndInit, "charaWork.property[2]").has_value(), "the bloodhound should stream the battle-character bit charaWork.property[2]");
    BAHAMUT_REQUIRE(!FindProperty(*houndInit, "charaWork.property[3]").has_value(), "the bloodhound should not stream wire charaWork.property[3]");

    ExpectEscortRingStreamsExitAndCautionCircles(firstResult, fixture.actorIds[3], "nine ivies");

    bahamut::map::MapRuntimeResult secondResult = ProcessClientPacket(runtime, *move);
    BAHAMUT_REQUIRE(secondResult.Succeeded(), "nine ivies content stream repeat tick should process");
    for (std::uint32_t actorId : fixture.actorIds)
    {
        BAHAMUT_REQUIRE(!ContainsAddActorFromSource(secondResult.clientSends, actorId), "the content stream should not re-send a nine ivies actor it already delivered");
    }
}

// 0x016F: radius at 0x00, direction flag at 0x10 (0x01 inwards), silent at
// 0x12, name at 0x13. 0x0136: enabled at 0x00, type at 0x04, name at 0x05.
static void ExpectContentTriggerStreamsInwardPush(
    const bahamut::map::MapRuntimeResult& result,
    std::uint32_t                         triggerActorId,
    float                                 radius,
    std::string_view                      label)
{
    constexpr std::size_t  kCircleRadiusOffset = 0x00;
    constexpr std::size_t  kCircleFlagOffset   = 0x10;
    constexpr std::size_t  kCircleSilentOffset = 0x12;
    constexpr std::size_t  kCircleNameOffset   = 0x13;
    constexpr std::uint8_t kCircleInwardsFlag  = 0x01;
    constexpr std::size_t  kStatusTypeOffset   = 0x04;
    constexpr std::size_t  kStatusNameOffset   = 0x05;

    const auto namedAt = [](const bahamut::protocol::SubPacket& packet,
                            std::size_t                         offset,
                            std::string_view                    name)
    {
        return PayloadMatchesString(packet, offset, name) &&
               packet.payload.size() > offset + name.size() &&
               packet.payload[offset + name.size()] == 0;
    };

    std::size_t circles     = 0;
    bool        pushDefault = false;
    bool        pushEnabled = false;
    for (const bahamut::protocol::SubPacket& packet : result.clientSends)
    {
        if (packet.header.sourceId != triggerActorId)
        {
            continue;
        }
        if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetPushEventConditionWithCircle))
        {
            ++circles;
            pushDefault = pushDefault ||
                          (namedAt(packet, kCircleNameOffset, "pushDefault") &&
                           ReadFloat32At(packet.payload, kCircleRadiusOffset) == radius &&
                           ReadUInt8At(packet.payload, kCircleFlagOffset) == kCircleInwardsFlag &&
                           ReadUInt8At(packet.payload, kCircleSilentOffset) == 0);
        }
        else if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetEventStatus) &&
                 ReadUInt8At(packet.payload, kStatusTypeOffset) == bahamut::protocol::map::kSetEventStatusPush)
        {
            pushEnabled = pushEnabled ||
                          (ReadUInt8At(packet.payload, 0x00) == 1 && namedAt(packet, kStatusNameOffset, "pushDefault"));
        }
    }

    const std::string prefix = std::string(label) + ": ";
    BAHAMUT_REQUIRE(circles == 1, prefix + "the trigger should stream exactly one push circle");
    BAHAMUT_REQUIRE(pushDefault, prefix + "the trigger should stream an inward audible pushDefault circle of its record's radius");
    BAHAMUT_REQUIRE(pushEnabled, prefix + "the trigger should enable its pushDefault push");
}

static bool StreamsTalkDefault(
    const bahamut::map::MapRuntimeResult& result,
    std::uint32_t                         actorId)
{
    static constexpr std::size_t kTalkConditionNameOffset = 0x02;
    return std::any_of(
        result.clientSends.begin(),
        result.clientSends.end(),
        [actorId](const bahamut::protocol::SubPacket& packet)
        {
            return packet.header.sourceId == actorId &&
                   HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetTalkEventCondition) &&
                   PayloadMatchesString(packet, kTalkConditionNameOffset, "talkDefault");
        });
}

// Every roster actor reaches the client on the first move and is recorded, and
// a repeat move re-sends none of them.
static void ExpectContentRosterStreamsOnce(
    bahamut::map::MapRuntime&             runtime,
    const ContentStreamFixture&           fixture,
    const bahamut::map::MapRuntimeResult& firstResult,
    const bahamut::protocol::SubPacket&   move,
    std::string_view                      label)
{
    const std::string prefix = std::string(label) + ": ";
    for (std::uint32_t actorId : fixture.actorIds)
    {
        BAHAMUT_REQUIRE(ContainsAddActorFromSource(firstResult.clientSends, actorId), prefix + "a session inside the area should receive every roster actor");
        BAHAMUT_REQUIRE(std::find(fixture.session->streamedActorIds.begin(), fixture.session->streamedActorIds.end(), actorId) != fixture.session->streamedActorIds.end(), prefix + "each streamed roster actor should be recorded");
    }

    bahamut::map::MapRuntimeResult secondResult = ProcessClientPacket(runtime, move);
    BAHAMUT_REQUIRE(secondResult.Succeeded(), prefix + "the repeat move should process");
    for (std::uint32_t actorId : fixture.actorIds)
    {
        BAHAMUT_REQUIRE(!ContainsAddActorFromSource(secondResult.clientSends, actorId), prefix + "the content stream should not re-send an actor it already delivered");
    }
}

// The Hall has its own arm in zone 181. Its exit is the office east door, whose
// circle the record narrows to the door class's radius 3.
TEST_CASE("Continuous stream Man406 hall actors", "[map][map-runtime-login]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(181));
    bahamut::map::ZoneRegistry zoneRegistry;
    (void)zoneRegistry.AddZone(MakeZone(181, "wil0Event01"));
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    constexpr ContentStreamActorSpec kSpecs[] = {
        { 181010, 0, 1000477, "Man406_Resistance_Leader", false, {} },
        { 181011, 0, 1000478, "Man406_Resistance_Hf", false, {} },
        { 181012, 0, 1000479, "Man406_Resistance_Rd", false, {} },
        { 181013, 0, 1000480, "Man406_Resistance_Rrm", false, {} },
        { 181014, 0, 1000481, "Man406_Resistance_Bb", false, {} },
        { 181015, 0, 1000483, "Man406_Resistance_Hf2", false, {} },
        { 181016, 0, 1000843, "Man406_Hall_Minfilia", false, {} },
        { 181017, 0, 1070005, "Path_Companion", false, "Momo" },
        { 181018, 0, 1090162, "Man406_Hall_Office_E_Door", false, {} },
    };
    ContentStreamFixture fixture =
        SeedContentAreaStreamSession(runtime, 181, "SimpleContentMan40601", kSpecs);
    BAHAMUT_REQUIRE(fixture.ready, "man406 hall content stream fixture should seed");

    // The Hall landing.
    std::optional<bahamut::protocol::SubPacket> move =
        BuildPositionUpdatePacket(0x100, -126.200F, 1.200F, -160.000F, 1.600F, 2);
    BAHAMUT_REQUIRE(move.has_value(), "man406 hall content stream move packet should build");

    bahamut::map::MapRuntimeResult firstResult = ProcessClientPacket(runtime, *move);
    BAHAMUT_REQUIRE(firstResult.Succeeded(), "man406 hall content stream tick should process");
    BAHAMUT_REQUIRE(StreamsTalkDefault(firstResult, fixture.actorIds[0]), "the resistance captain should stream a talkDefault SetTalkEventCondition");
    ExpectContentTriggerStreamsInwardPush(firstResult, fixture.actorIds[8], 3.0F, "man406 hall door");

    ExpectContentRosterStreamsOnce(runtime, fixture, firstResult, *move, "man406 hall");
}

// Zone 190 holds the three man406 areas, so only the area name selects the field
// arm. The cannon's warning marker streams the record's model, not a class graphic row.
TEST_CASE("Continuous stream Man406 field actors", "[map][map-runtime-login]")
{
    constexpr std::size_t kBodyAppearanceSlot = 13;

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(190));
    bahamut::map::ZoneRegistry zoneRegistry;
    (void)zoneRegistry.AddZone(MakeZone(190, "lak0Field01"));
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    constexpr ContentStreamActorSpec kSpecs[] = {
        { 190000, 98, 2207001, "Man406_Imperial_Centurion" },
        { 190001, 99, 2280003, "Man406_Imperial_Hoplomachus" },
        { 190002, 100, 2280006, "Man406_Imperial_Sagittarius" },
        { 190003, 101, 2202401, "Man406_Imperial_Juggernaut" },
        { 190004, 13, 1290003, "Escort_Ring" },
        { 190020, 0, 1080056, "Man406_Cannon_Warning", false, {} },
    };
    ContentStreamFixture fixture =
        SeedContentAreaStreamSession(runtime, 190, "SimpleContentMan40602", kSpecs);
    BAHAMUT_REQUIRE(fixture.ready, "man406 field content stream fixture should seed");

    const std::uint32_t centurionActorId = fixture.actorIds[0];
    const std::uint32_t markerActorId    = fixture.actorIds[5];

    // The field landing.
    std::optional<bahamut::protocol::SubPacket> move =
        BuildPositionUpdatePacket(0x100, -218.470F, 18.542F, -666.627F, -2.817F, 2);
    BAHAMUT_REQUIRE(move.has_value(), "man406 field content stream move packet should build");

    bahamut::map::MapRuntimeResult firstResult = ProcessClientPacket(runtime, *move);
    BAHAMUT_REQUIRE(firstResult.Succeeded(), "man406 field content stream tick should process");

    // The first SetActorProperty an actor streams is its /_init property group.
    const auto centurionInit = std::find_if(
        firstResult.clientSends.begin(),
        firstResult.clientSends.end(),
        [centurionActorId](const bahamut::protocol::SubPacket& packet)
        {
            return packet.header.sourceId == centurionActorId &&
                   HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorProperty);
        });
    BAHAMUT_REQUIRE(centurionInit != firstResult.clientSends.end(), "the centurion should stream its init properties");
    BAHAMUT_REQUIRE(FindProperty(*centurionInit, "charaWork.property[2]").has_value(), "the centurion should stream the battle-character bit charaWork.property[2]");

    ExpectEscortRingStreamsExitAndCautionCircles(firstResult, fixture.actorIds[4], "man406 field");

    const auto markerAppearance = std::find_if(
        firstResult.clientSends.begin(),
        firstResult.clientSends.end(),
        [markerActorId](const bahamut::protocol::SubPacket& packet)
        {
            return packet.header.sourceId == markerActorId &&
                   HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorAppearance);
        });
    const std::optional<std::uint32_t> markerBody =
        FindSetActorAppearanceSlotFromSource(firstResult.clientSends, markerActorId, kBodyAppearanceSlot);
    BAHAMUT_REQUIRE((markerAppearance != firstResult.clientSends.end() && markerAppearance->payload.size() >= sizeof(std::uint32_t) && ReadUInt32At(markerAppearance->payload, 0x00) == 20998U), "the cannon warning marker should stream model 20998");
    BAHAMUT_REQUIRE((markerBody.has_value() && *markerBody == 1024U), "the cannon warning marker should stream variant 1024 in the Body slot");

    ExpectContentRosterStreamsOnce(runtime, fixture, firstResult, *move, "man406 field");
}

// The cave arm streams the children with talk conditions, the cave exit at the
// record kind's own radius 6 and the static ring that draws the cave outline.
TEST_CASE("Continuous stream Man406 echo actors", "[map][map-runtime-login]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(190));
    bahamut::map::ZoneRegistry zoneRegistry;
    (void)zoneRegistry.AddZone(MakeZone(190, "lak0Field01"));
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    constexpr ContentStreamActorSpec kSpecs[] = {
        { 190010, 0, 1000957, "Man406_Shuddering_Child", false, {} },
        { 190011, 0, 1000958, "Man406_Cowering_Child", false, {} },
        { 190012, 0, 1000959, "Man406_Shivering_Child", false, {} },
        { 190013, 0, 1000960, "Man406_Cried_Out_Child", false, {} },
        { 190014, 0, 1000961, "Man406_Terrified_Child", false, {} },
        { 190015, 0, 1090192, "Man406_Echo_Cave_Trigger", false, {} },
        { 190005, 13, 1290003, "Escort_Ring" },
    };
    ContentStreamFixture fixture =
        SeedContentAreaStreamSession(runtime, 190, "SimpleContentMan40603", kSpecs);
    BAHAMUT_REQUIRE(fixture.ready, "man406 cave content stream fixture should seed");

    // The cave landing.
    std::optional<bahamut::protocol::SubPacket> move =
        BuildPositionUpdatePacket(0x100, 265.470F, 56.408F, -799.867F, -1.654F, 2);
    BAHAMUT_REQUIRE(move.has_value(), "man406 cave content stream move packet should build");

    bahamut::map::MapRuntimeResult firstResult = ProcessClientPacket(runtime, *move);
    BAHAMUT_REQUIRE(firstResult.Succeeded(), "man406 cave content stream tick should process");
    BAHAMUT_REQUIRE(StreamsTalkDefault(firstResult, fixture.actorIds[0]), "a cave child should stream a talkDefault SetTalkEventCondition");
    ExpectContentTriggerStreamsInwardPush(firstResult, fixture.actorIds[5], 6.0F, "man406 cave exit");
    ExpectEscortRingStreamsExitAndCautionCircles(firstResult, fixture.actorIds[6], "man406 cave");

    ExpectContentRosterStreamsOnce(runtime, fixture, firstResult, *move, "man406 cave");
}

// The companion record is keyed on the class band alone, so every content area
// with an arm resolves it; an area with no arm streams nothing, and a class
// outside the band still needs the area's own record.
TEST_CASE("Companion spawn band resolves in every content area", "[map][map-runtime-login]")
{
    struct AreaCase
    {
        std::uint32_t    zoneId;
        std::string_view zoneName;
        std::string_view areaName;
    };

    const std::array<AreaCase, 12> kAreas = { {
        { 151, "fst0Field02", "SimpleContentMan20601" },
        { 181, "wil0Event01", "SimpleContent30080" },
        { 171, "wil0Field02", "SimpleContentMan30001" },
        { 181, "wil0Event01", "SimpleContentMan30401" },
        { 209, "wil0Town01a", "SimpleContentMan30801" },
        { 174, "wil0Field05", "SimpleContentMan30802" },
        { 240, "wil0Field05a", "SimpleContentMan30803" },
        { 151, "fst0Field02", "SimpleContentMan40201" },
        { 181, "wil0Event01", "SimpleContentMan40601" },
        { 190, "lak0Field01", "SimpleContentMan40602" },
        { 190, "lak0Field01", "SimpleContentMan40603" },
        { 190, "lak0Field01", "SimpleContentMan40604" },
    } };

    for (const AreaCase& area : kAreas)
    {
        bahamut::test::TestChar characterFixture =
            bahamut::test::TestChar::Create(MakeCharacter(area.zoneId));
        bahamut::map::ZoneRegistry zoneRegistry;
        (void)zoneRegistry.AddZone(MakeZone(area.zoneId, std::string(area.zoneName)));
        bahamut::map::SeededMapRuntime runtime(zoneRegistry);

        // 1070005 sits inside the companion band; 1000042 is a populace class
        // no area's own arm carries.
        const ContentStreamActorSpec specs[] = {
            { 10, 0, 1070005, "Path_Companion", false, "Momo" },
            { 11, 0, 1000042, "stranger", false, {} },
        };
        ContentStreamFixture fixture =
            SeedContentAreaStreamSession(runtime, area.zoneId, area.areaName, specs);
        BAHAMUT_REQUIRE(fixture.ready, "companion band fixture should seed");

        std::optional<bahamut::protocol::SubPacket> move =
            BuildPositionUpdatePacket(0x100, 0.0F, 0.0F, 0.0F, 0.0F, 2);
        BAHAMUT_REQUIRE(move.has_value(), "companion band move packet should build");

        bahamut::map::MapRuntimeResult result = ProcessClientPacket(runtime, *move);
        BAHAMUT_REQUIRE(result.Succeeded(), "companion band stream tick should process");
        BAHAMUT_REQUIRE(ContainsAddActorFromSource(result.clientSends, fixture.actorIds[0]), "the companion class band should resolve its spawn record in any content area");
        BAHAMUT_REQUIRE(!ContainsAddActorFromSource(result.clientSends, fixture.actorIds[1]), "a class outside the band should still need its own area arm");
    }
}

// A content tick's spawn reaches an owner who stands still in the same beat, so
// each cannon windup shows its marker, including one re-spawned after a despawn.
TEST_CASE("Content tick spawn streams without a position update", "[map][map-runtime-login]")
{
    constexpr std::uint32_t kMarkerModelId = 20998;

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(190));
    bahamut::map::ZoneRegistry zoneRegistry;
    (void)zoneRegistry.AddZone(MakeZone(190, "lak0Field01"));
    FakeMapLuaRuntime              luaRuntime;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    constexpr ContentStreamActorSpec kSpecs[] = {
        { 190004, 13, 1290003, "Escort_Ring" },
    };
    ContentStreamFixture fixture =
        SeedContentAreaStreamSession(runtime, 190, "SimpleContentMan40602", kSpecs);
    BAHAMUT_REQUIRE(fixture.ready, "content tick stream fixture should seed");

    // One move streams the roster, so the ticks below carry only their own spawns.
    std::optional<bahamut::protocol::SubPacket> move =
        BuildPositionUpdatePacket(0x100, -218.470F, 18.542F, -666.627F, -2.817F, 2);
    BAHAMUT_REQUIRE(move.has_value(), "content tick stream move packet should build");
    BAHAMUT_REQUIRE(ProcessClientPacket(runtime, *move).Succeeded(), "content tick stream move should process");
    static_cast<void>(DrainViaStageBPoll(runtime, 0x100));

    bahamut::map::MapSession*          session = fixture.session;
    bahamut::map::MapContentAreaState& area    = session->contentAreas.front();
    area.warpComplete                          = true;
    session->zoneInComplete                    = true;
    // Hand-built areas skip the content warp, so stamp the owner the way the
    // warp does or the instance-scoped tick output reaches nobody.
    session->character->currentContentInstanceId = bahamut::map::ContentInstanceIdOf(area);

    const std::uint32_t markerActorId =
        bahamut::map::MakeContentSpawnActorId(190, area.instanceSlot, 1);
    bahamut::map::MapLuaRuntimeAction spawn;
    spawn.kind                 = bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnActor;
    spawn.contentAreaId        = 0;
    spawn.actorId              = markerActorId;
    spawn.contentActorClassId  = 1080056;
    spawn.contentActorUniqueId = "Man406_Cannon_Warning";
    spawn.contentActorPosition = bahamut::map::CharacterPosition{ -213.322, 19.143, -689.771, 0.000 };

    bahamut::map::MapLuaRuntimeAction despawn;
    despawn.kind    = bahamut::map::MapLuaRuntimeActionKind::WorldManagerDespawnActor;
    despawn.actorId = markerActorId;

    luaRuntime.contentHookExecuted   = true;
    luaRuntime.contentHookScriptPath = "instances/quests/Mor_Dhona/Futures_Perfect";

    luaRuntime.contentRuntimeActions = { spawn };
    runtime.TickContentUpdate(12345);
    const std::vector<bahamut::protocol::SubPacket> spawned = DrainViaStageBPoll(runtime, 0x100);

    luaRuntime.contentRuntimeActions = { despawn };
    runtime.TickContentUpdate(13345);
    const std::vector<bahamut::protocol::SubPacket> despawned = DrainViaStageBPoll(runtime, 0x100);

    luaRuntime.contentRuntimeActions = { spawn };
    runtime.TickContentUpdate(14345);
    const std::vector<bahamut::protocol::SubPacket> respawned = DrainViaStageBPoll(runtime, 0x100);

    const bool markerModel = std::any_of(
        spawned.begin(),
        spawned.end(),
        [markerActorId](const bahamut::protocol::SubPacket& packet)
        {
            return packet.header.sourceId == markerActorId &&
                   HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorAppearance) &&
                   packet.payload.size() >= sizeof(std::uint32_t) &&
                   ReadUInt32At(packet.payload, 0x00) == kMarkerModelId;
        });

    BAHAMUT_REQUIRE(ContainsAddActorFromSource(spawned, markerActorId), "a content tick's spawn should stream to its owner in the same beat");
    BAHAMUT_REQUIRE(markerModel, "the tick-spawned marker should stream model 20998");
    BAHAMUT_REQUIRE(ContainsOpcodeFromSource(despawned, bahamut::protocol::MapServerOpcode::RemoveActor, markerActorId), "a content tick's despawn should remove the streamed marker");
    BAHAMUT_REQUIRE(ContainsAddActorFromSource(respawned, markerActorId), "a marker spawned again on the same id should stream again");
}

namespace
{

// The content hook replays its scripted actions, and while armed every onSpawn pass
// records an action the runtime always rejects.
class RejectedOnSpawnContentRuntime final : public bahamut::map::IMapLuaRuntime
{
public:
    bahamut::map::MapLuaRuntimeStatus CallPlayerHook(
        bahamut::map::MapLuaHookKind hook,
        bahamut::map::MapSession&    session,
        std::uint32_t                zoneId,
        std::string_view             zoneName) override
    {
        bahamut::map::MapLuaRuntimeStatus status;
        status.hook        = hook;
        status.sessionId   = session.sessionId;
        status.characterId = session.character.has_value() ? session.character->id : 0;
        status.zoneId      = zoneId;
        status.zoneName    = std::string(zoneName);
        return status;
    }

    bahamut::map::MapLuaRuntimeStatus CallContentHook(
        const bahamut::map::MapSession& session,
        std::uint32_t                   zoneId,
        std::string_view                zoneName,
        std::uint32_t /*contentAreaId*/,
        std::string_view functionName) override
    {
        bahamut::map::MapLuaRuntimeStatus status;
        status.hook           = bahamut::map::MapLuaHookKind::Content;
        status.sessionId      = session.sessionId;
        status.characterId    = session.character.has_value() ? session.character->id : 0;
        status.zoneId         = zoneId;
        status.zoneName       = std::string(zoneName);
        status.scriptPath     = "instances/quests/Mor_Dhona/Futures_Perfect";
        status.functionName   = std::string(functionName);
        status.executed       = true;
        status.runtimeActions = contentRuntimeActions;
        return status;
    }

    bahamut::map::MapLuaRuntimeStatus CallActorSpawnHooks(
        bahamut::map::MapSession&      session,
        std::uint32_t                  zoneId,
        std::string_view               zoneName,
        std::span<const std::uint32_t> actorIds) override
    {
        bahamut::map::MapLuaRuntimeStatus status;
        status.hook         = bahamut::map::MapLuaHookKind::Actor;
        status.sessionId    = session.sessionId;
        status.characterId  = session.character.has_value() ? session.character->id : 0;
        status.zoneId       = zoneId;
        status.zoneName     = std::string(zoneName);
        status.scriptPath   = "instances/quests/Mor_Dhona/Futures_Perfect";
        status.functionName = "onSpawn";
        status.executed     = rejectSpawnPasses && !actorIds.empty();
        if (status.executed)
        {
            ++rejectedSpawnPasses;
            bahamut::map::MapLuaRuntimeAction action;
            action.kind = bahamut::map::MapLuaRuntimeActionKind::InvalidGuildleveCall;
            status.runtimeActions.push_back(action);
        }
        return status;
    }

    std::vector<bahamut::map::MapLuaRuntimeAction> contentRuntimeActions;
    bool                                           rejectSpawnPasses   = false;
    std::size_t                                    rejectedSpawnPasses = 0;
};

} // namespace

// A tick spawn whose onSpawn pass is rejected sends none of that spawn and records
// nothing, while the beat's own line still goes out. The next tick streams it.
TEST_CASE("Content tick rejected spawn pass retries stream", "[map][map-runtime-login]")
{
    static constexpr std::uint16_t kBeatTextId = 50011;

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(190));
    bahamut::map::ZoneRegistry zoneRegistry;
    (void)zoneRegistry.AddZone(MakeZone(190, "lak0Field01"));
    RejectedOnSpawnContentRuntime  luaRuntime;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    constexpr ContentStreamActorSpec kSpecs[] = {
        { 190004, 13, 1290003, "Escort_Ring", true, {} },
    };
    ContentStreamFixture fixture =
        SeedContentAreaStreamSession(runtime, 190, "SimpleContentMan40602", kSpecs);
    BAHAMUT_REQUIRE(fixture.ready, "rejected spawn pass fixture should seed");

    std::optional<bahamut::protocol::SubPacket> move =
        BuildPositionUpdatePacket(0x100, -218.470F, 18.542F, -666.627F, -2.817F, 2);
    BAHAMUT_REQUIRE(move.has_value(), "rejected spawn pass move packet should build");
    BAHAMUT_REQUIRE(ProcessClientPacket(runtime, *move).Succeeded(), "rejected spawn pass move should process");
    static_cast<void>(DrainViaStageBPoll(runtime, 0x100));

    bahamut::map::MapSession*          session   = fixture.session;
    bahamut::map::MapContentAreaState& area      = session->contentAreas.front();
    area.warpComplete                            = true;
    session->zoneInComplete                      = true;
    session->character->currentContentInstanceId = bahamut::map::ContentInstanceIdOf(area);

    const std::uint32_t markerActorId =
        bahamut::map::MakeContentSpawnActorId(190, area.instanceSlot, 1);
    bahamut::map::MapLuaRuntimeAction spawn;
    spawn.kind                 = bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnActor;
    spawn.contentAreaId        = 0;
    spawn.actorId              = markerActorId;
    spawn.contentActorClassId  = 1080056;
    spawn.contentActorUniqueId = "Man406_Cannon_Warning";
    spawn.contentActorPosition = bahamut::map::CharacterPosition{ -213.322, 19.143, -689.771, 0.000 };

    bahamut::map::MapLuaRuntimeAction beatLine;
    beatLine.kind             = bahamut::map::MapLuaRuntimeActionKind::SendGameMessage;
    beatLine.textOwnerActorId = bahamut::map::kWorldMasterActorId;
    beatLine.textId           = kBeatTextId;
    beatLine.log              = bahamut::protocol::map::kMessageTypeSystem;

    luaRuntime.contentRuntimeActions = { spawn, beatLine };
    luaRuntime.rejectSpawnPasses     = true;
    runtime.TickContentUpdate(12345);
    const std::vector<bahamut::protocol::SubPacket> rejected = DrainViaStageBPoll(runtime, 0x100);
    const bool                                      recorded = std::find(
                                                                   session->streamedActorIds.begin(),
                                                                   session->streamedActorIds.end(),
                                                                   markerActorId) != session->streamedActorIds.end();

    luaRuntime.contentRuntimeActions.clear();
    luaRuntime.rejectSpawnPasses = false;
    runtime.TickContentUpdate(13345);
    const std::vector<bahamut::protocol::SubPacket> retried = DrainViaStageBPoll(runtime, 0x100);

    const bool beatLineSent = bahamut::test::HasGameMessage(rejected, kBeatTextId);

    BAHAMUT_REQUIRE(luaRuntime.rejectedSpawnPasses == 1U, "the tick spawn should run one rejected onSpawn pass");
    BAHAMUT_REQUIRE(!ContainsAddActorFromSource(rejected, markerActorId), "a rejected onSpawn pass should withdraw the spawn's sends");
    BAHAMUT_REQUIRE(!recorded, "a rejected onSpawn pass should leave the spawn unstreamed");
    BAHAMUT_REQUIRE(beatLineSent, "the beat's own line should still reach its owner");
    BAHAMUT_REQUIRE(ContainsAddActorFromSource(retried, markerActorId), "the next tick should stream the spawn again");
}

// clearEnmity is the only way a script drops a content mob's enmity; the state
// machine takes its no-top-target branch on the next update.
TEST_CASE("Content actor clear enmity returns mob to idle", "[map][map-runtime-login]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime              luaRuntime;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetLevelGrowth(MakeTestLevelGrowth());

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        (login.has_value()) ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "clearEnmity login stream should build");
    static_cast<void>(RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes));

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "clearEnmity session should exist");

    const std::uint32_t zoneId     = session->zoneId;
    const std::uint32_t mobActorId = bahamut::map::MakeNpcActorId(zoneId, 1);
    const std::uint32_t playerId   = session->character->id;

    bahamut::map::MobState& mob = runtime.Mobs().GetOrCreate(mobActorId);
    mob.actorId                 = mobActorId;
    mob.zoneId                  = zoneId;
    mob.hp                      = 700;
    mob.hpMax                   = 700;
    mob.currentAIState          = bahamut::map::MobAIState::Idle;

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = 0;
    contentArea.ownerSessionId  = 0x100;
    contentArea.starterActorId  = playerId;
    contentArea.parentZoneId    = zoneId;
    contentArea.directorActorId = bahamut::map::MakeDirectorActorId(zoneId, 0);
    contentArea.areaName        = "SimpleContent30010";

    bahamut::map::MapContentActorState actor;
    actor.contentAreaId = 0;
    actor.actorNumber   = 1;
    actor.actorId       = mobActorId;
    actor.isBattleNpc   = true;
    actor.isHostile     = true;
    contentArea.spawnedActorIds.push_back(actor.actorId);
    contentArea.spawnedActors.push_back(std::move(actor));

    session->zoneInComplete                      = true;
    session->character->currentPrivateArea       = contentArea.areaName;
    session->character->currentPrivateAreaType   = contentArea.privateAreaType;
    session->character->currentContentInstanceId = bahamut::map::ContentInstanceIdOf(contentArea);
    session->contentAreas.push_back(std::move(contentArea));

    luaRuntime.contentHookExecuted   = true;
    luaRuntime.contentHookScriptPath = "instances/quests/East_Shroud/Together_We_Stand";

    bahamut::map::MapLuaRuntimeAction engage;
    engage.kind                      = bahamut::map::MapLuaRuntimeActionKind::ContentActorEngage;
    engage.actorId                   = mobActorId;
    engage.targetActorId             = playerId;
    luaRuntime.contentRuntimeActions = { engage };
    runtime.TickContentUpdate(1000);

    // Idle reaches Engaged through Aggro, so the seeded enmity takes two updates.
    const bahamut::map::MobStateMachine stateMachine;
    bahamut::map::MobState&             engaged = runtime.Mobs().GetOrCreate(mobActorId);
    static_cast<void>(stateMachine.Update(engaged, 1000U));
    static_cast<void>(stateMachine.Update(engaged, 2000U));
    BAHAMUT_REQUIRE((engaged.enmity.TopTarget().has_value() && *engaged.enmity.TopTarget() == playerId), "engage should seed the content mob's enmity on the player");
    BAHAMUT_REQUIRE(engaged.currentAIState == bahamut::map::MobAIState::Engaged, "a content mob holding enmity should reach Engaged");

    bahamut::map::MapLuaRuntimeAction clearEnmity;
    clearEnmity.kind                 = bahamut::map::MapLuaRuntimeActionKind::ContentActorClearEnmity;
    clearEnmity.actorId              = mobActorId;
    luaRuntime.contentRuntimeActions = { clearEnmity };
    runtime.TickContentUpdate(3000);

    bahamut::map::MobState& cleared = runtime.Mobs().GetOrCreate(mobActorId);
    static_cast<void>(stateMachine.Update(cleared, 3000U));

    BAHAMUT_REQUIRE(cleared.enmity.Size() == 0, "clearEnmity should empty the content mob's enmity container");
    BAHAMUT_REQUIRE(cleared.currentAIState == bahamut::map::MobAIState::Idle, "a content mob with no enmity should return to Idle");
}

TEST_CASE("Login drops stale content private area", "[map][map-runtime-login]")
{
    bahamut::map::CharacterCore character = MakeCharacter(209);
    character.currentPrivateArea          = "SimpleContentMan0u101";
    character.currentPrivateAreaType      = 1;
    character.position                    = { 12.5, 0.0, -7.25, 0.0 };
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(std::move(character));
    bahamut::map::ZoneRegistry zoneRegistry;
    (void)zoneRegistry.AddZone(MakeZone(209, "wil0Town01a"));
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    loginBytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(loginBytes.has_value(), "stale content private area login stream should build");

    bahamut::map::MapRuntimeResult loginResult = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *loginBytes);
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(loginResult.Succeeded(), "stale content private area login should process");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "stale content private area login should keep the session");
    BAHAMUT_REQUIRE((!session->character->currentPrivateArea.has_value() && session->character->currentPrivateAreaType == 0), "login should drop a content private area no live session owns");
    BAHAMUT_REQUIRE((!loginResult.zoneInPlans.empty() && loginResult.zoneInPlans[0].areaKind == bahamut::map::ZoneAreaKind::PublicZone), "login should fall back to the parent public zone");
    BAHAMUT_REQUIRE((session->zoneId == 209 && session->character->currentZoneId == 209 && session->character->position.x == 12.5 && session->character->position.z == -7.25 && !session->character->contentReturn.has_value()), "login without a return point should keep the saved parent-zone position");
}

TEST_CASE("Login in an inn room spawns beside the nearest bed", "[map][map-runtime-login]")
{
    struct Room
    {
        double bedX;
        double bedZ;
    };

    constexpr std::array rooms = { Room{ -164.000, -154.210 }, Room{ 155.970, 165.140 }, Room{ -4.160, 4.140 } };

    for (const Room& room : rooms)
    {
        bahamut::map::CharacterCore character = MakeCharacter(244);
        // A logout mid-room, well away from the bed and above the floor.
        character.position                          = { room.bedX - 3.0, 1.5, room.bedZ + 4.0, 2.0 };
        bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(std::move(character));
        bahamut::map::ZoneRegistry zoneRegistry;
        (void)zoneRegistry.AddZone(MakeZone(244, "prv0Inn01"));
        bahamut::map::SeededMapRuntime runtime(zoneRegistry);

        std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
        std::optional<std::vector<std::uint8_t>>    loginBytes =
            login.has_value() ? MakeStream({ *login }) : std::nullopt;
        BAHAMUT_REQUIRE(loginBytes.has_value(), "inn login stream should build");

        bahamut::map::MapRuntimeResult loginResult = RunControlThenClientStream(
            runtime,
            runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
            *loginBytes);
        bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

        BAHAMUT_REQUIRE(loginResult.Succeeded(), "inn login should process");
        BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "inn login should keep the session");
        const bahamut::map::CharacterPosition& placed = session->character->position;
        CHECK(std::abs(placed.x - (room.bedX + 1.58)) < 0.001);
        CHECK(std::abs(placed.y) < 0.001);
        CHECK(std::abs(placed.z - (room.bedZ - 0.09)) < 0.001);
        CHECK(std::abs(placed.rotation + 1.53) < 0.001);
    }
}

namespace
{

// Seeds the row a save inside a content area of contentZoneId writes: the
// return point, and destination_zone_id naming the return zone for routing.
bahamut::map::CharacterCore MakeSavedInsideContent(std::uint32_t contentZoneId, std::uint32_t returnZoneId)
{
    bahamut::map::CharacterCore character = MakeCharacter(contentZoneId);
    character.position                    = { 900.0, 10.0, -900.0, 1.0 };
    character.destinationZoneId           = returnZoneId;
    character.destinationSpawnType        = bahamut::map::kContentReturnSpawnType;
    character.contentReturn               = bahamut::map::CharacterContentReturn{
        returnZoneId,
        bahamut::map::CharacterPosition{ 4.5, 5.5, 6.5, 0.75 }
    };
    return character;
}

void ExpectLoginRestoresContentReturnPoint(
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase& characterInterface,
    const bahamut::map::ZoneRegistry&                          zoneRegistry,
    std::uint32_t                                              returnZoneId)
{
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    loginBytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(loginBytes.has_value(), "content return point login stream should build");

    bahamut::map::MapRuntimeResult loginResult = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *loginBytes);
    bahamut::map::MapSession*               session = runtime.Sessions().GetSession(0x100);
    const std::vector<SavedPositionCall>    saves   = SavedPositionCalls(characterInterface.db);
    const bahamut::map::CharacterLoadResult stored  = bahamut::map::LoadCharacterCore(0x100);

    BAHAMUT_REQUIRE(loginResult.Succeeded(), "content return point login should process");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "content return point login should keep the session");
    BAHAMUT_REQUIRE((session->zoneId == returnZoneId && session->character->currentZoneId == returnZoneId && session->character->destinationZoneId == 0), "login should arrive in the recorded return zone");
    BAHAMUT_REQUIRE((session->character->position.x == 4.5 && session->character->position.y == 5.5 && session->character->position.z == 6.5 && session->character->position.rotation == 0.75), "login should restore the recorded return position");
    BAHAMUT_REQUIRE(!session->character->contentReturn.has_value(), "login should consume the return point");
    BAHAMUT_REQUIRE((!saves.empty() && saves.back().currentZoneId == returnZoneId && saves.back().destinationZoneId == 0 && saves.back().contentReturnZoneId == 0), "the login save should persist the return zone and clear the return point");
    BAHAMUT_REQUIRE((stored.Succeeded() && stored.character.has_value() && !stored.character->contentReturn.has_value() && stored.character->currentZoneId == returnZoneId && stored.character->destinationZoneId == 0), "the stored row should no longer carry the return point or its routing");
}

} // namespace

TEST_CASE("Login restores a same-zone content return point", "[map][map-runtime-login]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeSavedInsideContent(209, 209));
    bahamut::map::ZoneRegistry                                zoneRegistry;
    (void)zoneRegistry.AddZone(MakeZone(209, "wil0Town01a"));
    ExpectLoginRestoresContentReturnPoint(characterInterface, zoneRegistry, 209);
}

TEST_CASE("Login restores a cross-zone content return point", "[map][map-runtime-login]")
{
    // The saved destination routed this login to the return zone's map, which
    // does not host the content's parent zone.
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeSavedInsideContent(209, 206));
    bahamut::map::ZoneRegistry                                zoneRegistry;
    (void)zoneRegistry.AddZone(MakeZone(206, "fst0Field01a"));
    ExpectLoginRestoresContentReturnPoint(characterInterface, zoneRegistry, 206);
}

TEST_CASE("Session end clears persisted content private area", "[map][map-runtime-login]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter(209));
    bahamut::map::ZoneRegistry                                zoneRegistry;
    (void)zoneRegistry.AddZone(MakeZone(209, "wil0Town01a"));
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    loginBytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(loginBytes.has_value(), "content private area logout login stream should build");

    bahamut::map::MapRuntimeResult loginResult = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *loginBytes);
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((loginResult.Succeeded() && session != nullptr && session->character.has_value()), "content private area logout login should process");

    session->character->currentPrivateArea     = "SimpleContentMan0u101";
    session->character->currentPrivateAreaType = 1;

    const std::size_t savesBefore =
        characterInterface.db.callsMatching(bahamut::map::kSavePlayerPositionSql).size();

    bahamut::map::MapRuntimeResult endResult =
        runtime.ProcessSessionEnd(bahamut::ipc::SessionEnd{ 0x100, {} });

    const std::vector<bahamut::tests::harness::CharacterInterfaceDatabase::RecordedCall> saves =
        characterInterface.db.callsMatching(bahamut::map::kSavePlayerPositionSql);

    BAHAMUT_REQUIRE(endResult.Succeeded(), "content private area logout should process");
    BAHAMUT_REQUIRE(saves.size() > savesBefore, "logout should persist the character position");
    BAHAMUT_REQUIRE(bahamut::tests::harness::CharacterInterfaceDatabase::ParamAt<std::string>(saves.back(), 7).empty(), "logout inside a content area should persist an empty private area");
    BAHAMUT_REQUIRE(bahamut::tests::harness::CharacterInterfaceDatabase::ParamAt<std::uint32_t>(saves.back(), 8) == 0, "logout inside a content area should persist private area type 0");
    BAHAMUT_REQUIRE(bahamut::tests::harness::CharacterInterfaceDatabase::ParamAt<std::uint32_t>(saves.back(), 6) == 209, "logout inside a content area should keep the parent public zone");
}

TEST_CASE("Ambient mob spawn excluded from private area session", "[map][map-runtime-login]")
{
    bahamut::map::CharacterCore character =
        bahamut::test::MakeTestCharacter(2, 0x100, "Aldric");
    character.currentPrivateArea     = "PrivateAreaMasterPast";
    character.currentPrivateAreaType = 1;
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(std::move(character));
    bahamut::map::ZoneRegistry     zoneRegistry = bahamut::test::ProductionZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    const std::vector<bahamut::map::ScriptActorSpawnDefinition> templates =
        bahamut::test::ProductionActorSpawnDefinitions(166);
    constexpr std::uint32_t       kActorNumber = bahamut::map::kAmbientMobActorNumberBase + 7;
    const std::uint32_t           kActorId     = bahamut::map::MakeNpcActorId(166, kActorNumber);
    bahamut::map::AmbientMobSpawn spawn;
    spawn.spawn             = templates[0];
    spawn.spawn.actorId     = kActorId;
    spawn.spawn.actorNumber = kActorNumber;
    spawn.spawn.zoneId      = 166;
    spawn.poolOverrides     = { 50, 4, 4, 4, 4, 4, 4, 4 };
    runtime.SetAmbientMobSpawns({ spawn });

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        (login.has_value())
            ? MakeStream({ *login })
            : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "ambient mob private-area login stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);

    BAHAMUT_REQUIRE(result.Succeeded(), "ambient mob private-area login should process");
    BAHAMUT_REQUIRE(!ContainsAddActorFromSource(result.zoneInClientSends, kActorId), "a PrivateAreaMasterPast session should not see an open-world ambient mob");
}

static void VerifyPrivateAreaArrivalPacketShape(
    std::uint32_t zoneId,
    std::uint32_t privateAreaLevel,
    std::size_t   privateActorCount,
    std::size_t   expectedInstantiateCount)
{
    bahamut::map::CharacterCore character = MakeCharacter(193);
    character.destinationZoneId           = zoneId;
    character.destinationSpawnType        = 3;
    character.currentPrivateArea          = "PrivateAreaMasterPast";
    character.currentPrivateAreaType      = privateAreaLevel;

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(std::move(character));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry({ zoneId });
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    runtime.SetForcedInstanceActorSpawn(
        MakePrivateAreaArrivalRoster(zoneId, privateAreaLevel, privateActorCount));

    bahamut::map::MapRuntimeResult result =
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, false });

    BAHAMUT_REQUIRE(result.Succeeded(), "private-area arrival transfer should process");
    BAHAMUT_REQUIRE(CountOpcode(result.zoneInClientSends, bahamut::protocol::MapServerOpcode::ActorInstantiate) == expectedInstantiateCount, "private-area arrival should instantiate only four core actors plus its scoped NPC roster");
    BAHAMUT_REQUIRE(CountOpcode(result.zoneInClientSends, bahamut::protocol::MapServerOpcode::MassDeleteActorX11) == 2, "private-area arrival keep list should fit in two eight-actor chunks");
    BAHAMUT_REQUIRE(CountOpcode(result.zoneInClientSends, bahamut::protocol::MapServerOpcode::MassDeleteActorStart) == 1, "private-area arrival should open one keep-list mass delete");
    BAHAMUT_REQUIRE(CountOpcode(result.zoneInClientSends, bahamut::protocol::MapServerOpcode::DeleteAllActors) == 1, "private-area arrival should close one keep-list mass delete");
}

TEST_CASE("Limsa private area arrivals match reference actor counts", "[map][map-runtime-login]")
{
    VerifyPrivateAreaArrivalPacketShape(230, 1, 11, 15);
    VerifyPrivateAreaArrivalPacketShape(133, 2, 12, 16);
}

TEST_CASE("Owned director zone in projection skips off zone directors", "[map][map-runtime-login]")
{
    bahamut::map::CharacterCore character =
        bahamut::test::MakeTestCharacter(2, 0x100, "Aldric");
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(std::move(character));
    bahamut::map::ZoneRegistry     zoneRegistry = bahamut::test::ProductionZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    bahamut::map::MapRuntimeResult beginResult =
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true });
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(beginResult.Succeeded(), "director zone filter session begin should process");
    BAHAMUT_REQUIRE(session != nullptr, "director zone filter should keep session");

    const std::uint32_t     currentZoneId   = session->character->currentZoneId;
    const std::uint32_t     matchingActorId = bahamut::map::MakeDirectorActorId(currentZoneId, 0);
    const std::uint32_t     offZoneActorId  = bahamut::map::MakeDirectorActorId(193, 1);
    constexpr std::uint32_t kOffZoneZoneId  = 193;
    session->directors.push_back(
        bahamut::map::MapDirectorState{
            1,
            matchingActorId,
            currentZoneId,
            "OpeningDirector",
            0,
            {},
            false,
            true,
            true,
            false,
            false,
            {},
            {} });
    session->directors.push_back(
        bahamut::map::MapDirectorState{
            2,
            offZoneActorId,
            kOffZoneZoneId,
            "QuestDirectorMan0l001",
            0,
            {},
            false,
            true,
            true,
            false,
            false,
            {},
            {} });

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    loginBytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(loginBytes.has_value(), "director zone filter login stream should build");

    bahamut::map::MapRuntimeResult result = runtime.ProcessClientPacketStream(*loginBytes);

    BAHAMUT_REQUIRE(result.Succeeded(), "director zone filter login should process");
    BAHAMUT_REQUIRE(ContainsAddActorFromSource(result.zoneInClientSends, matchingActorId), "a director on the session's current zone should project at zone-in");
    BAHAMUT_REQUIRE(!ContainsAddActorFromSource(result.zoneInClientSends, offZoneActorId), "a director on another zone should not project at zone-in");
}

static bool SelfInstantiateBindsDirector(
    std::span<const bahamut::protocol::SubPacket> packets,
    std::uint32_t                                 actorId,
    std::uint32_t                                 directorActorId)
{
    const std::array<std::uint8_t, 5> needle = {
        0x06,
        static_cast<std::uint8_t>(directorActorId >> 24),
        static_cast<std::uint8_t>(directorActorId >> 16),
        static_cast<std::uint8_t>(directorActorId >> 8),
        static_cast<std::uint8_t>(directorActorId)
    };
    for (const bahamut::protocol::SubPacket& packet : packets)
    {
        if (!HasOpcode(packet, bahamut::protocol::MapServerOpcode::ActorInstantiate) ||
            packet.header.sourceId != actorId)
        {
            continue;
        }

        return std::search(
                   packet.payload.begin(),
                   packet.payload.end(),
                   needle.begin(),
                   needle.end()) != packet.payload.end();
    }

    return false;
}

TEST_CASE("Player zone in bind skips off zone login director", "[map][map-runtime-login]")
{
    for (int scenarioIndex = 0; scenarioIndex < 2; ++scenarioIndex)
    {
        const bool                  offZone = scenarioIndex == 1;
        bahamut::map::CharacterCore character =
            bahamut::test::MakeTestCharacter(2, 0x100, "Aldric");
        bahamut::test::TestChar characterFixture =
            bahamut::test::TestChar::Create(std::move(character));
        bahamut::map::ZoneRegistry     zoneRegistry = bahamut::test::ProductionZoneRegistry();
        bahamut::map::SeededMapRuntime runtime(zoneRegistry);

        bahamut::map::MapRuntimeResult beginResult =
            runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true });
        bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
        BAHAMUT_REQUIRE(beginResult.Succeeded(), "login director bind session begin should process");
        BAHAMUT_REQUIRE(session != nullptr, "login director bind should keep session");

        const std::uint32_t currentZoneId   = session->character->currentZoneId;
        const std::uint32_t directorZoneId  = offZone ? 193U : currentZoneId;
        const std::uint32_t directorActorId = bahamut::map::MakeDirectorActorId(directorZoneId, 3);
        session->directors.push_back(
            bahamut::map::MapDirectorState{
                3,
                directorActorId,
                directorZoneId,
                "QuestDirectorMan0l001",
                0,
                {},
                false,
                true,
                true,
                false,
                true,
                {},
                {} });
        session->loginDirectorActorId = directorActorId;

        std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
        std::optional<std::vector<std::uint8_t>>    loginBytes =
            login.has_value() ? MakeStream({ *login }) : std::nullopt;
        BAHAMUT_REQUIRE(loginBytes.has_value(), "login director bind login stream should build");

        bahamut::map::MapRuntimeResult result = runtime.ProcessClientPacketStream(*loginBytes);
        BAHAMUT_REQUIRE(result.Succeeded(), "login director bind login should process");

        const bool bound = SelfInstantiateBindsDirector(result.zoneInClientSends, 0x100, directorActorId);
        if (offZone)
        {
            BAHAMUT_REQUIRE(!bound, "an off-zone login director should not ride the player instantiate");
        }
        else
        {
            BAHAMUT_REQUIRE(bound, "a current-zone login director should ride the player instantiate");
        }
    }
}

TEST_CASE("Content update driver applies roster mutators", "[map][map-runtime-login]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime              luaRuntime;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetLevelGrowth(MakeTestLevelGrowth());

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        (login.has_value()) ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "content driver login stream should build");
    static_cast<void>(RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes));

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "content driver session should exist");

    const std::uint32_t zoneId      = session->zoneId;
    const std::uint32_t mobActorId  = bahamut::map::MakeNpcActorId(zoneId, 1);
    const std::uint32_t allyActorId = bahamut::map::MakeNpcActorId(zoneId, 4);

    bahamut::map::MobState& mob  = runtime.Mobs().GetOrCreate(mobActorId);
    mob.actorId                  = mobActorId;
    mob.zoneId                   = zoneId;
    mob.hp                       = 250;
    mob.hpMax                    = 250;
    mob.position                 = bahamut::map::CharacterPosition{ 0.000, 0.000, 0.000, 0.000 };
    bahamut::map::MobState& ally = runtime.Mobs().GetOrCreate(allyActorId);
    ally.actorId                 = allyActorId;
    ally.zoneId                  = zoneId;
    ally.hp                      = 600;
    ally.hpMax                   = 600;
    ally.currentAIState          = bahamut::map::MobAIState::Engaged;
    mob.currentAIState           = bahamut::map::MobAIState::Idle;

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = 0;
    contentArea.ownerSessionId  = 0x100;
    contentArea.starterActorId  = session->character->id;
    contentArea.parentZoneId    = zoneId;
    contentArea.directorActorId = bahamut::map::MakeDirectorActorId(zoneId, 0);
    contentArea.areaName        = "SimpleContent30010";
    const auto pushActor        = [&contentArea, zoneId](std::uint32_t number, bool hostile)
    {
        bahamut::map::MapContentActorState actor;
        actor.contentAreaId = 0;
        actor.actorNumber   = number;
        actor.actorId       = bahamut::map::MakeNpcActorId(zoneId, number);
        actor.isBattleNpc   = true;
        actor.isHostile     = hostile;
        actor.hp            = 0;
        actor.hpMax         = 0;
        contentArea.spawnedActorIds.push_back(actor.actorId);
        contentArea.spawnedActors.push_back(std::move(actor));
    };
    pushActor(1, true);  // mob
    pushActor(4, false); // ally
    // Hand-built areas skip the content warp, so stamp the owner the way the
    // warp does or the instance-scoped tick output reaches nobody.
    session->zoneInComplete                      = true;
    session->character->currentPrivateArea       = contentArea.areaName;
    session->character->currentPrivateAreaType   = contentArea.privateAreaType;
    session->character->currentContentInstanceId = bahamut::map::ContentInstanceIdOf(contentArea);
    session->contentAreas.push_back(std::move(contentArea));

    luaRuntime.contentHookExecuted   = true;
    luaRuntime.contentHookScriptPath = "instances/quests/Central_Shroud/Sundered_Skies";

    bahamut::map::MapLuaRuntimeAction setHp;
    setHp.kind    = bahamut::map::MapLuaRuntimeActionKind::ContentActorSetHp;
    setHp.actorId = mobActorId;
    setHp.hpValue = 7;

    bahamut::map::MapLuaRuntimeAction moveTo;
    moveTo.kind                = bahamut::map::MapLuaRuntimeActionKind::ContentActorMoveTo;
    moveTo.actorId             = mobActorId;
    moveTo.destinationPosition = bahamut::map::CharacterPosition{ 10.000, 0.000, 20.000, 1.500 };
    moveTo.actorState          = 2;

    bahamut::map::MapLuaRuntimeAction enmity;
    enmity.kind          = bahamut::map::MapLuaRuntimeActionKind::ContentActorAddBaseEnmity;
    enmity.actorId       = allyActorId;
    enmity.targetActorId = mobActorId;

    luaRuntime.contentRuntimeActions = { setHp, moveTo, enmity };

    runtime.TickContentUpdate(12345);

    const bahamut::map::MobState* mobAfter  = runtime.Mobs().Get(mobActorId);
    const bahamut::map::MobState* allyAfter = runtime.Mobs().Get(allyActorId);
    bahamut::map::MapSession*     after     = runtime.Sessions().GetSession(0x100);

    bool onUpdateFired = false;
    for (const LuaContentHookCall& call : luaRuntime.contentHookCalls)
    {
        if (call.functionName == "onUpdate" && call.contentAreaId == 0)
        {
            onUpdateFired = true;
        }
    }

    std::uint32_t mobMirrorHp  = 0;
    std::uint32_t allyMirrorHp = 0;
    bool          mobEngaged   = false;
    bool          allyEngaged  = false;
    if (after != nullptr && !after->contentAreas.empty())
    {
        for (const bahamut::map::MapContentActorState& actor : after->contentAreas[0].spawnedActors)
        {
            if (actor.actorId == mobActorId)
            {
                mobMirrorHp = actor.hp;
                mobEngaged  = actor.combatEngaged;
            }
            if (actor.actorId == allyActorId)
            {
                allyMirrorHp = actor.hp;
                allyEngaged  = actor.combatEngaged;
            }
        }
    }

    std::vector<bahamut::protocol::SubPacket> sends    = runtime.DrainPendingSessionSends(0x100);
    bool                                      moveSent = false;
    for (const bahamut::protocol::SubPacket& packet : sends)
    {
        if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::MoveActorToPosition) && packet.header.sourceId == mobActorId)
        {
            moveSent = true;
        }
    }

    BAHAMUT_REQUIRE(onUpdateFired, "the driver should fire the content area onUpdate hook");
    BAHAMUT_REQUIRE((mobAfter != nullptr && mobAfter->hp == 7), "SetHP should write the mob's registry HP");
    BAHAMUT_REQUIRE((mobAfter != nullptr && mobAfter->position.x == 10.0 && mobAfter->position.z == 20.0), "MoveTo should reposition the mob in the registry");
    BAHAMUT_REQUIRE(moveSent, "MoveTo should emit a 0x00CF move for the mob");
    BAHAMUT_REQUIRE((allyAfter != nullptr && allyAfter->enmity.EnmityForEntity(mobActorId).has_value()), "AddBaseEnmity should seed the ally's enmity toward its target");
    BAHAMUT_REQUIRE((mobMirrorHp == 7 && allyMirrorHp == 600), "the content-actor HP mirror should reflect scripted writes immediately");
    BAHAMUT_REQUIRE((allyEngaged && !mobEngaged), "the driver should mirror engagement from the mob AI state so the roster IsEngaged is live");
}

TEST_CASE("Content update driver ignores moveTo on a dead mob", "[map][map-runtime-login]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime              luaRuntime;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetLevelGrowth(MakeTestLevelGrowth());

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        (login.has_value()) ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "dead mob moveTo login stream should build");
    static_cast<void>(RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes));

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "dead mob moveTo session should exist");

    const std::uint32_t zoneId     = session->zoneId;
    const std::uint32_t mobActorId = bahamut::map::MakeNpcActorId(zoneId, 1);

    bahamut::map::MobState& mob = runtime.Mobs().GetOrCreate(mobActorId);
    mob.actorId                 = mobActorId;
    mob.zoneId                  = zoneId;
    mob.hp                      = 0;
    mob.hpMax                   = 250;
    mob.position                = bahamut::map::CharacterPosition{ 3.000, 0.000, 4.000, 0.000 };
    mob.currentAIState          = bahamut::map::MobAIState::Dead;

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = 0;
    contentArea.ownerSessionId  = 0x100;
    contentArea.starterActorId  = session->character->id;
    contentArea.parentZoneId    = zoneId;
    contentArea.directorActorId = bahamut::map::MakeDirectorActorId(zoneId, 0);
    contentArea.areaName        = "SimpleContent30010";
    bahamut::map::MapContentActorState actor;
    actor.contentAreaId = 0;
    actor.actorNumber   = 1;
    actor.actorId       = mobActorId;
    actor.isBattleNpc   = true;
    actor.isHostile     = true;
    contentArea.spawnedActorIds.push_back(actor.actorId);
    contentArea.spawnedActors.push_back(std::move(actor));
    session->zoneInComplete                      = true;
    session->character->currentPrivateArea       = contentArea.areaName;
    session->character->currentPrivateAreaType   = contentArea.privateAreaType;
    session->character->currentContentInstanceId = bahamut::map::ContentInstanceIdOf(contentArea);
    session->contentAreas.push_back(std::move(contentArea));

    luaRuntime.contentHookExecuted   = true;
    luaRuntime.contentHookScriptPath = "instances/quests/Central_Shroud/Sundered_Skies";

    bahamut::map::MapLuaRuntimeAction moveTo;
    moveTo.kind                      = bahamut::map::MapLuaRuntimeActionKind::ContentActorMoveTo;
    moveTo.actorId                   = mobActorId;
    moveTo.destinationPosition       = bahamut::map::CharacterPosition{ 10.000, 0.000, 20.000, 1.500 };
    moveTo.actorState                = 2;
    luaRuntime.contentRuntimeActions = { moveTo };

    runtime.TickContentUpdate(12345);

    const bahamut::map::MobState* mobAfter = runtime.Mobs().Get(mobActorId);
    bool                          moveSent = false;
    for (const bahamut::protocol::SubPacket& packet : runtime.DrainPendingSessionSends(0x100))
    {
        if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::MoveActorToPosition) && packet.header.sourceId == mobActorId)
        {
            moveSent = true;
        }
    }

    BAHAMUT_REQUIRE((mobAfter != nullptr && mobAfter->position.x == 3.0 && mobAfter->position.z == 4.0), "MoveTo should leave a dead mob where it lies");
    BAHAMUT_REQUIRE(!moveSent, "MoveTo should not emit a 0x00CF move for a dead mob");
}

TEST_CASE("Content update driver sends the ring marker refresh", "[map][map-runtime-login]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime              luaRuntime;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetLevelGrowth(MakeTestLevelGrowth());

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        (login.has_value()) ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "marker refresh login stream should build");
    static_cast<void>(RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes));

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "marker refresh session should exist");

    const std::uint32_t zoneId     = session->zoneId;
    const std::uint32_t mobActorId = bahamut::map::MakeNpcActorId(zoneId, 1);

    bahamut::map::MobState& mob = runtime.Mobs().GetOrCreate(mobActorId);
    mob.actorId                 = mobActorId;
    mob.zoneId                  = zoneId;
    mob.hp                      = 250;
    mob.hpMax                   = 250;
    mob.position                = bahamut::map::CharacterPosition{ 3.000, 0.000, 4.000, 0.000 };
    mob.currentAIState          = bahamut::map::MobAIState::Idle;

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = 0;
    contentArea.ownerSessionId  = 0x100;
    contentArea.starterActorId  = session->character->id;
    contentArea.parentZoneId    = zoneId;
    contentArea.directorActorId = bahamut::map::MakeDirectorActorId(zoneId, 0);
    contentArea.areaName        = "SimpleContent30010";
    bahamut::map::MapContentActorState actor;
    actor.contentAreaId = 0;
    actor.actorNumber   = 1;
    actor.actorId       = mobActorId;
    actor.isBattleNpc   = true;
    actor.isHostile     = true;
    contentArea.spawnedActorIds.push_back(actor.actorId);
    contentArea.spawnedActors.push_back(std::move(actor));
    session->zoneInComplete                      = true;
    session->character->currentPrivateArea       = contentArea.areaName;
    session->character->currentPrivateAreaType   = contentArea.privateAreaType;
    session->character->currentContentInstanceId = bahamut::map::ContentInstanceIdOf(contentArea);
    session->contentAreas.push_back(std::move(contentArea));

    luaRuntime.contentHookExecuted   = true;
    luaRuntime.contentHookScriptPath = "instances/quests/Central_Shroud/Sundered_Skies";

    const std::uint32_t characterId = session->character->id;

    bahamut::map::MapLuaRuntimeAction refresh;
    refresh.kind                     = bahamut::map::MapLuaRuntimeActionKind::ContentActorRefreshMapMarker;
    refresh.actorId                  = mobActorId;
    luaRuntime.contentRuntimeActions = { refresh };

    runtime.TickContentUpdate(12345);

    std::size_t refreshes = 0;
    for (const bahamut::protocol::SubPacket& packet : runtime.DrainPendingSessionSends(0x100))
    {
        if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::RunEventFunction) && packet.header.sourceId == characterId)
        {
            const std::string payload(packet.payload.begin(), packet.payload.end());
            if (payload.find("_setMapMarker") != std::string::npos && payload.find("caution") != std::string::npos)
            {
                ++refreshes;
            }
        }
    }

    BAHAMUT_REQUIRE(refreshes == 1, "the marker refresh should send one _setMapMarker (nil, exit, caution) run-event to the owner");
}

TEST_CASE("Content update driver applies sequential player add EXP", "[map][map-runtime-login]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.classExperience.thm         = 0;
    character.classLevels.thm             = 1;
    character.restBonus                   = 1100;

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry, luaRuntime);
    runtime.SetLevelGrowth(MakeTestLevelGrowth());

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        (login.has_value()) ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "sequential content AddExp login stream should build");
    static_cast<void>(RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes));

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "sequential content AddExp session should exist");

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = 0;
    contentArea.ownerSessionId  = 0x100;
    contentArea.starterActorId  = session->character->id;
    contentArea.parentZoneId    = session->zoneId;
    contentArea.directorActorId = bahamut::map::MakeDirectorActorId(session->zoneId, 0);
    contentArea.areaName        = "SimpleContent30010";
    session->contentAreas.push_back(std::move(contentArea));

    luaRuntime.contentHookExecuted   = true;
    luaRuntime.contentHookScriptPath = "instances/quests/Central_Shroud/Sundered_Skies";

    bahamut::map::MapLuaRuntimeAction addExp;
    addExp.kind                      = bahamut::map::MapLuaRuntimeActionKind::PlayerAddExp;
    addExp.expAmount                 = 1000;
    luaRuntime.contentRuntimeActions = { addExp, addExp, addExp };

    runtime.TickContentUpdate(12345);

    bahamut::map::MapSession* after = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE((after != nullptr && after->character.has_value()), "sequential content AddExp session should keep its character");
    BAHAMUT_REQUIRE(SavedClassExperienceCalls(characterInterface.db).size() == 3, "sequential content AddExp should persist once per kill");
    BAHAMUT_REQUIRE((!SavedClassExperienceCalls(characterInterface.db).empty() && SavedClassExperienceCalls(characterInterface.db).back().thm == 850), "sequential content AddExp should carry the final within-level skill points forward across all three grants");
    BAHAMUT_REQUIRE((after != nullptr && after->character->classExperience.thm == 850), "sequential content AddExp should update in-memory thm experience to the final carry-over");
    BAHAMUT_REQUIRE((after != nullptr && after->character->classLevels.thm == 4), "sequential content AddExp should cross three level thresholds (1->2->3->4) across the three kills");
    BAHAMUT_REQUIRE((after != nullptr && after->character->parameters.mainSkillLevel == 4), "sequential content AddExp should keep mainSkillLevel in sync for the damage formula");
    BAHAMUT_REQUIRE((after != nullptr && after->character->restBonusExpRate == 1.0F), "content AddExp level-ups should refresh the rested-rate denominator");
    BAHAMUT_REQUIRE((SavedClassLevelsCalls(characterInterface.db).size() == 3 && SavedClassLevelsCalls(characterInterface.db).back().thm == 4), "sequential content AddExp should persist the final class level");
}

// BuildScriptActorInitParams lays out a class-path Lua string, five false
// booleans, then the actor class id as a big-endian Lua int32.
static bool InitParamsCarryActorClassId(const bahamut::map::ScriptActorSpawnDefinition& definition)
{
    const std::size_t offset = definition.classPath.size() + 7;
    if (definition.encodedInitParams.size() < offset + 5)
    {
        return false;
    }

    const std::vector<std::uint8_t>& params = definition.encodedInitParams;
    const std::uint32_t              value =
        (static_cast<std::uint32_t>(params[offset + 1]) << 24) | (static_cast<std::uint32_t>(params[offset + 2]) << 16) | (static_cast<std::uint32_t>(params[offset + 3]) << 8) | static_cast<std::uint32_t>(params[offset + 4]);
    return params[offset] == 0x00 && value == definition.actorClassId;
}

TEST_CASE("Building ambient mob spawns maps rows to records", "[map][map-runtime-login]")
{
    // Keep this projection test independent of process-global multipliers.
    const bahamut::map::MapSettings priorSettings = bahamut::map::ActiveMapSettings();
    bahamut::map::SetActiveMapSettings(bahamut::map::MapSettings{});

    bahamut::map::data::pools::Pool pathPool;
    pathPool.clientClassPath = "pool fallback";
    const bool canonicalPath = bahamut::map::data::ResolveClassPath(pathPool, { "canonical" }) == "canonical" &&
                               bahamut::map::data::ResolveClassPath(pathPool, {}) == "pool fallback";

    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ 166, 170 });

    std::unordered_map<std::uint32_t, bahamut::map::CharacterAppearance> appearances;
    bahamut::map::CharacterAppearance                                    wolfAppearance;
    wolfAppearance.modelId = 0xBEEF;
    appearances.insert_or_assign(2201407U, wolfAppearance);

    const auto makeRow = [](std::uint32_t bnpcId, std::uint32_t zoneId, std::uint32_t hp, std::uint32_t allegiance, std::uint32_t classId, std::uint32_t job)
    {
        bahamut::map::AmbientMobRow row;
        row.bnpcId             = bnpcId;
        row.zoneId             = zoneId;
        row.hp                 = hp;
        row.allegiance         = allegiance;
        row.respawnTimeSeconds = 60;
        row.spawnStartHour     = 20;
        row.spawnEndHour       = 8;
        row.spawnWeather       = 8017;
        row.scriptName         = "bloodthirsty_wolf";
        row.actorClassId       = classId;
        row.currentJob         = job;
        row.behaviorFlags      = bahamut::map::MobBehaviorFlags::Aggressive;
        row.classPath          = "/Chara/Npc/Monster/Lemming/LemmingStandard";
        return row;
    };

    std::vector<bahamut::map::AmbientMobRow> rows;
    rows.push_back(makeRow(3, 166, 0, 0, 2201407, 0));    // wolf 1: hostile, hp default, appearance
    rows.push_back(makeRow(4, 166, 0, 0, 2201407, 0));    // wolf 2: same zone -> next per-zone index
    rows.push_back(makeRow(11, 170, 800, 1, 9999, 22));   // ally caster, separate zone counter
    rows.push_back(makeRow(99, 99999, 0, 0, 2201407, 0)); // unregistered zone -> dropped
    rows[0].level       = 25;
    rows[0].skillListId = 2;
    rows[2].scriptName  = "wharf_rat";
    rows[2].eventConditionsJson =
        R"({"noticeEventConditions":[{"unknown1":0,"unknown2":1,"conditionName":"noticeEvent"}]})";

    std::vector<bahamut::map::AmbientMobSpawn> spawns =
        bahamut::map::BuildAmbientMobSpawns(rows, appearances, zoneRegistry);

    constexpr std::uint32_t kBase  = bahamut::map::kAmbientMobActorNumberBase;
    const bool              wolfOk = spawns.size() == 3 && spawns[0].bnpcId == 3 && spawns[0].spawn.actorNumber == kBase + 0 && spawns[0].spawn.actorId == bahamut::map::MakeNpcActorId(166, kBase + 0) && spawns[0].spawn.actorNumber < bahamut::map::kAmbientMobActorNumberCap && spawns[0].spawn.battleKind == bahamut::map::ScriptActorBattleKind::HostileBattleNpc && spawns[0].spawn.appearance.modelId == 0xBEEF && spawns[0].level == 25 && spawns[0].skillListId == 2 && spawns[0].respawnTimeSeconds == 60 && spawns[0].spawnStartHour == 20 && spawns[0].spawnEndHour == 8 && spawns[0].spawnWeather == 8017 && spawns[0].parameters.hpMax == 565 && spawns[0].parameters.mpMax == 600 && spawns[0].parameters.strength == 92 && spawns[0].parameters.vitality == 92 && spawns[0].parameters.dexterity == 92 && spawns[0].parameters.intelligence == 92 && spawns[0].parameters.mind == 92 && spawns[0].parameters.piety == 92 && !spawns[0].isCaster && spawns[0].behaviorFlags == bahamut::map::MobBehaviorFlags::Aggressive;

    const bool wolf2Ok = spawns.size() == 3 && spawns[1].bnpcId == 4 && spawns[1].spawn.actorNumber == kBase + 1 && spawns[1].spawn.actorId == bahamut::map::MakeNpcActorId(166, kBase + 1);

    const bool casterOk = spawns.size() == 3 && spawns[2].bnpcId == 11 && spawns[2].spawn.actorNumber == kBase + 0 && spawns[2].spawn.actorId == bahamut::map::MakeNpcActorId(170, kBase + 0) && spawns[2].spawn.battleKind == bahamut::map::ScriptActorBattleKind::AllyBattleNpc && spawns[2].parameters.hpMax == 800 && spawns[2].currentJob == 22 && spawns[2].isCaster && spawns[2].spawn.appearance.modelId == 0;

    const bool instantiateFieldsOk =
        spawns.size() == 3 && spawns[0].spawn.className == "LemmingStandard" && spawns[0].spawn.classPath == "/chara/npc/monster/lemming/LemmingStandard" && spawns[0].spawn.uniqueId == "bloodthirsty_wolf_3" && spawns[1].spawn.uniqueId == "bloodthirsty_wolf_4" && spawns[2].spawn.uniqueId == "wharf_rat_11";

    const bool initParamsOk =
        spawns.size() == 3 && !spawns[0].spawn.encodedInitParams.empty() && spawns[0].spawn.encodedInitParams.back() == bahamut::protocol::game::support::LUA_PARAM_END && InitParamsCarryActorClassId(spawns[0].spawn) && spawns[0].spawn.encodedInitParams == bahamut::map::BuildScriptActorInitParams(spawns[0].spawn.classPath, spawns[0].spawn.actorClassId, bahamut::map::BuildBattleNpcInitReturnParams(bahamut::map::PartsForRace(0U), true)) && spawns[2].spawn.encodedInitParams == bahamut::map::BuildScriptActorInitParams(spawns[2].spawn.classPath, spawns[2].spawn.actorClassId, bahamut::map::BuildOpeningNpcInitReturnParams(true));

    const bool conditionsOk =
        spawns.size() == 3 && !spawns[0].spawn.eventConditions.has_value() && spawns[2].spawn.eventConditions.has_value() && spawns[2].spawn.eventConditions->noticeEventConditions.size() == 1 && spawns[2].spawn.eventConditions->noticeEventConditions[0].conditionName == "noticeEvent";

    BAHAMUT_REQUIRE(canonicalPath, "ambient mob query should prefer canonical actor_class paths and use pool paths as fallback");
    BAHAMUT_REQUIRE(spawns.size() == 3, "BuildAmbientMobSpawns should drop the row whose zone is unregistered");
    BAHAMUT_REQUIRE(wolfOk, "wolf 1 should take zone-166 index 0, hostile battleKind, default hp, resolved appearance");
    BAHAMUT_REQUIRE(wolf2Ok, "wolf 2 should take the next zone-166 index (per-zone sequencing)");
    BAHAMUT_REQUIRE(casterOk, "the caster should restart at index 0 in zone 170, ally battleKind, explicit hp, caster flag");
    BAHAMUT_REQUIRE(instantiateFieldsOk, "ambient spawns should carry a class name, client class path, and a script-name/bnpc-id unique id");
    BAHAMUT_REQUIRE(initParamsOk, "ambient init params should carry hostile and allied opening-NPC roles");
    BAHAMUT_REQUIRE(conditionsOk, "actor_class.event_conditions should reach the ambient spawn definition");
    bahamut::map::SetActiveMapSettings(priorSettings);
}

TEST_CASE("An ambient pool with a spell list is a caster whatever its job", "[map][map-runtime-login]")
{
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ 128 });

    const auto makeRow = [](const std::uint32_t bnpcId, const std::uint32_t spellListId)
    {
        bahamut::map::AmbientMobRow row;
        row.bnpcId       = bnpcId;
        row.zoneId       = 128;
        row.scriptName   = "kobold_footman";
        row.actorClassId = 2106601;
        row.currentJob   = 3;
        row.spellListId  = spellListId;
        row.classPath    = "/Chara/Npc/Monster/Kobold/KoboldStandard";
        return row;
    };

    const std::vector<bahamut::map::AmbientMobSpawn> spawns =
        bahamut::map::BuildAmbientMobSpawns({ makeRow(1, 3), makeRow(2, 0) }, {}, zoneRegistry);
    BAHAMUT_REQUIRE(spawns.size() == 2, "both ambient rows should build a spawn");
    BAHAMUT_REQUIRE((spawns[0].isCaster && spawns[0].spellListId == 3U), "a gladiator-job pool with spell list 3 should cast");
    BAHAMUT_REQUIRE(!spawns[1].isCaster, "a gladiator-job pool without a spell list should not be a caster");
}

TEST_CASE("Ambient mob instantiate packet is well formed", "[map][map-runtime-login]")
{
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ 170 });

    bahamut::map::AmbientMobRow row;
    row.bnpcId       = 1;
    row.zoneId       = 170;
    row.scriptName   = "wharf_rat";
    row.actorClassId = 2104001;
    row.classPath    = "/Chara/Npc/Monster/Lemming/LemmingStandard";

    std::vector<bahamut::map::AmbientMobSpawn> spawns =
        bahamut::map::BuildAmbientMobSpawns({ row }, {}, zoneRegistry);
    BAHAMUT_REQUIRE(spawns.size() == 1, "the ambient row should build one spawn");

    bahamut::map::ScriptActorSpawnPlan plan =
        bahamut::map::BuildScriptActorSpawnPlan(spawns[0].spawn);
    const bahamut::protocol::SubPacket* instantiate = nullptr;
    for (const bahamut::map::ScriptActorSpawnEntry& entry : plan.entries)
    {
        if (entry.HasPacket() && HasOpcode(*entry.packet, bahamut::protocol::MapServerOpcode::ActorInstantiate))
        {
            instantiate = &*entry.packet;
            break;
        }
    }

    BAHAMUT_REQUIRE(plan.Succeeded(), "ambient spawn plan should succeed");
    BAHAMUT_REQUIRE(instantiate != nullptr, "ambient spawn plan should build an ActorInstantiate packet");

    // 0x00cc payload: class name at 0x24, Lua init params from 0x44.
    constexpr std::size_t kClassNameOffset  = 0x24;
    constexpr std::size_t kInitParamsOffset = 0x44;
    const bool            classNameWritten =
        instantiate->payload.size() > kClassNameOffset && instantiate->payload[kClassNameOffset] != 0;

    bool initTerminated = false;
    for (std::size_t index = kInitParamsOffset; index < instantiate->payload.size(); ++index)
    {
        if (instantiate->payload[index] == bahamut::protocol::game::support::LUA_PARAM_END)
        {
            initTerminated = true;
            break;
        }
    }

    BAHAMUT_REQUIRE(classNameWritten, "the ambient ActorInstantiate class name field must not be 32 zero bytes");
    BAHAMUT_REQUIRE(initTerminated, "the ambient ActorInstantiate init params must reach a 0x0F terminator");
}

TEST_CASE("Login runtime calls Lua hooks in order", "[map][map-runtime-login]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime              luaRuntime;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua runtime setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua runtime stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua runtime stream should process");
    BAHAMUT_REQUIRE(luaRuntime.calls.size() == 3, "login Lua runtime should call three player hooks");

    BAHAMUT_REQUIRE(luaRuntime.calls[0].hook == bahamut::map::MapLuaHookKind::OnBeginLogin, "login Lua runtime should call onBeginLogin first");
    BAHAMUT_REQUIRE(luaRuntime.calls[1].hook == bahamut::map::MapLuaHookKind::OnZoneIn, "login Lua runtime should call zone-in hook during DoZoneIn");
    BAHAMUT_REQUIRE(luaRuntime.calls[2].hook == bahamut::map::MapLuaHookKind::OnLogin, "login Lua runtime should call onLogin after DoZoneIn");
    BAHAMUT_REQUIRE((luaRuntime.calls[0].sessionId == 0x100 && luaRuntime.calls[1].sessionId == 0x100 && luaRuntime.calls[2].sessionId == 0x100), "login Lua runtime should pass session id to all hooks");
    BAHAMUT_REQUIRE((luaRuntime.calls[0].characterId == 0x100 && luaRuntime.calls[1].characterId == 0x100 && luaRuntime.calls[2].characterId == 0x100), "login Lua runtime should pass loaded character id to all hooks");
    BAHAMUT_REQUIRE((luaRuntime.calls[0].zoneId == 23001 && luaRuntime.calls[1].zoneId == 23001 && luaRuntime.calls[2].zoneId == 23001), "login Lua runtime should pass effective zone id to all hooks");
    BAHAMUT_REQUIRE((session != nullptr && session->beginLoginLuaCallCount == 1), "login Lua runtime should record onBeginLogin");
    BAHAMUT_REQUIRE((session != nullptr && session->lastBeginLoginLuaZoneId == 23001), "login Lua runtime should record onBeginLogin zone");
    BAHAMUT_REQUIRE((session != nullptr && session->zoneInLuaCallCount == 1), "login Lua runtime should record zone-in hook");
    BAHAMUT_REQUIRE((session != nullptr && session->lastZoneInLuaZoneId == 23001), "login Lua runtime should record zone-in hook zone");
    BAHAMUT_REQUIRE((session != nullptr && session->loginLuaCallCount == 1), "login Lua runtime should record onLogin");
    BAHAMUT_REQUIRE((session != nullptr && session->lastLoginLuaZoneId == 23001), "login Lua runtime should record onLogin zone");
}

TEST_CASE("Login runtime applies a graphic change and sends appearance", "[map][map-runtime-login]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;

    bahamut::map::MapLuaRuntimeAction graphicChange;
    graphicChange.kind            = bahamut::map::MapLuaRuntimeActionKind::PlayerGraphicChange;
    graphicChange.actorId         = 0x100;
    graphicChange.appearanceSlot  = 13;
    graphicChange.appearanceValue = 0xABCD;

    bahamut::map::MapLuaRuntimeAction sendAppearance;
    sendAppearance.kind    = bahamut::map::MapLuaRuntimeActionKind::PlayerSendAppearance;
    sendAppearance.actorId = 0x100;

    luaRuntime.runtimeActionsByHook = {
        { bahamut::map::MapLuaHookKind::OnLogin, { graphicChange, sendAppearance } }
    };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "graphic apply setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "graphic apply stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(result.Succeeded(), "graphic apply stream should process");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "graphic apply should keep the session character");

    BAHAMUT_REQUIRE(session->character->appearance.appearanceIds[13] == 0xABCD, "GraphicChange should write the targeted appearance slot");
    BAHAMUT_REQUIRE(session->character->appearance.appearanceIds[12] == 0, "GraphicChange should leave other appearance slots untouched");
    BAHAMUT_REQUIRE(ContainsOpcode(result, bahamut::protocol::MapServerOpcode::SetActorAppearance), "SendAppearance should emit the 0x00D6 appearance packet");
}

TEST_CASE("Login runtime records zone in client send segment between Lua hooks", "[map][map-runtime-login]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;

    bahamut::map::MapLuaRuntimeAction beginMessage;
    beginMessage.kind          = bahamut::map::MapLuaRuntimeActionKind::SendMessage;
    beginMessage.actorId       = 0x100;
    beginMessage.messageType   = bahamut::protocol::map::kMessageTypeGeneralInfo;
    beginMessage.messageSender = "begin";
    beginMessage.message       = "onBeginLogin";

    bahamut::map::MapLuaRuntimeAction loginMessage;
    loginMessage.kind          = bahamut::map::MapLuaRuntimeActionKind::SendMessage;
    loginMessage.actorId       = 0x100;
    loginMessage.messageType   = bahamut::protocol::map::kMessageTypeGeneralInfo;
    loginMessage.messageSender = "login";
    loginMessage.message       = "onLogin";

    luaRuntime.runtimeActionsByHook = {
        { bahamut::map::MapLuaHookKind::OnBeginLogin, { beginMessage } },
        { bahamut::map::MapLuaHookKind::OnLogin, { loginMessage } }
    };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua segment setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua segment stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua segment stream should process");
    BAHAMUT_REQUIRE(result.clientSends.size() == 2, "login Lua segment should keep both Lua sends");
    BAHAMUT_REQUIRE(!result.zoneInClientSends.empty(), "login Lua segment should keep zone-in sends");
    BAHAMUT_REQUIRE(result.zoneInClientSendSegments.size() == 1, "login Lua segment should record one zone-in client send segment");

    const bahamut::map::ZoneInClientSendSegment& segment =
        result.zoneInClientSendSegments[0];
    BAHAMUT_REQUIRE(segment.clientSendInsertIndex == 1, "login Lua segment should insert zone-in after onBeginLogin sends");
    BAHAMUT_REQUIRE(segment.zoneInClientSendOffset == 0, "login Lua segment should start at first zone-in send");
    BAHAMUT_REQUIRE(segment.zoneInClientSendCount == result.zoneInClientSends.size(), "login Lua segment should cover the full zone-in send bundle");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::SendMessage), "login Lua segment should keep onBeginLogin send first");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[1], bahamut::protocol::MapServerOpcode::SendMessage), "login Lua segment should keep onLogin send second");
}

TEST_CASE("Login runtime routes Lua game message actions", "[map][map-runtime-login]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction withActor;
    withActor.kind             = bahamut::map::MapLuaRuntimeActionKind::SendGameMessage;
    withActor.actorId          = 0x100;
    withActor.textOwnerActorId = 0x100;
    withActor.textId           = 25061;
    withActor.log              = bahamut::protocol::map::kMessageTypeSystem;
    withActor.luaParams        = { LuaNumber(8040001), LuaActor(0x100) };

    bahamut::map::MapLuaRuntimeAction withoutActor;
    withoutActor.kind             = bahamut::map::MapLuaRuntimeActionKind::SendGameMessage;
    withoutActor.textOwnerActorId = bahamut::map::kWorldMasterActorId;
    withoutActor.textId           = 50014;
    withoutActor.log              = bahamut::protocol::map::kMessageTypeSystem;
    withoutActor.luaParams        = { LuaBoolean(false) };

    bahamut::map::MapLuaRuntimeAction customSender;
    customSender.kind             = bahamut::map::MapLuaRuntimeActionKind::SendGameMessageCustomSender;
    customSender.textOwnerActorId = 0x100;
    customSender.textId           = 25075;
    customSender.log              = bahamut::protocol::map::kMessageTypeSystem;
    customSender.customSender     = "custom";

    bahamut::map::MapLuaRuntimeAction displayIdSender;
    displayIdSender.kind                = bahamut::map::MapLuaRuntimeActionKind::SendGameMessageDisplayIdSender;
    displayIdSender.textOwnerActorId    = 0x100;
    displayIdSender.textId              = 25071;
    displayIdSender.log                 = bahamut::protocol::map::kMessageTypeSystem;
    displayIdSender.senderDisplayNameId = 12345;
    displayIdSender.luaParams           = { LuaString("ok") };

    bahamut::map::MapLuaRuntimeAction sendMessage;
    sendMessage.kind          = bahamut::map::MapLuaRuntimeActionKind::SendMessage;
    sendMessage.actorId       = 0x100;
    sendMessage.messageType   = bahamut::protocol::map::kMessageTypeGeneralInfo;
    sendMessage.messageSender = "Aldric";
    sendMessage.message       = "hello from Lua";

    luaRuntime.runtimeActions = {
        withActor,
        withoutActor,
        customSender,
        displayIdSender,
        sendMessage
    };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua game message setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua game message stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua game message stream should process");
    BAHAMUT_REQUIRE(result.clientSends.size() == 5, "login Lua runtime should route captured message actions");

    BAHAMUT_REQUIRE((result.clientSends[0].header.sourceId == bahamut::map::kWorldMasterActorId && result.clientSends[1].header.sourceId == bahamut::map::kWorldMasterActorId && result.clientSends[2].header.sourceId == bahamut::map::kWorldMasterActorId && result.clientSends[3].header.sourceId == bahamut::map::kWorldMasterActorId), "login Lua runtime should use world master packet source");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::GameMessageWithActor3), "login Lua runtime should route with-actor game message");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, bahamut::protocol::map::kGameMessageWithActorActorOffset) == 0x100, "login Lua runtime should write with-actor message actor");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, bahamut::protocol::map::kGameMessageWithActorTextOwnerOffset) == 0x100, "login Lua runtime should write with-actor text owner");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[0].payload, bahamut::protocol::map::kGameMessageWithActorTextIdOffset) == 25061, "login Lua runtime should write with-actor text id");
    BAHAMUT_REQUIRE(result.clientSends[0].payload[bahamut::protocol::map::kGameMessageWithActorLuaParamsOffset] == 0x00, "login Lua runtime should encode numeric message params");
    BAHAMUT_REQUIRE(ReadBigEndianUInt32At(result.clientSends[0].payload, bahamut::protocol::map::kGameMessageWithActorLuaParamsOffset + 1) == 8040001, "login Lua runtime should encode numeric message param value");
    BAHAMUT_REQUIRE(result.clientSends[0].payload[bahamut::protocol::map::kGameMessageWithActorLuaParamsOffset + 5] == 0x06, "login Lua runtime should encode actor message params");
    BAHAMUT_REQUIRE(ReadBigEndianUInt32At(result.clientSends[0].payload, bahamut::protocol::map::kGameMessageWithActorLuaParamsOffset + 6) == 0x100, "login Lua runtime should encode actor message param value");
    BAHAMUT_REQUIRE(result.clientSends[0].payload[bahamut::protocol::map::kGameMessageWithActorLuaParamsOffset + 10] == bahamut::protocol::game::support::LUA_PARAM_END, "login Lua runtime should terminate numeric message params");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[1], bahamut::protocol::MapServerOpcode::GameMessageWithoutActor2), "login Lua runtime should route without-actor game message");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[1].payload, bahamut::protocol::map::kGameMessageWithoutActorTextOwnerOffset) == bahamut::map::kWorldMasterActorId, "login Lua runtime should write without-actor text owner");
    BAHAMUT_REQUIRE(result.clientSends[1].payload[bahamut::protocol::map::kGameMessageWithoutActorLuaParamsOffset] == 0x04, "login Lua runtime should encode false message params");
    BAHAMUT_REQUIRE(result.clientSends[1].payload[bahamut::protocol::map::kGameMessageWithoutActorLuaParamsOffset + 1] == bahamut::protocol::game::support::LUA_PARAM_END, "login Lua runtime should terminate false message params");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[2], bahamut::protocol::MapServerOpcode::GameMessageCustomSender1), "login Lua runtime should route custom sender game message");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.clientSends[2], bahamut::protocol::map::kGameMessageCustomSenderSenderOffset, "custom"), "login Lua runtime should write custom sender");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[3], bahamut::protocol::MapServerOpcode::GameMessageDisplayIdSender2), "login Lua runtime should route display id sender game message");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[3].payload, bahamut::protocol::map::kGameMessageDisplayIdSenderDisplayIdOffset) == 12345, "login Lua runtime should write display id sender");
    BAHAMUT_REQUIRE(result.clientSends[3].payload[bahamut::protocol::map::kGameMessageDisplayIdSenderLuaParamsOffset] == 0x02, "login Lua runtime should encode string message params");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.clientSends[3], bahamut::protocol::map::kGameMessageDisplayIdSenderLuaParamsOffset + 1, "ok"), "login Lua runtime should write string message param");
    BAHAMUT_REQUIRE(result.clientSends[3].payload[bahamut::protocol::map::kGameMessageDisplayIdSenderLuaParamsOffset + 4] == bahamut::protocol::game::support::LUA_PARAM_END, "login Lua runtime should terminate string message params");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[4], bahamut::protocol::MapServerOpcode::SendMessage), "login Lua runtime should route SendMessage");
    BAHAMUT_REQUIRE(result.clientSends[4].header.sourceId == 0x100, "login Lua runtime should write SendMessage source actor");
    BAHAMUT_REQUIRE(result.clientSends[4].payload.size() == bahamut::protocol::map::kSendMessagePayloadSize, "login Lua runtime should write SendMessage payload size");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.clientSends[4], 0x00, "Aldric"), "login Lua runtime should write SendMessage sender");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[4].payload, bahamut::protocol::map::kSendMessageTypeOffset) == bahamut::protocol::map::kMessageTypeGeneralInfo, "login Lua runtime should write SendMessage type");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.clientSends[4], bahamut::protocol::map::kSendMessageTextOffset, "hello from Lua"), "login Lua runtime should write SendMessage text");
}

TEST_CASE("Mainhand class change initializes a zero target level atomically", "[map][class-actions][map-runtime-login]")
{
    using namespace bahamut::map;
    for (const std::uint16_t requiredLevel : { std::uint16_t{ 1 }, std::uint16_t{ 2 } })
    {
        for (const bool failLevelSave : { false, true })
        {
            if (requiredLevel == 2 && failLevelSave)
            {
                continue;
            }
            CAPTURE(requiredLevel, failLevelSave);
            auto character                 = MakeCharacter();
            character.playTime             = 1;
            character.parameters.mainSkill = bahamut::ClassId::Thm;
            character.classLevels.arc      = 0;
            character.classExperience.arc  = 321;
            for (CharacterItemPackage& package : character.itemPackages)
            {
                if (package.packageId == kCharacterItemPackageNormal)
                {
                    package.items.push_back({ 5001, 6001, 1, 1 });
                    break;
                }
            }
            bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
            if (failLevelSave)
            {
                dbInterface.db.onFailureOnce(std::string(kSaveCharacterClassLevelsSql), 1);
            }

            ZoneRegistry      zones = MakeZoneRegistry();
            FakeMapLuaRuntime lua;
            lua.runtimeActionHook = MapLuaHookKind::OnLogin;
            MapLuaItemEntry weapon;
            weapon.itemId             = 6001;
            weapon.name               = "Test Arc weapon";
            weapon.category           = "Normal/StandardItem";
            weapon.maxStack           = 1;
            weapon.mainSkill          = static_cast<std::uint8_t>(bahamut::ClassId::Arc);
            weapon.weaponDamagePower  = 10;
            weapon.damageIntervalMs   = 2500;
            weapon.isEquipment        = true;
            weapon.equipmentLevel     = requiredLevel;
            weapon.levelType          = 1;
            weapon.compatibility      = 1004;
            weapon.equipTribe         = 29;
            weapon.graphicWeaponId    = 76;
            weapon.graphicEquipmentId = 1;
            weapon.graphicVariantId   = 10;
            weapon.equipPoint         = 39;
            lua.itemDataEntries.push_back(weapon);
            MapLuaRuntimeAction equip;
            equip.kind                = MapLuaRuntimeActionKind::PlayerChangeEquipment;
            equip.inventorySlot       = 0;
            equip.hasSourceItem       = true;
            equip.sourceItemPackageId = kCharacterItemPackageNormal;
            equip.sourceItemSlot      = 0;
            lua.runtimeActions        = { equip };
            SeededMapRuntime runtime(zones, lua);
            const auto       login = BuildLanguageCodePacket(character.id, 1);
            REQUIRE(login.has_value());
            const auto bytes = MakeStream({ *login });
            REQUIRE(bytes.has_value());
            auto control = runtime.ProcessSessionBegin({ character.id, true });
            REQUIRE(control.Succeeded());
            const auto expRequest = BuildActorWorkUpdatePacket(
                character.id, character.id, "charaWork/exp");
            REQUIRE(expRequest.has_value());
            const auto primeResult = ProcessClientPacket(runtime, *expRequest);
            REQUIRE(primeResult.Succeeded());
            const auto* primed = runtime.Sessions().GetSession(character.id);
            REQUIRE(primed != nullptr);
            CHECK(primed->charaExperienceStep == 0);
            CHECK(primed->charaExperiencePosition == kCharaExperienceChunkSize);
            const auto result = RunControlThenClientStream(
                runtime, std::move(control), *bytes);
            const auto* session = runtime.Sessions().GetSession(character.id);
            REQUIRE(session != nullptr);
            REQUIRE(session->character.has_value());
            const bool expectedSuccess = requiredLevel == 1 && !failLevelSave;
            CHECK(result.Succeeded() == expectedSuccess);
            if (expectedSuccess)
            {
                CHECK(session->character->parameters.mainSkill == bahamut::ClassId::Arc);
                CHECK(session->character->parameters.mainSkillLevel == 1);
                CHECK(session->character->classLevels.arc == 1);
                const auto equipped = std::ranges::find(
                    session->character->activeEquipment.entries,
                    6001U,
                    &CharacterEquipmentEntry::itemId);
                REQUIRE(equipped != session->character->activeEquipment.entries.end());
                CHECK(equipped->equipSlot == 0);
                const auto classSaves = dbInterface.db.callsMatching(kSavePlayerClassJobSql);
                REQUIRE(classSaves.size() == 1);
                CHECK(ParamAs<std::uint16_t>(classSaves[0].params.at(0)) == static_cast<std::uint8_t>(bahamut::ClassId::Arc));
            }
            else
            {
                CHECK(session->character->parameters.mainSkill == bahamut::ClassId::Thm);
                CHECK(session->character->classLevels.arc == 0);
                CHECK(session->character->activeEquipment.entries.empty());
                CHECK(dbInterface.db.callsMatching(kSavePlayerClassJobSql).size() ==
                      ((requiredLevel == 1 && failLevelSave) ? 1 : 0));
            }
            const std::size_t expPages = static_cast<std::size_t>(std::count_if(
                result.clientSends.begin(),
                result.clientSends.end(),
                [](const auto& packet)
                {
                    return FindProperty(packet, "charaWork.battleSave.skillLevel").has_value() ||
                           FindProperty(packet, "charaWork.battleSave.skillLevelCap").has_value();
                }));
            if (expectedSuccess)
            {
                CHECK(expPages == kCharaExperiencePageCount);
                const auto expPage = std::ranges::find_if(
                    result.clientSends,
                    [](const auto& packet)
                    {
                        return FindProperty(packet, "charaWork.battleSave.skillLevel").has_value();
                    });
                REQUIRE(expPage != result.clientSends.end());
                constexpr std::size_t kArcLevelOffset = 6 + 2 * 6;
                CHECK(ReadUInt16At(expPage->payload, kArcLevelOffset) == 1);
            }
            else
            {
                CHECK(expPages == 0);
            }
            CHECK(session->charaExperienceStep == 0);
            CHECK(session->charaExperiencePosition ==
                  (expectedSuccess ? 0 : kCharaExperienceChunkSize));
            const auto saved = LoadCharacterCore(character.id);
            REQUIRE(saved.Succeeded());
            CHECK(saved.character->parameters.mainSkill == (expectedSuccess ? bahamut::ClassId::Arc : bahamut::ClassId::Thm));
            CHECK(saved.character->classLevels.arc == (expectedSuccess ? 1 : 0));
            CHECK(saved.character->classExperience.arc == 321);
            CHECK(saved.character->activeEquipment.entries.empty() != expectedSuccess);
            if (expectedSuccess)
            {
                const auto equipped = std::ranges::find(
                    saved.character->activeEquipment.entries,
                    6001U,
                    &CharacterEquipmentEntry::itemId);
                REQUIRE(equipped != saved.character->activeEquipment.entries.end());
                CHECK(equipped->equipSlot == 0);
            }
        }
    }
}

TEST_CASE("Same-class mainhand equip initializes a zero target level", "[map][class-actions][map-login][map-runtime-login]")
{
    using namespace bahamut::map;
    auto character                      = MakeCharacter();
    character.playTime                  = 1;
    character.parameters.mainSkill      = bahamut::ClassId::Arc;
    character.parameters.mainSkillLevel = 0;
    character.classLevels.arc           = 0;
    character.classExperience.arc       = 321;
    for (CharacterItemPackage& package : character.itemPackages)
    {
        if (package.packageId == kCharacterItemPackageNormal)
        {
            package.items.push_back({ 5001, 6001, 1, 1 });
            break;
        }
    }
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);

    ZoneRegistry      zones = MakeZoneRegistry();
    FakeMapLuaRuntime lua;
    lua.runtimeActionHook = MapLuaHookKind::OnBeginLogin;
    MapLuaItemEntry weapon;
    weapon.itemId             = 6001;
    weapon.name               = "Test Arc weapon";
    weapon.category           = "Normal/StandardItem";
    weapon.maxStack           = 1;
    weapon.mainSkill          = static_cast<std::uint8_t>(bahamut::ClassId::Arc);
    weapon.weaponDamagePower  = 10;
    weapon.damageIntervalMs   = 2500;
    weapon.isEquipment        = true;
    weapon.equipmentLevel     = 1;
    weapon.levelType          = 1;
    weapon.compatibility      = 1004;
    weapon.equipTribe         = 29;
    weapon.graphicWeaponId    = 76;
    weapon.graphicEquipmentId = 1;
    weapon.graphicVariantId   = 10;
    weapon.equipPoint         = 39;
    lua.itemDataEntries.push_back(weapon);
    MapLuaRuntimeAction equip;
    equip.kind                = MapLuaRuntimeActionKind::PlayerChangeEquipment;
    equip.inventorySlot       = 0;
    equip.hasSourceItem       = true;
    equip.sourceItemPackageId = kCharacterItemPackageNormal;
    equip.sourceItemSlot      = 0;
    lua.runtimeActions        = { equip };
    SeededMapRuntime runtime(zones, lua);
    const auto       login = BuildLanguageCodePacket(character.id, 1);
    REQUIRE(login.has_value());
    const auto bytes = MakeStream({ *login });
    REQUIRE(bytes.has_value());
    auto control = runtime.ProcessSessionBegin({ character.id, true });
    REQUIRE(control.Succeeded());
    const auto* primed = runtime.Sessions().GetSession(character.id);
    REQUIRE(primed != nullptr);
    CHECK(primed->charaExperienceStep == 0);
    CHECK(primed->charaExperiencePosition == 0);

    const auto result = RunControlThenClientStream(
        runtime, std::move(control), *bytes);
    const auto* session = runtime.Sessions().GetSession(character.id);
    REQUIRE(session != nullptr);
    REQUIRE(session->character.has_value());
    REQUIRE(result.Succeeded());
    CHECK(session->character->parameters.mainSkill == bahamut::ClassId::Arc);
    CHECK(session->character->parameters.mainSkillLevel == 1);
    CHECK(session->character->classLevels.arc == 1);
    CHECK(session->character->classExperience.arc == 321);
    const auto equipped = std::ranges::find(
        session->character->activeEquipment.entries,
        6001U,
        &CharacterEquipmentEntry::itemId);
    REQUIRE(equipped != session->character->activeEquipment.entries.end());
    CHECK(equipped->equipSlot == 0);
    REQUIRE(SavedClassLevelsCalls(dbInterface.db).size() == 1);
    CHECK(SavedClassLevelsCalls(dbInterface.db)[0].arc == 1);
    CHECK(dbInterface.db.callsMatching(kSavePlayerClassJobSql).empty());

    const std::size_t expPages = static_cast<std::size_t>(std::count_if(
        result.clientSends.begin(),
        result.clientSends.end(),
        [](const auto& packet)
        {
            return FindProperty(packet, "charaWork.battleSave.skillLevel").has_value() ||
                   FindProperty(packet, "charaWork.battleSave.skillLevelCap").has_value();
        }));
    CHECK(expPages == kCharaExperiencePageCount);
    const auto expPage = std::ranges::find_if(
        result.clientSends,
        [](const auto& packet)
        {
            return FindProperty(packet, "charaWork.battleSave.skillLevel").has_value();
        });
    REQUIRE(expPage != result.clientSends.end());
    constexpr std::size_t kArcLevelOffset = 6 + 2 * 6;
    CHECK(ReadUInt16At(expPage->payload, kArcLevelOffset) == 1);
    CHECK(session->charaExperienceStep == 0);
    CHECK(session->charaExperiencePosition == 0);

    const auto saved = LoadCharacterCore(character.id);
    REQUIRE(saved.Succeeded());
    CHECK(saved.character->parameters.mainSkill == bahamut::ClassId::Arc);
    CHECK(saved.character->classLevels.arc == 1);
    CHECK(saved.character->classExperience.arc == 321);
    const auto savedEquipped = std::ranges::find(
        saved.character->activeEquipment.entries,
        6001U,
        &CharacterEquipmentEntry::itemId);
    REQUIRE(savedEquipped != saved.character->activeEquipment.entries.end());
    CHECK(savedEquipped->equipSlot == 0);
}

static bahamut::map::CharacterCore MakeInterruptedArcherCharacter()
{
    bahamut::map::CharacterCore character = MakeCharacter(184);
    character.initialTown                 = 3;
    character.tribe                       = 1;
    character.playTime                    = 1;
    character.parameters.mainSkill        = bahamut::ClassId::Arc;
    character.parameters.mainSkillLevel   = 1;
    character.currentJob                  = bahamut::kNoClassId;
    character.activeEquipment.entries.clear();
    return character;
}

// A first-login archer whose starter loadout comes from the Lua starter actions.
static bahamut::map::CharacterCore MakeFreshLuaArcherCharacter()
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.initialTown                 = 0;
    character.tribe                       = 1;
    character.guardian                    = 1;
    character.playTime                    = 0;
    character.parameters.mainSkill        = bahamut::ClassId::Arc;
    character.parameters.mainSkillLevel   = 1;
    character.classLevels.arc             = 1;
    character.currentJob                  = bahamut::kNoClassId;
    character.activeEquipment.entries.clear();
    return character;
}

static bahamut::map::MapRuntimeResult RunStarterLuaLogin(bahamut::map::MapRuntime& runtime)
{
    const auto login = BuildLanguageCodePacket(0x100, 1);
    const auto bytes = MakeStream({ *login });
    return RunControlThenClientStream(runtime, runtime.ProcessSessionBegin({ 0x100, true }), *bytes);
}

TEST_CASE("Interrupted archer starter reload is atomic and one time", "[map][starter][map-runtime-login]")
{
    using namespace bahamut::map;
    for (const std::string_view failedQuery : { kInsertCharacterInventoryItemSql, kEquipCharacterInventoryItemSql, kSaveCharacterEquipmentAppearanceSql, kSaveCharacterVarSql })
    {
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(MakeInterruptedArcherCharacter());
        ZoneRegistry                                              zones = MakeZoneRegistry({ 184 });
        FakeMapLuaRuntime                                         lua;
        dbInterface.db.onFailureOnce(std::string(failedQuery), 1);
        SeededMapRuntime       failed(zones, lua);
        const MapRuntimeResult rejected = failed.ProcessSessionBegin({ 0x100, true });
        CHECK_FALSE(rejected.Succeeded());
        CHECK(rejected.clientSends.empty());
        const CharacterLoadResult afterFailure = LoadCharacterCore(0x100);
        REQUIRE(afterFailure.Succeeded());
        CHECK(afterFailure.character->activeEquipment.entries.empty());
        CHECK(std::none_of(afterFailure.character->vars.begin(), afterFailure.character->vars.end(), [](const CharacterVar& var)
                           {
                               return var.name == "StarterArcherArrows";
                           }));
        CHECK(afterFailure.character->itemPackages[0].items.empty());

        SeededMapRuntime recovered(zones, lua);
        REQUIRE(recovered.ProcessSessionBegin({ 0x100, true }).Succeeded());
        MapSession* session = recovered.Sessions().GetSession(0x100);
        REQUIRE(session != nullptr);
        const auto& items = session->character->itemPackages[0].items;
        const auto  arrow = std::find_if(items.begin(), items.end(), [](const CharacterInventoryItem& item)
                                         {
                                            return item.itemId == 3920016;
                                         });
        REQUIRE(arrow != items.end());
        CHECK(arrow->quantity == 999);
        CHECK(arrow->quality == 1);
        CHECK(arrow->serverItemId > 0);
        const auto pack = std::find_if(session->character->activeEquipment.entries.begin(),
                                       session->character->activeEquipment.entries.end(),
                                       [](const CharacterEquipmentEntry& entry)
                                       {
                                           return entry.equipSlot == 5;
                                       });
        REQUIRE(pack != session->character->activeEquipment.entries.end());
        CHECK(pack->serverItemId == arrow->serverItemId);
        const auto arrowId   = arrow->serverItemId;
        const auto arrowSlot = static_cast<std::uint16_t>(arrow - items.begin());
        dbInterface.db.TrackServerItemIdForCleanup(0x100, arrowId);
        REQUIRE(recovered.Inventory().ItemPackageRemoveItemAtSlot(0x100, 0x100, 0, arrowSlot, 998).Succeeded());
        SeededMapRuntime repeated(zones, lua);
        REQUIRE(repeated.ProcessSessionBegin({ 0x100, true }).Succeeded());
        const auto& remaining = repeated.Sessions().GetSession(0x100)->character->itemPackages[0].items;
        REQUIRE(remaining.size() == 8);
        CHECK(remaining[arrowSlot].serverItemId == arrowId);
        CHECK(remaining[arrowSlot].quantity == 1);
        REQUIRE(repeated.Inventory().ItemPackageRemoveItemAtSlot(0x100, 0x100, 0, arrowSlot, 1).Succeeded());
        CharacterEquipmentChange unequip;
        unequip.characterId = 0x100;
        unequip.classId     = static_cast<std::uint8_t>(bahamut::ClassId::Arc);
        unequip.equipSlot   = 10;
        unequip.appearance  = session->character->appearance;
        REQUIRE(bahamut::test::SaveEquipmentChangeInTransaction(unequip).Succeeded());
        SeededMapRuntime depleted(zones, lua);
        REQUIRE(depleted.ProcessSessionBegin({ 0x100, true }).Succeeded());
        const auto& depletedItems = depleted.Sessions().GetSession(0x100)->character->itemPackages[0].items;
        CHECK(depletedItems.size() == 7);
        CHECK(std::none_of(depletedItems.begin(), depletedItems.end(), [](const CharacterInventoryItem& item)
                           {
                               return item.itemId == 3920016;
                           }));
    }
}

TEST_CASE("Fresh archer login persists one atomic loadout without zero playtime refill", "[map][starter][lua][map-runtime-login]")
{
    using namespace bahamut::map;
    QueryItems query;
    const auto catalog = query.GetItems();
    REQUIRE(catalog.Succeeded());
    for (const std::string_view failedQuery : { std::string_view{}, kInsertCharacterInventoryItemSql, kEquipCharacterInventoryItemSql, kSaveCharacterEquipmentAppearanceSql, kSaveCharacterVarSql })
    {
        CharacterCore character             = MakeCharacter();
        character.initialTown               = 0;
        character.tribe                     = 1;
        character.guardian                  = 1;
        character.playTime                  = 0;
        character.parameters.mainSkill      = bahamut::ClassId::Arc;
        character.parameters.mainSkillLevel = 1;
        character.classLevels.arc           = 1;
        character.currentJob                = bahamut::kNoClassId;
        character.activeEquipment.entries.clear();
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
        ZoneRegistry                                              zones = MakeZoneRegistry();
        bahamut::lua::LuaHost                                     host(std::filesystem::current_path() / "scripts");
        LuaHostMapRuntime                                         lua(host, std::vector<MapLuaStaticActorEntry>{}, std::vector<MapLuaStaticActorEntry>{}, catalog.entries);
        SeededMapRuntime                                          runtime(zones, lua);
        const auto                                                runLogin = [](MapRuntime& target)
        {
            const auto login = BuildLanguageCodePacket(0x100, 1);
            const auto bytes = MakeStream({ *login });
            return RunControlThenClientStream(target, target.ProcessSessionBegin({ 0x100, true }), *bytes);
        };
        if (!failedQuery.empty())
        {
            dbInterface.db.onFailureOnce(std::string(failedQuery), 1);
            const MapRuntimeResult rejected = runLogin(runtime);
            CHECK_FALSE(rejected.Succeeded());
            CHECK(rejected.clientSends.empty());
            const CharacterLoadResult rolledBack = LoadCharacterCore(0x100);
            REQUIRE(rolledBack.Succeeded());
            CHECK(rolledBack.character->itemPackages[0].items.empty());
            CHECK(rolledBack.character->activeEquipment.entries.empty());
            CHECK(std::none_of(rolledBack.character->vars.begin(), rolledBack.character->vars.end(), [](const CharacterVar& var)
                               {
                                   return var.name == "StarterArcherArrows";
                               }));
        }
        SeededMapRuntime       retry(zones, lua);
        const MapRuntimeResult retried = runLogin(retry);
        INFO(retried.luaRuntimeStatus.message);
        INFO(static_cast<int>(retried.error));
        INFO(static_cast<int>(retried.characterRepositoryError));
        REQUIRE(retried.Succeeded());
        const CharacterLoadResult loaded = LoadCharacterCore(0x100);
        REQUIRE(loaded.Succeeded());
        REQUIRE(loaded.character->itemPackages[0].items.size() == 9);
        CHECK(std::any_of(loaded.character->vars.begin(), loaded.character->vars.end(), [](const CharacterVar& var)
                          {
                              return var.name == "StarterArcherArrows" && var.value == 1;
                          }));
        const auto& items = loaded.character->itemPackages[0].items;
        CHECK(items[5].itemId == 3920016);
        CHECK(items[5].quantity == 999);
        CHECK(items[5].serverItemId > 0);
        REQUIRE(loaded.character->activeEquipment.entries.size() == 9);
        const auto pack = std::find_if(loaded.character->activeEquipment.entries.begin(),
                                       loaded.character->activeEquipment.entries.end(),
                                       [](const CharacterEquipmentEntry& entry)
                                       {
                                           return entry.equipSlot == 5;
                                       });
        REQUIRE(pack != loaded.character->activeEquipment.entries.end());
        CHECK(pack->serverItemId == items[5].serverItemId);
        const std::array<std::uint16_t, 9> expectedSlots = { 0, 10, 12, 14, 15, 5, 9, 11, 21 };
        for (std::size_t index = 0; index < items.size(); ++index)
        {
            if (index != 5)
            {
                CHECK(items[index].quantity == 1);
            }
            const auto equipped = std::find_if(loaded.character->activeEquipment.entries.begin(), loaded.character->activeEquipment.entries.end(), [slot = expectedSlots[index]](const CharacterEquipmentEntry& entry)
                                               {
                                                   return entry.equipSlot == slot;
                                               });
            REQUIRE(equipped != loaded.character->activeEquipment.entries.end());
            CHECK(equipped->serverItemId == items[index].serverItemId);
        }
        dbInterface.db.TrackServerItemIdForCleanup(0x100, items[5].serverItemId);
        REQUIRE(retry.Inventory().ItemPackageRemoveItemAtSlot(0x100, 0x100, 0, 5, 999).Succeeded());
        const CharacterLoadResult depleted = LoadCharacterCore(0x100);
        REQUIRE(depleted.Succeeded());
        REQUIRE(depleted.character->playTime == 0);
        CharacterEquipmentChange unequip;
        unequip.characterId = 0x100;
        unequip.classId     = static_cast<std::uint8_t>(bahamut::ClassId::Arc);
        unequip.equipSlot   = 10;
        unequip.appearance  = depleted.character->appearance;
        REQUIRE(bahamut::test::SaveEquipmentChangeInTransaction(unequip).Succeeded());
        SeededMapRuntime returning(zones, lua);
        REQUIRE(runLogin(returning).Succeeded());
        const auto& after = returning.Sessions().GetSession(0x100)->character->itemPackages[0].items;
        CHECK(after.size() == 8);
        CHECK(std::none_of(after.begin(), after.end(), [](const CharacterInventoryItem& item)
                           {
                               return item.itemId == 3920016;
                           }));
    }
}

static std::size_t CountInventoryItemsByItemId(
    const bahamut::map::CharacterCore& character,
    const std::uint32_t                itemId)
{
    std::size_t count = 0;
    for (const bahamut::map::CharacterItemPackage& package : character.itemPackages)
    {
        count += static_cast<std::size_t>(std::count_if(package.items.begin(), package.items.end(), [itemId](const bahamut::map::CharacterInventoryItem& item)
                                                        {
                                                            return item.itemId == itemId;
                                                        }));
    }
    return count;
}

static std::uint32_t TotalInventoryQuantityByItemId(
    const bahamut::map::CharacterCore& character,
    const std::uint32_t                itemId)
{
    std::uint32_t total = 0;
    for (const bahamut::map::CharacterItemPackage& package : character.itemPackages)
    {
        for (const bahamut::map::CharacterInventoryItem& item : package.items)
        {
            if (item.itemId == itemId)
            {
                total += item.quantity;
            }
        }
    }
    return total;
}

static std::uint64_t MaxInventoryServerItemId(const bahamut::map::CharacterCore& character)
{
    std::uint64_t maxId = 0;
    for (const bahamut::map::CharacterItemPackage& package : character.itemPackages)
    {
        for (const bahamut::map::CharacterInventoryItem& item : package.items)
        {
            maxId = std::max(maxId, item.serverItemId);
        }
    }
    return maxId;
}

static std::size_t CountSavedAddItemCalls(
    const bahamut::tests::harness::CharacterInterfaceDatabase& dbInterface,
    const std::uint32_t                                        itemId)
{
    const auto saved = SavedItemChangeCalls(dbInterface);
    return static_cast<std::size_t>(std::count_if(saved.begin(), saved.end(), [itemId](const SavedItemChangeCall& call)
                                                  {
                                                      return call.kind == bahamut::map::ItemChangeKind::AddItem && call.item.itemId == itemId;
                                                  }));
}

static bool HasStarterArrowMarker(const bahamut::map::CharacterCore& character)
{
    return std::any_of(character.vars.begin(), character.vars.end(), [](const bahamut::map::CharacterVar& var)
                       {
                           return var.name == "StarterArcherArrows" && var.value == 1;
                       });
}

TEST_CASE("Lost save reply in starter login reload holds until resync", "[map][starter][database][map-runtime-login]")
{
    using namespace bahamut::map;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(MakeInterruptedArcherCharacter());
    ZoneRegistry                                              zones = MakeZoneRegistry({ 184 });
    FakeMapLuaRuntime                                         lua;
    SeededMapRuntime                                          runtime(zones, lua);

    // The first starter item insert belongs to the loadout save; its COMMIT is
    // executed for real and only the acknowledgement is lost.
    std::size_t liveItemsAtCommit  = 0;
    std::size_t savedItemsAtCommit = 0;
    dbInterface.db.onNextRealQuery(std::string(kInsertCharacterInventoryItemSql), [&]
                                   {
                                       dbInterface.db.onNextCommit([&]
                                                                   {
                                                                       const MapSession* live = runtime.Sessions().GetSession(0x100);
                                                                       if (live != nullptr && live->character.has_value())
                                                                       {
                                                                           liveItemsAtCommit = live->character->itemPackages[0].items.size();
                                                                       }
                                                                       const CharacterLoadResult saved = LoadCharacterCore(0x100);
                                                                       BAHAMUT_REQUIRE((saved.Succeeded() && saved.character.has_value()), "real COMMIT callback must observe saved inventory");
                                                                       savedItemsAtCommit = saved.character->itemPackages[0].items.size();
                                                                   },
                                                                   true);
                                   });
    const MapRuntimeResult lost = runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true });
    BAHAMUT_REQUIRE((!lost.Succeeded() && lost.error == MapRuntimeError::CharacterSaveFailed), "a lost loadout save reply must refuse the login");
    CHECK(lost.clientSends.empty());
    BAHAMUT_REQUIRE((liveItemsAtCommit == 0U && savedItemsAtCommit == 8U), "real COMMIT must save the loadout while the live copy stays private");

    MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "the refused login must keep its session");
    const CharacterLoadResult saved = LoadCharacterCore(0x100);
    BAHAMUT_REQUIRE((saved.Succeeded() && saved.character.has_value()), "the saved rows must load");
    BAHAMUT_REQUIRE(saved.character->itemPackages[0].items.size() == 8U, "the saved rows must hold the loadout");
    BAHAMUT_REQUIRE(CountInventoryItemsByItemId(*saved.character, 3920016) == 1U, "the saved rows must hold the arrows once");
    BAHAMUT_REQUIRE(HasStarterArrowMarker(*saved.character), "the saved rows must hold the arrow marker");
    BAHAMUT_REQUIRE(session->character->itemPackages[0].items.empty(), "uncertainty must keep the old live inventory");
    BAHAMUT_REQUIRE(!HasStarterArrowMarker(*session->character), "a held session must not install a speculative arrow marker");
    BAHAMUT_REQUIRE(session->airshipInventoryStatus == AirshipInventoryStatus::CacheResyncRequired, "uncertainty must hold the projection");
    BAHAMUT_REQUIRE(session->character->nextGeneratedServerItemIdFloor > MaxInventoryServerItemId(*saved.character), "uncertainty must reserve the ids of the saved loadout");

    const std::size_t callsBeforeRefusal = dbInterface.db.calls().size();
    BAHAMUT_REQUIRE(!runtime.Inventory().ItemPackageAddItem(0x100, session->ActorId(), kCharacterItemPackageNormal, 6001, 1, 1).Succeeded(), "a held session must refuse inventory changes");
    BAHAMUT_REQUIRE(dbInterface.db.calls().size() == callsBeforeRefusal, "a held session must refuse before SQL");

    runtime.TickInventoryReload();
    session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "reload must keep the session");
    BAHAMUT_REQUIRE(session->airshipInventoryStatus == AirshipInventoryStatus::Current, "reload must release the hold");
    BAHAMUT_REQUIRE((session->character->itemPackages[0].items.size() == 8U && !session->character->activeEquipment.entries.empty()), "reload must apply the saved loadout");
    BAHAMUT_REQUIRE(HasStarterArrowMarker(*session->character), "reload must apply the saved arrow marker");

    // ApplySessionStarted is private and only a new SessionBegin reaches it;
    // that login reloads the saved rows instead of the held session.
    const std::size_t savesBeforeRetry = SavedItemChangeCalls(dbInterface.db).size();
    SeededMapRuntime  next(zones, lua);
    BAHAMUT_REQUIRE(next.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }).Succeeded(), "the next login must accept the saved loadout");
    const MapSession* relogged = next.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((relogged != nullptr && relogged->character.has_value()), "the next login must keep its session");
    BAHAMUT_REQUIRE(relogged->character->itemPackages[0].items.size() == 8U, "the next login must not add a second loadout");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(dbInterface.db).size() == savesBeforeRetry, "the next login must issue no inventory save");
    const CharacterLoadResult after = LoadCharacterCore(0x100);
    BAHAMUT_REQUIRE((after.Succeeded() && after.character.has_value() && after.character->itemPackages[0].items.size() == 8U), "the rows must still hold one loadout");
    BAHAMUT_REQUIRE(CountSavedAddItemCalls(dbInterface.db, 3920016) == 1U, "the arrows must be granted once");
}

TEST_CASE("Lost save reply in Lua starter loadout holds until resync", "[map][starter][lua][database][map-runtime-login]")
{
    using namespace bahamut::map;
    QueryItems query;
    const auto catalog = query.GetItems();
    REQUIRE(catalog.Succeeded());
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(MakeFreshLuaArcherCharacter());
    ZoneRegistry                                              zones = MakeZoneRegistry();
    bahamut::lua::LuaHost                                     host(std::filesystem::current_path() / "scripts");
    LuaHostMapRuntime                                         lua(host, std::vector<MapLuaStaticActorEntry>{}, std::vector<MapLuaStaticActorEntry>{}, catalog.entries);
    SeededMapRuntime                                          runtime(zones, lua);

    // The first starter item insert belongs to the Lua loadout save; its
    // COMMIT is executed for real and only the acknowledgement is lost.
    std::size_t liveItemsAtCommit  = 0;
    std::size_t savedItemsAtCommit = 0;
    dbInterface.db.onNextRealQuery(std::string(kInsertCharacterInventoryItemSql), [&]
                                   {
                                       dbInterface.db.onNextCommit([&]
                                                                   {
                                                                       const MapSession* live = runtime.Sessions().GetSession(0x100);
                                                                       if (live != nullptr && live->character.has_value())
                                                                       {
                                                                           liveItemsAtCommit = live->character->itemPackages[0].items.size();
                                                                       }
                                                                       const CharacterLoadResult saved = LoadCharacterCore(0x100);
                                                                       BAHAMUT_REQUIRE((saved.Succeeded() && saved.character.has_value()), "real COMMIT callback must observe saved inventory");
                                                                       savedItemsAtCommit = saved.character->itemPackages[0].items.size();
                                                                   },
                                                                   true);
                                   });
    const MapRuntimeResult lost = RunStarterLuaLogin(runtime);
    INFO(lost.luaRuntimeStatus.message);
    BAHAMUT_REQUIRE(!lost.Succeeded(), "a lost starter loadout save reply must refuse the action");
    CHECK(lost.error == MapRuntimeError::LuaRuntimeFailed);
    BAHAMUT_REQUIRE((liveItemsAtCommit == 0U && savedItemsAtCommit == 9U), "real COMMIT must save the loadout while the live copy stays private");

    MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "the refused action must keep its session");
    const CharacterLoadResult saved = LoadCharacterCore(0x100);
    BAHAMUT_REQUIRE((saved.Succeeded() && saved.character.has_value()), "the saved rows must load");
    BAHAMUT_REQUIRE(saved.character->itemPackages[0].items.size() == 9U, "the saved rows must hold the loadout");
    BAHAMUT_REQUIRE(CountInventoryItemsByItemId(*saved.character, 3920016) == 1U, "the saved rows must hold the arrows once");
    BAHAMUT_REQUIRE(HasStarterArrowMarker(*saved.character), "the saved rows must hold the arrow marker");
    BAHAMUT_REQUIRE((session->character->itemPackages[0].items.empty() && session->character->activeEquipment.entries.empty()), "uncertainty must keep the old live inventory");
    BAHAMUT_REQUIRE(!HasStarterArrowMarker(*session->character), "a held session must not install a speculative arrow marker");
    BAHAMUT_REQUIRE(session->airshipInventoryStatus == AirshipInventoryStatus::CacheResyncRequired, "uncertainty must hold the projection");
    BAHAMUT_REQUIRE(session->character->nextGeneratedServerItemIdFloor > MaxInventoryServerItemId(*saved.character), "uncertainty must reserve the ids of the saved loadout");

    const std::size_t callsBeforeRefusal = dbInterface.db.calls().size();
    BAHAMUT_REQUIRE(!runtime.Inventory().ItemPackageAddItem(0x100, session->ActorId(), kCharacterItemPackageNormal, 6001, 1, 1).Succeeded(), "a held session must refuse inventory changes");
    BAHAMUT_REQUIRE(dbInterface.db.calls().size() == callsBeforeRefusal, "a held session must refuse before SQL");

    // The real starter entry again, on the held session: Lua re-emits the grant.
    const std::size_t insertsBeforeRetry = dbInterface.db.callsMatching(kInsertCharacterInventoryItemSql).size();
    const std::size_t equipsBeforeRetry  = dbInterface.db.callsMatching(kEquipCharacterInventoryItemSql).size();
    const std::size_t savesBeforeRetry   = SavedItemChangeCalls(dbInterface.db).size();
    const auto        loginAgain         = BuildLanguageCodePacket(0x100, 1);
    REQUIRE(loginAgain.has_value());
    const MapRuntimeResult heldRetry = ProcessClientPacket(runtime, *loginAgain);
    INFO(heldRetry.luaRuntimeStatus.message);
    BAHAMUT_REQUIRE(!heldRetry.Succeeded(), "the starter action on a held session must be refused");
    CHECK(heldRetry.error == MapRuntimeError::LuaRuntimeFailed);
    BAHAMUT_REQUIRE((dbInterface.db.callsMatching(kInsertCharacterInventoryItemSql).size() == insertsBeforeRetry && dbInterface.db.callsMatching(kEquipCharacterInventoryItemSql).size() == equipsBeforeRetry && SavedItemChangeCalls(dbInterface.db).size() == savesBeforeRetry), "the refused starter action must issue no save");
    session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "the refused retry must keep the session");
    BAHAMUT_REQUIRE((session->airshipInventoryStatus == AirshipInventoryStatus::CacheResyncRequired && session->character->itemPackages[0].items.empty()), "the refused retry must keep the hold and old inventory");

    runtime.TickInventoryReload();
    session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "reload must keep the session");
    BAHAMUT_REQUIRE(session->airshipInventoryStatus == AirshipInventoryStatus::Current, "reload must release the hold");
    BAHAMUT_REQUIRE(session->character->itemPackages[0].items.size() == 9U, "reload must apply the saved loadout");
    BAHAMUT_REQUIRE(HasStarterArrowMarker(*session->character), "reload must apply the saved arrow marker");

    // Without the applied marker this retry would stop at the arrow guard.
    const MapRuntimeResult recoveredRetry = ProcessClientPacket(runtime, *loginAgain);
    INFO(recoveredRetry.luaRuntimeStatus.message);
    BAHAMUT_REQUIRE(recoveredRetry.Succeeded(), "the starter entry after reload must accept the saved loadout");
    BAHAMUT_REQUIRE((dbInterface.db.callsMatching(kInsertCharacterInventoryItemSql).size() == insertsBeforeRetry && dbInterface.db.callsMatching(kEquipCharacterInventoryItemSql).size() == equipsBeforeRetry && SavedItemChangeCalls(dbInterface.db).size() == savesBeforeRetry), "the starter entry after reload must grant nothing");

    SeededMapRuntime       retry(zones, lua);
    const MapRuntimeResult retried = RunStarterLuaLogin(retry);
    INFO(retried.luaRuntimeStatus.message);
    BAHAMUT_REQUIRE(retried.Succeeded(), "the next login must accept the saved loadout");
    const CharacterLoadResult after = LoadCharacterCore(0x100);
    BAHAMUT_REQUIRE((after.Succeeded() && after.character.has_value() && after.character->itemPackages[0].items.size() == 9U), "the rows must still hold one loadout");
    BAHAMUT_REQUIRE(CountInventoryItemsByItemId(*after.character, 3920016) == 1U, "the rows must still hold the arrows once");
    BAHAMUT_REQUIRE(CountSavedAddItemCalls(dbInterface.db, 3920016) == 1U, "the arrows must be granted once");
}

TEST_CASE("Rolled back unknown save in Lua starter loadout regrants once", "[map][starter][lua][database][map-runtime-login]")
{
    using namespace bahamut::map;
    QueryItems query;
    const auto catalog = query.GetItems();
    REQUIRE(catalog.Succeeded());
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(MakeFreshLuaArcherCharacter());
    ZoneRegistry                                              zones = MakeZoneRegistry();
    bahamut::lua::LuaHost                                     host(std::filesystem::current_path() / "scripts");
    LuaHostMapRuntime                                         lua(host, std::vector<MapLuaStaticActorEntry>{}, std::vector<MapLuaStaticActorEntry>{}, catalog.entries);
    SeededMapRuntime                                          runtime(zones, lua);

    // The COMMIT reports an unknown outcome without reaching the server; the
    // transaction is then rolled back for real.
    dbInterface.db.onNextRealQuery(std::string(kInsertCharacterInventoryItemSql), [&]
                                   {
                                       dbInterface.db.onFailureOnce("COMMIT", 2013);
                                   });
    const MapRuntimeResult lost = RunStarterLuaLogin(runtime);
    INFO(lost.luaRuntimeStatus.message);
    BAHAMUT_REQUIRE(!lost.Succeeded(), "an unknown save outcome must refuse the action");

    MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "the refused action must keep its session");
    const CharacterLoadResult saved = LoadCharacterCore(0x100);
    BAHAMUT_REQUIRE((saved.Succeeded() && saved.character.has_value()), "the saved rows must load");
    BAHAMUT_REQUIRE((saved.character->itemPackages[0].items.empty() && !HasStarterArrowMarker(*saved.character)), "the rolled back rows must hold no loadout and no marker");
    BAHAMUT_REQUIRE((session->character->itemPackages[0].items.empty() && !HasStarterArrowMarker(*session->character)), "uncertainty must keep the old live inventory and marker");
    BAHAMUT_REQUIRE(session->airshipInventoryStatus == AirshipInventoryStatus::CacheResyncRequired, "uncertainty must hold the projection");

    runtime.TickInventoryReload();
    session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "reload must keep the session");
    BAHAMUT_REQUIRE(session->airshipInventoryStatus == AirshipInventoryStatus::Current, "reload must release the hold");
    BAHAMUT_REQUIRE((session->character->itemPackages[0].items.empty() && !HasStarterArrowMarker(*session->character)), "reload must apply the empty saved rows and marker");

    // The real starter entry again, on the recovered session: it grants once.
    const auto loginAgain = BuildLanguageCodePacket(0x100, 1);
    REQUIRE(loginAgain.has_value());
    const MapRuntimeResult regranted = ProcessClientPacket(runtime, *loginAgain);
    INFO(regranted.luaRuntimeStatus.message);
    BAHAMUT_REQUIRE(regranted.Succeeded(), "the starter entry after a rolled back save must grant the loadout");
    session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "the regrant must keep the session");
    BAHAMUT_REQUIRE((session->character->itemPackages[0].items.size() == 9U && HasStarterArrowMarker(*session->character)), "the regrant must install the live loadout and marker");
    const CharacterLoadResult after = LoadCharacterCore(0x100);
    BAHAMUT_REQUIRE((after.Succeeded() && after.character.has_value() && after.character->itemPackages[0].items.size() == 9U), "the rows must hold one loadout");
    BAHAMUT_REQUIRE(CountInventoryItemsByItemId(*after.character, 3920016) == 1U, "the rows must hold the arrows once");
    BAHAMUT_REQUIRE(TotalInventoryQuantityByItemId(*after.character, 3920016) == 999U, "the regranted arrows must equal the loadout quantity");
    BAHAMUT_REQUIRE(HasStarterArrowMarker(*after.character), "the rows must hold the arrow marker");

    const std::size_t      savesAfterRegrant = SavedItemChangeCalls(dbInterface.db).size();
    SeededMapRuntime       next(zones, lua);
    const MapRuntimeResult relogged = RunStarterLuaLogin(next);
    INFO(relogged.luaRuntimeStatus.message);
    BAHAMUT_REQUIRE(relogged.Succeeded(), "the next login must accept the regranted loadout");
    const CharacterLoadResult settled = LoadCharacterCore(0x100);
    BAHAMUT_REQUIRE((settled.Succeeded() && settled.character.has_value() && settled.character->itemPackages[0].items.size() == 9U), "the next login must not add a second loadout");
    BAHAMUT_REQUIRE((CountInventoryItemsByItemId(*settled.character, 3920016) == 1U && TotalInventoryQuantityByItemId(*settled.character, 3920016) == 999U), "the next login must keep the arrow stack and quantity");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(dbInterface.db).size() == savesAfterRegrant, "the next login must issue no inventory save");
}

TEST_CASE("Zero playtime gladiator relogin preserves saved unequip", "[map][starter][lua][map-runtime-login]")
{
    using namespace bahamut::map;
    QueryItems query;
    const auto catalog = query.GetItems();
    REQUIRE(catalog.Succeeded());
    CharacterCore character             = MakeCharacter();
    character.initialTown               = 0;
    character.tribe                     = 1;
    character.guardian                  = 1;
    character.playTime                  = 0;
    character.parameters.mainSkill      = bahamut::ClassId::Gla;
    character.parameters.mainSkillLevel = 1;
    character.currentJob                = bahamut::kNoClassId;
    character.activeEquipment.entries.clear();
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
    ZoneRegistry                                              zones = MakeZoneRegistry();
    bahamut::lua::LuaHost                                     host(std::filesystem::current_path() / "scripts");
    LuaHostMapRuntime                                         lua(host, std::vector<MapLuaStaticActorEntry>{}, std::vector<MapLuaStaticActorEntry>{}, catalog.entries);
    const auto                                                runLogin = [](MapRuntime& target)
    {
        const auto login = BuildLanguageCodePacket(0x100, 1);
        const auto bytes = MakeStream({ *login });
        return RunControlThenClientStream(target, target.ProcessSessionBegin({ 0x100, true }), *bytes);
    };
    SeededMapRuntime first(zones, lua);
    REQUIRE(runLogin(first).Succeeded());
    const CharacterLoadResult saved = LoadCharacterCore(0x100);
    REQUIRE(saved.Succeeded());
    REQUIRE(saved.character->playTime == 0);
    REQUIRE(saved.character->itemPackages[0].items.size() == 8);
    CharacterEquipmentChange unequip;
    unequip.characterId = 0x100;
    unequip.classId     = 3;
    unequip.equipSlot   = 15;
    unequip.appearance  = saved.character->appearance;
    REQUIRE(bahamut::test::SaveEquipmentChangeInTransaction(unequip).Succeeded());
    SeededMapRuntime restarted(zones, lua);
    REQUIRE(runLogin(restarted).Succeeded());
    const CharacterLoadResult after = LoadCharacterCore(0x100);
    REQUIRE(after.Succeeded());
    CHECK(after.character->itemPackages[0].items.size() == 8);
    CHECK(after.character->activeEquipment.entries.size() == 7);
    CHECK(std::none_of(after.character->activeEquipment.entries.begin(), after.character->activeEquipment.entries.end(), [](const CharacterEquipmentEntry& entry)
                       {
                           return entry.equipSlot == 15;
                       }));
    for (std::size_t index = 0; index < 8; ++index)
    {
        CHECK(after.character->itemPackages[0].items[index].serverItemId == saved.character->itemPackages[0].items[index].serverItemId);
    }
}

namespace
{

// Gear sets for the eleven crafting and gathering creation classes. Each retail
// value is the matching boot_skillequip.csv cell (row 100 + class id) in the
// 1.23b client data, so the published appearance is checked against retail
// rather than against the gear set's own item rows.
struct CraftGatherGearPiece
{
    std::uint16_t                         equipSlot;
    std::uint32_t                         itemId;
    bahamut::map::CharacterAppearanceSlot appearanceSlot;
    std::uint32_t                         retailAppearance;
};

struct CraftGatherGearSet
{
    std::uint8_t                      classId;
    std::vector<CraftGatherGearPiece> pieces;
};

const std::vector<CraftGatherGearSet>& CraftGatherGearSets()
{
    using bahamut::map::CharacterAppearanceSlot;
    static const std::vector<CraftGatherGearSet> gearSets = {
        { 29, {
                  { 0, 6010001, CharacterAppearanceSlot::MainHand, 705692672U },
                  { 12, 8050621, CharacterAppearanceSlot::LegsGear, 10016U },
                  { 13, 8070511, CharacterAppearanceSlot::HandsGear, 10656U },
                  { 14, 8080709, CharacterAppearanceSlot::FeetGear, 9632U },
                  { 15, 8090007, CharacterAppearanceSlot::WaistGear, 2048U },
              } },
        { 30, {
                  { 0, 6020001, CharacterAppearanceSlot::MainHand, 721421372U },
                  { 12, 8050031, CharacterAppearanceSlot::LegsGear, 2241U },
                  { 13, 8070019, CharacterAppearanceSlot::HandsGear, 2336U },
                  { 14, 8080016, CharacterAppearanceSlot::FeetGear, 2304U },
                  { 15, 8090007, CharacterAppearanceSlot::WaistGear, 2048U },
              } },
        { 31, {
                  { 0, 6030001, CharacterAppearanceSlot::MainHand, 737149962U },
                  { 10, 8031215, CharacterAppearanceSlot::BodyGear, 32992U },
                  { 12, 8050030, CharacterAppearanceSlot::LegsGear, 2240U },
                  { 14, 8080017, CharacterAppearanceSlot::FeetGear, 2272U },
                  { 15, 8090007, CharacterAppearanceSlot::WaistGear, 2048U },
              } },
        { 32, {
                  { 0, 6040001, CharacterAppearanceSlot::MainHand, 752878592U },
                  { 10, 8030032, CharacterAppearanceSlot::BodyGear, 2368U },
                  { 12, 8050150, CharacterAppearanceSlot::LegsGear, 3424U },
                  { 14, 8080501, CharacterAppearanceSlot::FeetGear, 10656U },
                  { 15, 8090007, CharacterAppearanceSlot::WaistGear, 2048U },
              } },
        { 33, {
                  { 0, 6050003, CharacterAppearanceSlot::MainHand, 768607252U },
                  { 8, 8010545, CharacterAppearanceSlot::HeadGear, 4448U },
                  { 10, 8030446, CharacterAppearanceSlot::BodyGear, 4449U },
                  { 14, 8080816, CharacterAppearanceSlot::FeetGear, 21888U },
                  { 15, 8090007, CharacterAppearanceSlot::WaistGear, 2048U },
              } },
        { 34, {
                  { 0, 6060006, CharacterAppearanceSlot::MainHand, 784335922U },
                  { 10, 8030547, CharacterAppearanceSlot::BodyGear, 5505U },
                  { 12, 8050347, CharacterAppearanceSlot::LegsGear, 5473U },
                  { 14, 8080347, CharacterAppearanceSlot::FeetGear, 5505U },
                  { 15, 8090007, CharacterAppearanceSlot::WaistGear, 2048U },
              } },
        { 35, {
                  { 0, 6070001, CharacterAppearanceSlot::MainHand, 800064522U },
                  { 8, 8010838, CharacterAppearanceSlot::HeadGear, 20509U },
                  { 10, 8030546, CharacterAppearanceSlot::BodyGear, 5504U },
                  { 12, 8050031, CharacterAppearanceSlot::LegsGear, 2241U },
                  { 15, 8090007, CharacterAppearanceSlot::WaistGear, 2048U },
              } },
        { 36, {
                  { 0, 6080001, CharacterAppearanceSlot::MainHand, 815793192U },
                  { 8, 8010646, CharacterAppearanceSlot::HeadGear, 5632U },
                  { 10, 8031415, CharacterAppearanceSlot::BodyGear, 34848U },
                  { 14, 8080602, CharacterAppearanceSlot::FeetGear, 25825U },
                  { 15, 8090007, CharacterAppearanceSlot::WaistGear, 2048U },
              } },
        { 39, {
                  { 0, 7010005, CharacterAppearanceSlot::MainHand, 862979092U },
                  { 12, 8050032, CharacterAppearanceSlot::LegsGear, 2242U },
                  { 13, 8070401, CharacterAppearanceSlot::HandsGear, 6464U },
                  { 14, 8080426, CharacterAppearanceSlot::FeetGear, 6528U },
                  { 15, 8090907, CharacterAppearanceSlot::WaistGear, 14336U },
              } },
        { 40, {
                  { 0, 7020002, CharacterAppearanceSlot::MainHand, 878707732U },
                  { 8, 8012009, CharacterAppearanceSlot::HeadGear, 6304U },
                  { 10, 8031020, CharacterAppearanceSlot::BodyGear, 6624U },
                  { 12, 8050450, CharacterAppearanceSlot::LegsGear, 6560U },
                  { 15, 8090907, CharacterAppearanceSlot::WaistGear, 14336U },
              } },
        { 41, {
                  { 0, 7030002, CharacterAppearanceSlot::MainHand, 894436372U },
                  { 8, 8012010, CharacterAppearanceSlot::HeadGear, 6400U },
                  { 12, 8050622, CharacterAppearanceSlot::LegsGear, 9984U },
                  { 14, 8080425, CharacterAppearanceSlot::FeetGear, 6529U },
                  { 15, 8090907, CharacterAppearanceSlot::WaistGear, 14336U },
              } },
    };
    return gearSets;
}

} // namespace

TEST_CASE("Crafting and gathering first logins persist class gear set once", "[map][starter][lua][map-runtime-login]")
{
    using namespace bahamut::map;
    constexpr std::uint32_t kPlayerId = 0x100;
    QueryItems              query;
    const auto              catalog = query.GetItems();
    REQUIRE(catalog.Succeeded());
    for (const CraftGatherGearSet& gearSet : CraftGatherGearSets())
    {
        INFO("class " << static_cast<int>(gearSet.classId));
        CharacterCore character             = MakeCharacter();
        character.initialTown               = 0;
        character.tribe                     = 1;
        character.guardian                  = 1;
        character.playTime                  = 0;
        character.parameters.mainSkill      = bahamut::ClassIdFromValue(gearSet.classId);
        character.parameters.mainSkillLevel = 1;
        REQUIRE(character.classLevels.SetLevelForClassId(bahamut::ClassIdFromValue(gearSet.classId), 1));
        character.currentJob = bahamut::kNoClassId;
        character.activeEquipment.entries.clear();
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
        ZoneRegistry                                              zones = MakeZoneRegistry();
        bahamut::lua::LuaHost                                     host(std::filesystem::current_path() / "scripts");
        LuaHostMapRuntime                                         lua(host, std::vector<MapLuaStaticActorEntry>{}, std::vector<MapLuaStaticActorEntry>{}, catalog.entries);
        const auto                                                runLogin = [](MapRuntime& target)
        {
            const auto login = BuildLanguageCodePacket(kPlayerId, 1);
            const auto bytes = MakeStream({ *login });
            return RunControlThenClientStream(target, target.ProcessSessionBegin({ kPlayerId, true }), *bytes);
        };

        SeededMapRuntime       first(zones, lua);
        const MapRuntimeResult firstLogin = runLogin(first);
        INFO(firstLogin.luaRuntimeStatus.message);
        REQUIRE(firstLogin.Succeeded());

        // The gear set must already be in the appearance sent with the first zone-in.
        for (const CraftGatherGearPiece& piece : gearSet.pieces)
        {
            const std::optional<std::uint32_t> published = FindSetActorAppearanceSlotFromSource(
                firstLogin.zoneInClientSends,
                kPlayerId,
                static_cast<std::size_t>(piece.appearanceSlot));
            INFO("item " << piece.itemId);
            REQUIRE(published.has_value());
            CHECK(*published == piece.retailAppearance);
        }

        const CharacterLoadResult loaded = LoadCharacterCore(kPlayerId);
        REQUIRE(loaded.Succeeded());
        CHECK(loaded.character->playTime == 0);
        const auto& items = loaded.character->itemPackages[0].items;
        // Class gear set, then the two racial garments and the guardian ring.
        REQUIRE(items.size() == gearSet.pieces.size() + 3);
        REQUIRE(loaded.character->activeEquipment.entries.size() == gearSet.pieces.size() + 3);
        CHECK(loaded.character->activeEquipment.classId == bahamut::ClassIdFromValue(gearSet.classId));
        // The main tool leads the gear set and sits in the main hand.
        REQUIRE_FALSE(gearSet.pieces.empty());
        CHECK(gearSet.pieces.front().equipSlot == 0);
        for (std::size_t index = 0; index < gearSet.pieces.size(); ++index)
        {
            const CraftGatherGearPiece& piece = gearSet.pieces[index];
            INFO("item " << piece.itemId);
            CHECK(items[index].itemId == piece.itemId);
            CHECK(items[index].quantity == 1);
            CHECK(items[index].serverItemId > 0);
            const auto equipped = std::find_if(loaded.character->activeEquipment.entries.begin(), loaded.character->activeEquipment.entries.end(), [&piece](const CharacterEquipmentEntry& entry)
                                               {
                                                   return entry.equipSlot == piece.equipSlot;
                                               });
            REQUIRE(equipped != loaded.character->activeEquipment.entries.end());
            CHECK(equipped->itemId == piece.itemId);
            CHECK(equipped->serverItemId == items[index].serverItemId);
            CHECK(loaded.character->appearance.appearanceIds[static_cast<std::size_t>(piece.appearanceSlot)] == piece.retailAppearance);
        }

        // A relog with zero playtime must not add a second gear set or re-equip.
        SeededMapRuntime relog(zones, lua);
        REQUIRE(runLogin(relog).Succeeded());
        const CharacterLoadResult again = LoadCharacterCore(kPlayerId);
        REQUIRE(again.Succeeded());
        REQUIRE(again.character->itemPackages[0].items.size() == items.size());
        CHECK(again.character->activeEquipment.entries.size() == loaded.character->activeEquipment.entries.size());
        for (std::size_t index = 0; index < items.size(); ++index)
        {
            CHECK(again.character->itemPackages[0].items[index].serverItemId == items[index].serverItemId);
        }
    }
}

TEST_CASE("Interrupted crafting and gathering starter login repairs class gear set", "[map][starter][map-runtime-login]")
{
    using namespace bahamut::map;
    for (const CraftGatherGearSet& gearSet : CraftGatherGearSets())
    {
        INFO("class " << static_cast<int>(gearSet.classId));
        CharacterCore character             = MakeCharacter(184);
        character.initialTown               = 3;
        character.tribe                     = 1;
        character.playTime                  = 1;
        character.parameters.mainSkill      = bahamut::ClassIdFromValue(gearSet.classId);
        character.parameters.mainSkillLevel = 1;
        character.currentJob                = bahamut::kNoClassId;
        character.activeEquipment.entries.clear();
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
        ZoneRegistry                                              zones = MakeZoneRegistry({ 184 });
        FakeMapLuaRuntime                                         lua;
        SeededMapRuntime                                          runtime(zones, lua);
        REQUIRE(runtime.ProcessSessionBegin({ 0x100, true }).Succeeded());

        const MapSession* session = runtime.Sessions().GetSession(0x100);
        REQUIRE((session != nullptr && session->character.has_value()));
        const auto& items = session->character->itemPackages[0].items;
        REQUIRE(items.size() == gearSet.pieces.size() + 2);
        REQUIRE(session->character->activeEquipment.entries.size() == gearSet.pieces.size() + 2);
        for (std::size_t index = 0; index < gearSet.pieces.size(); ++index)
        {
            const CraftGatherGearPiece& piece = gearSet.pieces[index];
            INFO("item " << piece.itemId);
            CHECK(items[index].itemId == piece.itemId);
            const auto equipped = std::find_if(session->character->activeEquipment.entries.begin(), session->character->activeEquipment.entries.end(), [&piece](const CharacterEquipmentEntry& entry)
                                               {
                                                   return entry.equipSlot == piece.equipSlot;
                                               });
            REQUIRE(equipped != session->character->activeEquipment.entries.end());
            CHECK(equipped->itemId == piece.itemId);
            CHECK(equipped->serverItemId == items[index].serverItemId);
        }

        const CharacterLoadResult loaded = LoadCharacterCore(0x100);
        REQUIRE(loaded.Succeeded());
        REQUIRE(loaded.character->itemPackages[0].items.size() == gearSet.pieces.size() + 2);

        SeededMapRuntime repeated(zones, lua);
        REQUIRE(repeated.ProcessSessionBegin({ 0x100, true }).Succeeded());
        const MapSession* repeatedSession = repeated.Sessions().GetSession(0x100);
        REQUIRE((repeatedSession != nullptr && repeatedSession->character.has_value()));
        REQUIRE(repeatedSession->character->itemPackages[0].items.size() == gearSet.pieces.size() + 2);
        for (std::size_t index = 0; index < gearSet.pieces.size() + 2; ++index)
        {
            CHECK(repeatedSession->character->itemPackages[0].items[index].serverItemId == loaded.character->itemPackages[0].items[index].serverItemId);
        }
    }
}
