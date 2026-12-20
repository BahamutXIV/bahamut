#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "actor/quest_state.h"
#include "actor/script/script_actor_lookup.h"
#include "actor/system_actor_spawn.h"
#include "harness/require.h"

namespace
{

bahamut::map::ZoneDefinition MakeZone(std::uint32_t zoneId, std::string zoneName)
{
    bahamut::map::ZoneDefinition zone;
    zone.id        = zoneId;
    zone.zoneName  = std::move(zoneName);
    zone.regionId  = 1;
    zone.classPath = "/Area/Zone/ZoneMaster";
    return zone;
}

bahamut::map::ZoneRegistry MakeZoneRegistry()
{
    const std::vector<bahamut::map::ZoneDefinition> zones = {
        MakeZone(155, "fst0Town01"),
        MakeZone(206, "fst0Town01a"),
        MakeZone(193, "ocn0Battle02")
    };
    bahamut::map::ZoneRegistryBuildResult result =
        bahamut::map::BuildZoneRegistry(zones);
    return std::move(*result.registry);
}

bahamut::map::ScriptActorSpawn MakeSpawn(
    std::uint32_t spawnId,
    std::uint32_t zoneId,
    std::string   uniqueId,
    std::string   privateAreaName = {})
{
    bahamut::map::ScriptActorSpawn spawn;
    spawn.spawnId          = spawnId;
    spawn.actorClassId     = 1000458;
    spawn.uniqueId         = std::move(uniqueId);
    spawn.zoneId           = zoneId;
    spawn.privateAreaName  = std::move(privateAreaName);
    spawn.privateAreaLevel = spawn.privateAreaName.empty() ? 0 : 2;
    spawn.position         = { 1.000, 2.000, 3.000, 4.000 };
    spawn.actorState       = 0;
    spawn.animationId      = 1003;
    spawn.classPath        = "/Chara/Npc/Populace/PopulaceStandard";
    spawn.className        = bahamut::map::BuildScriptActorClassName(spawn.classPath);
    return spawn;
}

TEST_CASE("Script actor lookup indexes known NPC unique ids", "[map][script-actor-lookup]")
{
    bahamut::map::ZoneRegistry                        zoneRegistry = MakeZoneRegistry();
    const std::vector<bahamut::map::ScriptActorSpawn> spawns       = {
        MakeSpawn(576, 155, "Vkorolon"),
        MakeSpawn(599, 155, "Pfarahr"),
        MakeSpawn(874, 206, "Kinnison"),
        MakeSpawn(554, 206, "Mestonnaux"),
        MakeSpawn(562, 206, "Sybell"),
        MakeSpawn(683, 206, "Khuma_Moshroca"),
        MakeSpawn(679, 206, "Lefwyne"),
        MakeSpawn(965, 206, "Nellaure"),
        MakeSpawn(529, 193, "Exit_Door"),
        MakeSpawn(870, 155, "Vkorolon", "PrivateAreaMasterPast")
    };

    bahamut::map::ScriptActorLookupBuildResult result =
        bahamut::map::BuildScriptActorLookup(spawns, zoneRegistry);

    BAHAMUT_REQUIRE(result.Succeeded(), "script actor lookup should build");
    BAHAMUT_REQUIRE(result.lookup.ActorCount() == 10, "script actor lookup should include public and private-area spawns");

    const bahamut::map::ScriptActorLookupEntry* Vkorolon =
        result.lookup.FindByUniqueId("Vkorolon");
    const bahamut::map::ScriptActorLookupEntry* Pfarahr =
        result.lookup.FindByUniqueId("Pfarahr");
    const bahamut::map::ScriptActorLookupEntry* privateActor =
        result.lookup.FindByActorId(bahamut::map::MakeNpcActorId(155, 4));

    BAHAMUT_REQUIRE(Vkorolon != nullptr, "script actor lookup should find Vkorolon");
    BAHAMUT_REQUIRE((Vkorolon != nullptr && Vkorolon->actorNumber == 2), "script actor lookup should preserve zone-local actor number");
    BAHAMUT_REQUIRE((Vkorolon != nullptr && Vkorolon->actorId == bahamut::map::MakeNpcActorId(155, 2)), "script actor lookup should build npc actor id");
    BAHAMUT_REQUIRE(Pfarahr != nullptr, "script actor lookup should find Pfarahr");
    BAHAMUT_REQUIRE((Pfarahr != nullptr && Pfarahr->actorNumber == 3), "script actor lookup should increment actor number per zone");
    BAHAMUT_REQUIRE(result.lookup.FindByUniqueId("missing_actor") == nullptr, "script actor lookup should return nil-equivalent for missing unique id");
    BAHAMUT_REQUIRE(result.lookup.FindByUniqueId("vkorolon") == nullptr, "script actor lookup should be case-sensitive on unique id");
    BAHAMUT_REQUIRE((privateActor != nullptr && privateActor->spawn.privateAreaName == "PrivateAreaMasterPast"), "script actor lookup should retain a private-area actor that shares a public unique id");
    BAHAMUT_REQUIRE((privateActor != nullptr && privateActor->actorNumber == 4), "private-area actors should follow the public zone roster");
    BAHAMUT_REQUIRE((Vkorolon != nullptr && Vkorolon->spawn.privateAreaName.empty()), "unscoped unique-id lookup should retain the public actor binding");
}

TEST_CASE("Script actor lookup keeps empty aliases and skips nonlocal zones", "[map][script-actor-lookup]")
{
    bahamut::map::ZoneRegistry                        zoneRegistry = MakeZoneRegistry();
    const std::vector<bahamut::map::ScriptActorSpawn> spawns       = {
        MakeSpawn(1, 999, "Nonlocal"),
        MakeSpawn(2, 155, ""),
        MakeSpawn(3, 155, "After_Empty")
    };

    bahamut::map::ScriptActorLookupBuildResult result =
        bahamut::map::BuildScriptActorLookup(spawns, zoneRegistry);

    const bahamut::map::ScriptActorLookupEntry* generated =
        result.lookup.FindByUniqueId("evt_source_id_2");
    const bahamut::map::ScriptActorLookupEntry* afterEmpty =
        result.lookup.FindByUniqueId("After_Empty");

    BAHAMUT_REQUIRE(result.Succeeded(), "script actor lookup with source aliases should build");
    BAHAMUT_REQUIRE(result.lookup.ActorCount() == 2, "script actor lookup should keep the blank-alias row and skip the unregistered zone");
    BAHAMUT_REQUIRE((generated != nullptr && generated->spawn.spawnId == 2), "a blank source alias should receive a deterministic spawn-id alias");
    BAHAMUT_REQUIRE((generated != nullptr && generated->actorNumber == 2), "the blank-alias actor should take the first zone actor number");
    BAHAMUT_REQUIRE((afterEmpty != nullptr && afterEmpty->actorNumber == 3), "the next source actor should follow the retained blank-alias row");
}

TEST_CASE("Script actor lookup keeps duplicate rows with fallback aliases", "[map][script-actor-lookup]")
{
    bahamut::map::ZoneRegistry                        zoneRegistry = MakeZoneRegistry();
    const std::vector<bahamut::map::ScriptActorSpawn> spawns       = {
        MakeSpawn(1, 155, "Alpha"),
        MakeSpawn(2, 155, "Alpha"),
        MakeSpawn(3, 155, "Bravo")
    };

    bahamut::map::ScriptActorLookupBuildResult result =
        bahamut::map::BuildScriptActorLookup(spawns, zoneRegistry);

    const bahamut::map::ScriptActorLookupEntry* alpha =
        result.lookup.FindByUniqueId("Alpha");
    const bahamut::map::ScriptActorLookupEntry* duplicate =
        result.lookup.FindByUniqueId("evt_source_id_2");
    const bahamut::map::ScriptActorLookupEntry* bravo =
        result.lookup.FindByUniqueId("Bravo");

    BAHAMUT_REQUIRE(result.Succeeded(), "script actor lookup with a duplicate row should build");
    BAHAMUT_REQUIRE(result.lookup.ActorCount() == 3, "same-scope duplicate source rows should remain separate actors");
    BAHAMUT_REQUIRE((alpha != nullptr && alpha->actorNumber == 2), "the first Alpha should keep its authored alias and take actor number 2");
    BAHAMUT_REQUIRE((duplicate != nullptr && duplicate->spawn.spawnId == 2 && duplicate->actorNumber == 3), "the later Alpha should receive its deterministic fallback and take actor number 3");
    BAHAMUT_REQUIRE((bravo != nullptr && bravo->actorNumber == 4), "Bravo should follow both retained Alpha source rows");
}

TEST_CASE("Script actor lookup private rows cannot renumber public actors", "[map][script-actor-lookup]")
{
    bahamut::map::ZoneRegistry                        zoneRegistry = MakeZoneRegistry();
    const std::vector<bahamut::map::ScriptActorSpawn> spawns       = {
        MakeSpawn(1, 155, "Alpha"),
        MakeSpawn(2, 155, "Private_Alpha", "PrivateAreaMasterPast"),
        MakeSpawn(3, 155, "Bravo")
    };

    bahamut::map::ScriptActorLookupBuildResult result =
        bahamut::map::BuildScriptActorLookup(spawns, zoneRegistry);

    const bahamut::map::ScriptActorLookupEntry* alpha =
        result.lookup.FindByUniqueId("Alpha");
    const bahamut::map::ScriptActorLookupEntry* bravo =
        result.lookup.FindByUniqueId("Bravo");
    const bahamut::map::ScriptActorLookupEntry* privateAlpha =
        result.lookup.FindByUniqueId("Private_Alpha");

    BAHAMUT_REQUIRE(result.Succeeded(), "interleaved private-area lookup should build");
    BAHAMUT_REQUIRE((alpha != nullptr && alpha->actorNumber == 2), "the first public actor should keep actor number 2");
    BAHAMUT_REQUIRE((bravo != nullptr && bravo->actorNumber == 3), "an interleaved private-area row should not renumber later public actors");
    BAHAMUT_REQUIRE((privateAlpha != nullptr && privateAlpha->actorNumber == 4), "the private-area actor should follow the complete public roster");
}

TEST_CASE("Script actor lookup scopes unique ids by zone and private area", "[map][script-actor-lookup]")
{
    bahamut::map::ZoneRegistry                  zoneRegistry = MakeZoneRegistry();
    std::vector<bahamut::map::ScriptActorSpawn> spawns       = {
        MakeSpawn(1, 155, "SharedNpc"),
        MakeSpawn(2, 206, "SharedNpc"),
        MakeSpawn(3, 155, "SharedNpc", "PrivateAreaMasterPast"),
        MakeSpawn(4, 155, "SharedNpc", "PrivateAreaMasterPast"),
        MakeSpawn(5, 155, "SharedNpc", "PrivateAreaMasterFuture"),
        MakeSpawn(6, 206, "SharedNpc", "PrivateAreaMasterPast")
    };
    spawns[3].privateAreaLevel = spawns[2].privateAreaLevel;

    bahamut::map::ScriptActorLookupBuildResult result =
        bahamut::map::BuildScriptActorLookup(spawns, zoneRegistry);

    const bahamut::map::ScriptActorLookupEntry* unscoped =
        result.lookup.FindByUniqueId("SharedNpc");
    const bahamut::map::ScriptActorLookupEntry* otherZonePublic =
        result.lookup.FindByActorId(bahamut::map::MakeNpcActorId(206, 2));
    const bahamut::map::ScriptActorLookupEntry* firstPrivate =
        result.lookup.FindByActorId(bahamut::map::MakeNpcActorId(155, 3));
    const bahamut::map::ScriptActorLookupEntry* secondPrivate =
        result.lookup.FindByActorId(bahamut::map::MakeNpcActorId(155, 5));
    const bahamut::map::ScriptActorLookupEntry* otherZonePrivate =
        result.lookup.FindByActorId(bahamut::map::MakeNpcActorId(206, 3));

    const bahamut::map::ScriptActorLookupEntry* duplicatePrivate =
        result.lookup.FindByUniqueId("evt_source_id_4");

    BAHAMUT_REQUIRE(result.Succeeded(), "scoped private-area duplicates should build");
    BAHAMUT_REQUIRE(result.lookup.ActorCount() == 6, "same-scope duplicates should receive fallback aliases in addition to other scopes");
    BAHAMUT_REQUIRE((unscoped != nullptr && unscoped->spawn.privateAreaName.empty()), "unscoped lookup should prefer the public actor");
    BAHAMUT_REQUIRE((otherZonePublic != nullptr && otherZonePublic->spawn.zoneId == 206), "public actors should scope a shared unique id by zone");
    BAHAMUT_REQUIRE((firstPrivate != nullptr && firstPrivate->spawn.privateAreaName == "PrivateAreaMasterPast"), "the first private-area scope should receive its own actor");
    BAHAMUT_REQUIRE((secondPrivate != nullptr && secondPrivate->spawn.privateAreaName == "PrivateAreaMasterFuture"), "a second private-area scope should retain the shared unique id");
    BAHAMUT_REQUIRE((duplicatePrivate != nullptr && duplicatePrivate->spawn.spawnId == 4 && duplicatePrivate->spawn.privateAreaName == "PrivateAreaMasterPast"), "a same-level private duplicate should remain addressable by its fallback alias");
    BAHAMUT_REQUIRE(otherZonePrivate != nullptr, "a private-area actor in another zone should retain the shared unique id");
}

TEST_CASE("Source event aliases get stable unique runtime names", "[map][script-actor-lookup]")
{
    bahamut::map::ZoneRegistry                        zoneRegistry = MakeZoneRegistry();
    std::string                                       longAlias(41, 'x');
    const std::vector<bahamut::map::ScriptActorSpawn> spawns = {
        MakeSpawn(100, 155, ""),
        MakeSpawn(101, 155, "evt_source_id_100"),
        MakeSpawn(102, 155, "Shared"),
        MakeSpawn(103, 155, "Shared"),
        MakeSpawn(104, 155, longAlias),
        MakeSpawn(105, 1, "zone1_event")
    };

    bahamut::map::ScriptActorLookupBuildResult result =
        bahamut::map::BuildScriptActorLookup(spawns, zoneRegistry);
    const std::vector<bahamut::map::MapLuaStaticActorEntry> luaEntries =
        bahamut::map::BuildMapLuaScriptActorEntries(result.lookup);

    const bahamut::map::ScriptActorLookupEntry* blank =
        result.lookup.FindByUniqueId("evt_source_id_100_1");
    const bahamut::map::ScriptActorLookupEntry* reservedRaw =
        result.lookup.FindByUniqueId("evt_source_id_100");
    const bahamut::map::ScriptActorLookupEntry* firstShared =
        result.lookup.FindByUniqueId("Shared");
    const bahamut::map::ScriptActorLookupEntry* duplicateShared =
        result.lookup.FindByUniqueId("evt_source_id_103");
    const bahamut::map::ScriptActorLookupEntry* longName =
        result.lookup.FindByUniqueId(longAlias);

    BAHAMUT_REQUIRE(result.Succeeded(), "source alias fallbacks should build");
    BAHAMUT_REQUIRE(result.lookup.ActorCount() == 5, "the unregistered zone-1 row should remain out of the runtime roster");
    BAHAMUT_REQUIRE((blank != nullptr && blank->spawn.spawnId == 100), "a blank alias should avoid a colliding authored fallback-looking alias");
    BAHAMUT_REQUIRE((reservedRaw != nullptr && reservedRaw->spawn.spawnId == 101), "an authored alias should keep its identity when a fallback name would collide");
    BAHAMUT_REQUIRE((firstShared != nullptr && firstShared->spawn.spawnId == 102), "the first duplicate alias should remain raw");
    BAHAMUT_REQUIRE((duplicateShared != nullptr && duplicateShared->spawn.spawnId == 103), "a later duplicate should remain addressable by source id");
    BAHAMUT_REQUIRE((longName != nullptr && longName->spawn.uniqueId.size() == 41), "runtime lookup should preserve the longest source alias");
    BAHAMUT_REQUIRE((luaEntries.size() == 5 && luaEntries[0].actorName == "evt_source_id_100_1"), "Lua actor entries should use the resolved runtime alias");
}

TEST_CASE("Make NPC actor id masks the actor number field", "[map][script-actor-lookup]")
{
    const std::uint32_t overRange = bahamut::map::MakeNpcActorId(156, 0x80000U | 5U);
    const std::uint32_t inRange   = bahamut::map::MakeNpcActorId(156, 5U);
    const std::uint32_t zoneField = (overRange >> 19) & 0x1FFU;

    BAHAMUT_REQUIRE(overRange == inRange, "npc actor id should mask the actor number to 19 bits");
    BAHAMUT_REQUIRE(zoneField == 156U, "an over-range actor number should not bleed into the zone field");
}

TEST_CASE("Script actor lookup rejects actor number overflow", "[map][script-actor-lookup]")
{
    bahamut::map::ZoneRegistry                  zoneRegistry = MakeZoneRegistry();
    std::vector<bahamut::map::ScriptActorSpawn> spawns;
    spawns.reserve(3843);
    for (std::uint32_t index = 0; index < 3842; ++index)
    {
        spawns.push_back(MakeSpawn(index, 155, "npc_" + std::to_string(index)));
    }

    const auto lastUsable = bahamut::map::BuildScriptActorLookup(spawns, zoneRegistry);
    BAHAMUT_REQUIRE(lastUsable.Succeeded(), "the roster should fit through local actor number 3843");
    BAHAMUT_REQUIRE(lastUsable.lookup.Entries().back().actorNumber == 3843, "the reserved controller slot should leave the last NPC at the existing limit");
    spawns.push_back(MakeSpawn(3842, 155, "overflow"));
    bahamut::map::ScriptActorLookupBuildResult result =
        bahamut::map::BuildScriptActorLookup(spawns, zoneRegistry);

    BAHAMUT_REQUIRE(!result.Succeeded(), "script actor lookup should fail when a zone exceeds the name-token range");
    BAHAMUT_REQUIRE(result.error == bahamut::map::ScriptActorLookupError::ActorNumberOverflow, "script actor lookup should report actor-number overflow");
    BAHAMUT_REQUIRE(result.uniqueId == "overflow", "the first unusable slot should report its source alias");
}

TEST_CASE("Map Lua script actor entries build from the script actor lookup", "[map][script-actor-lookup]")
{
    bahamut::map::ZoneRegistry                        zoneRegistry = MakeZoneRegistry();
    const std::vector<bahamut::map::ScriptActorSpawn> spawns       = {
        MakeSpawn(599, 155, "Pfarahr"),
        MakeSpawn(870, 155, "Private_Pfarahr", "PrivateAreaMasterPast")
    };

    bahamut::map::ScriptActorLookupBuildResult result =
        bahamut::map::BuildScriptActorLookup(spawns, zoneRegistry);
    std::vector<bahamut::map::MapLuaStaticActorEntry> luaEntries =
        bahamut::map::BuildMapLuaScriptActorEntries(result.lookup);

    BAHAMUT_REQUIRE(result.Succeeded(), "script actor lookup for Lua entries should build");
    BAHAMUT_REQUIRE(luaEntries.size() == 2, "script actor lookup should expose public and private Lua actor entries");
    BAHAMUT_REQUIRE(luaEntries[0].actorName == "Pfarahr", "script actor Lua entry should use unique id");
    BAHAMUT_REQUIRE(luaEntries[0].actorId == bahamut::map::MakeNpcActorId(155, 2), "script actor Lua entry should use npc actor id");
    BAHAMUT_REQUIRE(luaEntries[0].actorClassId == 1000458, "script actor Lua entry should preserve actor class id");
    BAHAMUT_REQUIRE(luaEntries[0].classPath == "/chara/npc/populace/PopulaceStandard", "script actor Lua entry should use client class path");
    BAHAMUT_REQUIRE(luaEntries[0].className == "PopulaceStandard", "script actor Lua entry should preserve class name");
    BAHAMUT_REQUIRE((luaEntries[0].privateAreaName.empty() && luaEntries[0].privateAreaLevel == 0), "public Lua actor entry should retain public scope");
    BAHAMUT_REQUIRE((luaEntries[1].privateAreaName == "PrivateAreaMasterPast" && luaEntries[1].privateAreaLevel == 2), "private Lua actor entry should retain area name and level");
    BAHAMUT_REQUIRE((luaEntries[0].hasPosition && luaEntries[0].position.x == 1.0 && luaEntries[0].position.y == 2.0 && luaEntries[0].position.z == 3.0 && luaEntries[0].position.rotation == 4.0), "script actor Lua entry should preserve its authored position");
}

TEST_CASE("Private area handoff script actors use reserved ids", "[map][script-actor-lookup]")
{
    const std::vector<bahamut::map::MapLuaStaticActorEntry> handoff =
        bahamut::map::MakePrivateAreaHandoffScriptActors();

    const auto findByName =
        [&handoff](std::string_view name) -> const bahamut::map::MapLuaStaticActorEntry*
    {
        for (const bahamut::map::MapLuaStaticActorEntry& entry : handoff)
        {
            if (entry.actorName == name)
            {
                return &entry;
            }
        }
        return nullptr;
    };

    const bahamut::map::MapLuaStaticActorEntry* gridania =
        findByName("Gridania_Opening_Exit");
    const bahamut::map::MapLuaStaticActorEntry* limsa =
        findByName("Hob_MasterPast_1");
    const bahamut::map::MapLuaStaticActorEntry* uldah =
        findByName("Uldah_Opening_Exit");
    const bahamut::map::MapLuaStaticActorEntry* miounne =
        findByName("Miounne_MasterPast_2");
    const bahamut::map::MapLuaStaticActorEntry* baderon =
        findByName("Man0l1_Baderon");
    const bahamut::map::MapLuaStaticActorEntry* momodi =
        findByName("Momodi_MasterPast_4");

    constexpr std::uint32_t kStaticBandMask  = 0xFFF00000U;
    constexpr std::uint32_t kStaticBandBase  = 0xA0F00000U;
    constexpr std::uint32_t kQuestLowBitMask = 0x000FFFFFU;

    bool allInBand               = true;
    bool allDisjointFromQuestIds = true;
    for (const bahamut::map::MapLuaStaticActorEntry& entry : handoff)
    {
        allInBand                   = allInBand && ((entry.actorId & kStaticBandMask) == kStaticBandBase);
        const std::uint32_t lowBits = entry.actorId & kQuestLowBitMask;
        allDisjointFromQuestIds =
            allDisjointFromQuestIds && (lowBits < 110001U || lowBits > 110010U);
    }

    BAHAMUT_REQUIRE(handoff.size() == 6, "handoff builder should expose the three opener-exit NPCs plus "
                                         "the three chain-quest guild receptionists");
    BAHAMUT_REQUIRE((gridania != nullptr && gridania->actorId == bahamut::map::kGridaniaOpeningExitActorId), "Gridania_Opening_Exit should carry its handoff actor id");
    BAHAMUT_REQUIRE((limsa != nullptr && limsa->actorId == bahamut::map::kLimsaHobMasterPastActorId), "Hob_MasterPast_1 should carry its handoff actor id");
    BAHAMUT_REQUIRE((uldah != nullptr && uldah->actorId == bahamut::map::kUldahOpeningExitActorId), "Uldah_Opening_Exit should carry its handoff actor id");
    BAHAMUT_REQUIRE((miounne != nullptr && miounne->actorId == bahamut::map::kGridaniaMiounneMasterPastActorId), "Miounne_MasterPast_2 should carry its receptionist actor id");
    BAHAMUT_REQUIRE((baderon != nullptr && baderon->actorId == bahamut::map::kLimsaBaderonMasterPastActorId), "Man0l1_Baderon should carry its receptionist actor id");
    BAHAMUT_REQUIRE((momodi != nullptr && momodi->actorId == bahamut::map::kUldahMomodiMasterPastActorId), "Momodi_MasterPast_4 should carry its receptionist actor id");
    BAHAMUT_REQUIRE(allInBand, "handoff actor ids should sit in the static-actor band (gate admission)");
    BAHAMUT_REQUIRE(allDisjointFromQuestIds, "handoff actor ids should not collide with scenario quest id low bits");
    BAHAMUT_REQUIRE((gridania != nullptr && gridania->className == "PopulaceStandard" && gridania->classPath == "chara/npc/populace/PopulaceStandard"), "handoff NPCs should use the PopulaceStandard base for script resolution");
}

TEST_CASE("Zone id from NPC actor id round-trips", "[map][script-actor-lookup]")
{
    const std::optional<std::uint32_t> homeZone =
        bahamut::map::ZoneIdFromNpcActorId(bahamut::map::MakeNpcActorId(155, 1));
    const std::optional<std::uint32_t> partnerZone =
        bahamut::map::ZoneIdFromNpcActorId(bahamut::map::MakeNpcActorId(128, 3843));
    const std::optional<std::uint32_t> contentZone = bahamut::map::ZoneIdFromNpcActorId(
        bahamut::map::MakeContentBattleNpcActorId(184, 0, 184001));
    const std::optional<std::uint32_t> staticActor =
        bahamut::map::ZoneIdFromNpcActorId(bahamut::map::kGridaniaOpeningExitActorId);
    const std::optional<std::uint32_t> questActor =
        bahamut::map::ZoneIdFromNpcActorId(bahamut::map::QuestActorIdFromId(110001));
    const std::optional<std::uint32_t> aliasedId =
        bahamut::map::ZoneIdFromNpcActorId((4U << 28) | (1U << 27) | 0x10000000U);

    BAHAMUT_REQUIRE((homeZone.has_value() && *homeZone == 155), "an npc actor id should recover the zone it was minted for");
    BAHAMUT_REQUIRE((partnerZone.has_value() && *partnerZone == 128), "the recovery should hold at the highest usable actor number");
    BAHAMUT_REQUIRE((contentZone.has_value() && *contentZone == 184), "a content-band cast id should recover its parent zone");
    BAHAMUT_REQUIRE(!staticActor.has_value(), "a static-band handoff actor id should not claim a zone");
    BAHAMUT_REQUIRE(!questActor.has_value(), "a static-band quest actor id should not claim a zone");
    BAHAMUT_REQUIRE(!aliasedId.has_value(), "an id with bits outside the zone and actor-number fields should not "
                                            "alias onto a zone");
}

TEST_CASE("Content battle NPC ids use zone-local identity", "[map][script-actor-lookup]")
{
    const std::uint32_t localZero =
        bahamut::map::MakeContentBattleNpcActorId(128, 0, 128000);
    const std::uint32_t local127 =
        bahamut::map::MakeContentBattleNpcActorId(128, 0, 128127);
    const std::uint32_t secondInstance =
        bahamut::map::MakeContentBattleNpcActorId(128, 1, 128000);
    const std::uint32_t lastInstance =
        bahamut::map::MakeContentBattleNpcActorId(128, 1023, 128000);

    BAHAMUT_REQUIRE(localZero != local127, "the admitted zone-local battle NPC band should remain distinct");
    BAHAMUT_REQUIRE((localZero != secondInstance && localZero != lastInstance && secondInstance != lastInstance), "the same zone-local battle NPC should remain distinct across all instances");
}

TEST_CASE("Script actor client class path lowercases the directory only", "[map][script-actor-lookup]")
{
    BAHAMUT_REQUIRE(bahamut::map::BuildScriptActorClientClassPath("/Chara/Npc/Object/OpeningStoperF0B1") == "/chara/npc/object/OpeningStoperF0B1", "script actor client path should lowercase directory");
    BAHAMUT_REQUIRE(bahamut::map::BuildScriptActorClientClassPath("PopulaceStandard") == "PopulaceStandard", "script actor client path should preserve paths without separators");
}

} // namespace

TEST_CASE("Script actor lookup never assigns the area master actor id", "[map][script-actor-lookup]")
{
    const auto        zoneRegistry = MakeZoneRegistry();
    const std::vector spawns       = {
        MakeSpawn(1, 155, "Public"),
        MakeSpawn(2, 206, "OtherZone"),
        MakeSpawn(3, 155, "Private", "PrivateAreaMasterPast")
    };
    const auto result = bahamut::map::BuildScriptActorLookup(spawns, zoneRegistry);
    REQUIRE(result.Succeeded());
    REQUIRE(result.lookup.ActorCount() == 3);
    REQUIRE(result.lookup.FindByUniqueId("Public") != nullptr);
    REQUIRE(result.lookup.FindByUniqueId("OtherZone") != nullptr);
    REQUIRE(result.lookup.FindByUniqueId("Private") != nullptr);
    CHECK(result.lookup.FindByUniqueId("Public")->actorId == 0x44D80002);
    CHECK(result.lookup.FindByUniqueId("OtherZone")->actorId == 0x46700002);
    CHECK(result.lookup.FindByUniqueId("Private")->actorId == 0x44D80003);
    for (const auto& entry : result.lookup.Entries())
    {
        CHECK(entry.actorId != bahamut::map::MakeAreaMasterActorId(entry.spawn.zoneId));
        CHECK(result.lookup.FindByActorId(bahamut::map::MakeAreaMasterActorId(entry.spawn.zoneId)) == nullptr);
    }
}
