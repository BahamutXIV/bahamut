#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "actor/character_state.h"
#include "actor/script/script_actor_init_params.h"
#include "actor/script/script_actors.h"
#include "common/db/fake_database.h"
#include "harness/require.h"
#include "harness/test_application.h"
#include "hash/murmur2.h"
#include "protocol/game/support/lua_params.h"
#include "zone/zone_registry.h"

namespace
{

using bahamut::db::testing::Cell;
using bahamut::db::testing::ParamAs;
using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

const std::vector<std::string> kSpawnColumns = {
    "id", "actor_class_id", "unique_id", "zone_id", "private_area_name", "private_area_level", "position_x", "position_y", "position_z", "rotation", "actor_state", "animation_id", "custom_display_name", "class_path"
};

const std::vector<std::string> kActorSpawnColumns = {
    "id", "actor_class_id", "unique_id", "zone_id", "private_area_name", "private_area_level", "position_x", "position_y", "position_z", "rotation", "actor_state", "animation_id", "custom_display_name", "class_path", "property_flags", "display_name_id", "event_conditions", "base", "size", "hair_style", "hair_highlight_color", "hair_variation", "face_type", "characteristics", "characteristics_color", "face_eyebrows", "face_iris_size", "face_eye_shape", "face_nose", "face_features", "face_mouth", "ears", "hair_color", "skin_color", "eye_color", "voice", "main_hand", "off_hand", "sp_main_hand", "sp_off_hand", "throwing", "pack", "pouch", "head", "body", "legs", "hands", "feet", "waist", "neck", "left_ear", "right_ear", "left_index", "right_index", "left_finger", "right_finger", "replay_kind", "map_obj_layout", "map_obj_instance", "opening_active_target", "push_command", "push_command_sub", "push_command_priority", "quest_ids"
};

Row MakeScriptActorRow(
    std::uint32_t spawnId,
    std::uint32_t actorClassId,
    std::string   uniqueId,
    std::uint32_t zoneId,
    std::string   privateAreaName,
    std::uint32_t privateAreaLevel,
    double        x,
    double        y,
    double        z,
    double        rotation,
    std::uint32_t actorState,
    std::uint32_t animationId,
    Cell          customDisplayName,
    std::string   classPath)
{
    return Row{
        static_cast<std::int64_t>(spawnId),
        static_cast<std::int64_t>(actorClassId),
        std::move(uniqueId),
        static_cast<std::int64_t>(zoneId),
        std::move(privateAreaName),
        static_cast<std::int64_t>(privateAreaLevel),
        x,
        y,
        z,
        rotation,
        static_cast<std::int64_t>(actorState),
        static_cast<std::int64_t>(animationId),
        std::move(customDisplayName),
        std::move(classPath)
    };
}

Row MakeActorSpawnRow(
    Row                                  baseRow,
    std::uint32_t                        propertyFlags,
    std::uint32_t                        displayNameId,
    Cell                                 eventConditions,
    const std::array<std::uint32_t, 39>& appearance,
    std::uint32_t                        spawnKind           = 0,
    std::uint32_t                        mapObjLayout        = 0,
    std::uint32_t                        mapObjInstance      = 0,
    std::uint32_t                        openingActiveTarget = 0,
    std::uint16_t                        pushCommand         = 0,
    std::uint32_t                        pushCommandSub      = 0,
    std::uint8_t                         pushCommandPriority = 0,
    Cell                                 questIds            = Cell{})
{
    baseRow.push_back(static_cast<std::int64_t>(propertyFlags));
    baseRow.push_back(static_cast<std::int64_t>(displayNameId));
    baseRow.push_back(std::move(eventConditions));
    for (std::uint32_t value : appearance)
    {
        baseRow.push_back(static_cast<std::int64_t>(value));
    }
    baseRow.push_back(static_cast<std::int64_t>(spawnKind));
    baseRow.push_back(static_cast<std::int64_t>(mapObjLayout));
    baseRow.push_back(static_cast<std::int64_t>(mapObjInstance));
    baseRow.push_back(static_cast<std::int64_t>(openingActiveTarget));
    baseRow.push_back(static_cast<std::int64_t>(pushCommand));
    baseRow.push_back(static_cast<std::int64_t>(pushCommandSub));
    baseRow.push_back(static_cast<std::int64_t>(pushCommandPriority));
    // GROUP_CONCAT over the gate rows, so an ungated placement reads NULL.
    baseRow.push_back(std::move(questIds));

    return baseRow;
}

// Retail tails `false,false,0,1,"TEST"` and `false,false,0,1,1` (motion pack).
const std::vector<std::uint8_t> kEventCommonTestTail = {
    0x04, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x02, 'T', 'E', 'S', 'T', 0x00
};
const std::vector<std::uint8_t> kEventCommonPackTestTail = {
    0x04, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x01
};

bahamut::map::ZoneRegistry MakeSpawnZoneRegistry()
{
    bahamut::map::ZoneRegistry registry;
    for (const auto& [zoneId, zoneName] : {
             std::pair<std::uint32_t, std::string_view>{ 166, "fst0Battle03" },
             std::pair<std::uint32_t, std::string_view>{ 184, "wil0Battle01" },
             std::pair<std::uint32_t, std::string_view>{ 193, "ocn0Battle02" },
             std::pair<std::uint32_t, std::string_view>{ 200, "lim0Battle00" } })
    {
        bahamut::map::ZoneDefinition zone;
        zone.id       = zoneId;
        zone.zoneName = std::string(zoneName);
        (void)registry.AddZone(std::move(zone));
    }
    return registry;
}

TEST_CASE("Actor spawn definitions build Yda", "[map][script-actors]")
{
    ScopedFakeDatabase fake;

    const std::array<std::uint32_t, 39> ydaAppearance = {
        2, 2, 1, 0, 0, 32, 0, 0, 0, 0, 0, 0, 0, 0, 0, 25, 2, 10, 0, 58723339, 59771915, 0, 0, 0, 0, 0, 10529, 10532, 1664, 10528, 3234, 0, 0, 0, 0, 0, 0, 0, 0
    };

    fake.db.enqueueSelect(kActorSpawnColumns, { MakeActorSpawnRow(MakeScriptActorRow(501, 1000009, "Yda", 166, "", 0, 369.54, 4.21, -706.10, -1.26, 2, 0, Cell{}, "/Chara/Npc/Populace/PopulaceStandard"), 19, 2300120, std::string("{\"talkEventConditions\":[{\"unknown1\":1,\"unknown2\":0,"
                                                                                                                                                                                                                                    "\"conditionName\":\"talkDefault\"}],"
                                                                                                                                                                                                                                    "\"noticeEventConditions\":[{\"unknown1\":1,\"unknown2\":0,"
                                                                                                                                                                                                                                    "\"conditionName\":\"noticeEvent\"}],"
                                                                                                                                                                                                                                    "\"emoteEventConditions\":[],"
                                                                                                                                                                                                                                    "\"pushWithCircleEventConditions\":[{\"conditionName\":\"pushDefault\","
                                                                                                                                                                                                                                    "\"radius\":3.0,\"silent\":false,\"outwards\":false}]}"),
                                                                  ydaAppearance) });
    bahamut::map::QueryScriptActors repository;
    bahamut::map::ZoneRegistry      zoneRegistry = MakeSpawnZoneRegistry();

    bahamut::map::ActorSpawnDefinitionsResult result =
        repository.GetActorSpawnDefinitions(zoneRegistry);

    BAHAMUT_REQUIRE(result.Succeeded(), "actor spawn query should succeed");
    BAHAMUT_REQUIRE(result.definitions.size() == 1, "actor spawn query should build one definition");

    const bahamut::map::ScriptActorSpawnDefinition& yda = result.definitions[0];
    const std::array<std::uint32_t, bahamut::map::kCharacterAppearanceIdCount>
                                    expectedAppearance = {
                                        2, 10511362, 8192, 1024, 0, 58723339, 59771915, 0, 0, 0, 0, 0, 10529, 10532, 1664, 10528, 3234, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
                                    };
    const std::vector<std::uint8_t> expectedInitParams =
        bahamut::map::BuildScriptActorInitParams(
            "/chara/npc/populace/PopulaceStandard",
            1000009,
            kEventCommonTestTail);

    BAHAMUT_REQUIRE(yda.actorId == bahamut::map::MakeNpcActorId(166, 2), "Yda definition should take the lookup actor id");
    BAHAMUT_REQUIRE(yda.actorNumber == 2, "Yda definition should be actor number 2");
    BAHAMUT_REQUIRE(yda.zoneId == 166, "Yda definition should map zone id");
    BAHAMUT_REQUIRE(yda.zoneName == "fst0Battle03", "Yda definition should map zone name");
    BAHAMUT_REQUIRE(yda.privateAreaName.empty(), "Yda definition should map empty private area name");
    BAHAMUT_REQUIRE(yda.classPath == "/chara/npc/populace/PopulaceStandard", "Yda definition should use the client class path");
    BAHAMUT_REQUIRE(yda.className == "PopulaceStandard", "Yda definition should derive class name");
    BAHAMUT_REQUIRE(yda.displayNameId == 2300120, "Yda definition should map display name id");
    BAHAMUT_REQUIRE(yda.propertyFlags == 19, "Yda definition should map property flags");
    BAHAMUT_REQUIRE(yda.appearance.modelId == 2, "Yda appearance model id should be 2");
    BAHAMUT_REQUIRE(yda.appearance.baseId == 2, "Yda appearance base id should be 2");
    BAHAMUT_REQUIRE(yda.appearance.appearanceIds == expectedAppearance, "Yda appearance slots should pack from the DB columns");
    BAHAMUT_REQUIRE(yda.encodedInitParams == expectedInitParams, "Yda init params should encode the standard tail");
    BAHAMUT_REQUIRE(yda.eventConditions.has_value(), "Yda definition should carry event conditions");
    BAHAMUT_REQUIRE(yda.eventConditions->talkEventConditions.size() == 1, "Yda should have one talk condition");
    BAHAMUT_REQUIRE(yda.eventConditions->talkEventConditions[0].conditionName == "talkDefault", "Yda talk condition should be talkDefault");
    BAHAMUT_REQUIRE(yda.eventConditions->pushWithCircleEventConditions.size() == 1, "Yda should have one push-circle condition");
    BAHAMUT_REQUIRE(yda.eventConditions->pushWithCircleEventConditions[0].radius == 3.0F, "Yda push-circle radius should be 3.0");
}

TEST_CASE("Actor spawn definitions mark populace motion packs", "[map][script-actors]")
{
    ScopedFakeDatabase                  fake;
    const std::array<std::uint32_t, 39> appearance = {};
    const auto                          makeRow    = [&](std::uint32_t spawnId, std::uint32_t classId, std::uint32_t animationId, const char* classPath)
    {
        return MakeActorSpawnRow(
            MakeScriptActorRow(spawnId, classId, "marked_" + std::to_string(spawnId), 166, "", 0, 1.0, 2.0, 3.0, 0.0, 0, animationId, Cell{}, classPath),
            19,
            2300120,
            Cell{},
            appearance);
    };
    fake.db.enqueueSelect(
        kActorSpawnColumns,
        { makeRow(701, 1000009, 1016, "/Chara/Npc/Populace/PopulaceStandard"),
          makeRow(702, 1600121, 0, "/Chara/Npc/Populace/Shop/PopulaceShopSalesman"),
          makeRow(703, 1500070, 1017, "/Chara/Npc/Populace/PopulaceCampMaster"),
          makeRow(704, 1000010, 1017, "/Chara/Npc/Populace/PopulaceAchievement"),
          makeRow(705, 1700001, 1040, "/Chara/Npc/Populace/PopulaceStandard"),
          makeRow(706, 1280001, 1017, "/Chara/Npc/Object/Aetheryte/AetheryteParent") });
    const auto result = bahamut::map::QueryScriptActors{}.GetActorSpawnDefinitions(
        MakeSpawnZoneRegistry());
    BAHAMUT_REQUIRE((result.Succeeded() && result.definitions.size() == 6), "motion pack rows should build six definitions");

    const auto initParams = [](const bahamut::map::ScriptActorSpawnDefinition& definition, const std::vector<std::uint8_t>& tail)
    {
        return bahamut::map::BuildScriptActorInitParams(definition.classPath, definition.actorClassId, tail);
    };
    const auto& packed     = result.definitions[0];
    const auto& unpacked   = result.definitions[1];
    const auto& camp       = result.definitions[2];
    const auto& uncovered  = result.definitions[3];
    const auto& questActor = result.definitions[4];
    const auto& object     = result.definitions[5];
    const auto  oldTail    = bahamut::map::BuildPopulaceStandardInitReturnParams();

    BAHAMUT_REQUIRE((packed.actorIcon == 1 && camp.actorIcon == 1 && uncovered.actorIcon == 1 && questActor.actorIcon == 1), "a populace row with a motion pack should spawn with icon 1");
    BAHAMUT_REQUIRE((unpacked.actorIcon == 0 && object.actorIcon == 0), "a populace row without a motion pack, or a non-populace row, should keep icon 0");
    BAHAMUT_REQUIRE((packed.encodedInitParams == initParams(packed, kEventCommonPackTestTail) && camp.encodedInitParams == initParams(camp, kEventCommonPackTestTail)), "a captured populace class with a motion pack should send the event-common count and 1");
    BAHAMUT_REQUIRE(unpacked.encodedInitParams == initParams(unpacked, kEventCommonTestTail), "a captured populace class without a motion pack should send the TEST marker");
    BAHAMUT_REQUIRE((uncovered.encodedInitParams == initParams(uncovered, oldTail) && questActor.encodedInitParams == initParams(questActor, oldTail) && object.encodedInitParams == initParams(object, oldTail)), "a class without a captured spawn should keep the standard tail");
}

TEST_CASE("Actor spawn definitions project push commands", "[map][script-actors]")
{
    ScopedFakeDatabase                  fake;
    const std::array<std::uint32_t, 39> appearance = {};
    fake.db.enqueueSelect(
        kActorSpawnColumns,
        { MakeActorSpawnRow(
              MakeScriptActorRow(601, 1280001, "command_parent", 166, "", 0, 1.0, 2.0, 3.0, 0.0, 0, 0, Cell{}, "/Chara/Npc/Object/Aetheryte/AetheryteParent"),
              3,
              4010014,
              Cell{},
              appearance,
              0,
              0,
              0,
              0,
              10002,
              54321,
              8),
          MakeActorSpawnRow(
              MakeScriptActorRow(602, 1000009, "no_command", 166, "", 0, 4.0, 5.0, 6.0, 0.0, 0, 0, Cell{}, "/Chara/Npc/Populace/PopulaceStandard"),
              19,
              2300120,
              Cell{},
              appearance) });
    const auto result = bahamut::map::QueryScriptActors{}.GetActorSpawnDefinitions(
        MakeSpawnZoneRegistry());
    BAHAMUT_REQUIRE((result.Succeeded() && result.definitions.size() == 2), "command projection should retain command and missing-join-row actors");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "command projection should use the normal spawn query once");

    const auto& command     = result.definitions[0];
    const auto& normal      = result.definitions[1];
    const auto  hasProperty = [](const bahamut::map::ScriptActorSpawnPlan& plan,
                                 std::string_view                          name)
    {
        const std::uint32_t propertyId = bahamut::hash::MurmurHash2(name);
        for (const auto& entry : plan.entries)
        {
            if (entry.kind != bahamut::map::ScriptActorSpawnEntryKind::SetActorPropertyInitPacket ||
                !entry.packet.has_value() || entry.packet->payload.empty())
            {
                continue;
            }
            const auto& payload = entry.packet->payload;
            for (std::size_t offset = 1; offset < payload.size() && offset <= payload[0];)
            {
                const std::uint8_t width = payload[offset++];
                if ((width != 1 && width != 2 && width != 4) ||
                    offset + sizeof(std::uint32_t) + width > payload.size())
                {
                    break;
                }
                const std::uint32_t actualId =
                    static_cast<std::uint32_t>(payload[offset]) |
                    (static_cast<std::uint32_t>(payload[offset + 1]) << 8) |
                    (static_cast<std::uint32_t>(payload[offset + 2]) << 16) |
                    (static_cast<std::uint32_t>(payload[offset + 3]) << 24);
                if (actualId == propertyId)
                {
                    return true;
                }
                offset += sizeof(std::uint32_t) + width;
            }
        }
        return false;
    };
    const auto  commandPlan = bahamut::map::BuildScriptActorSpawnAndInitPlan(command);
    const auto  normalPlan  = bahamut::map::BuildScriptActorSpawnAndInitPlan(normal);
    const auto& query       = fake.db.calls[0].query;
    BAHAMUT_REQUIRE((query.find("actor_spawn_locations.actor_class_id AS actor_class_id") != std::string::npos && query.find("LEFT JOIN actor_push_commands") != std::string::npos), "spawn query should qualify the class key and retain actors through a LEFT JOIN");
    BAHAMUT_REQUIRE((command.actorId == bahamut::map::MakeNpcActorId(166, 2) && normal.actorId == bahamut::map::MakeNpcActorId(166, 3)), "push projection should preserve the production actor lookup order");
    BAHAMUT_REQUIRE((command.pushCommand == 10002 && command.pushCommandSub == 54321 && command.pushCommandPriority == 8 && command.propertyFlags == 3), "spawn should copy each command field independently of property flags");
    BAHAMUT_REQUIRE((normal.pushCommand == 0 && normal.pushCommandSub == 0 && normal.pushCommandPriority == 0 && normal.propertyFlags == 19), "missing command row should keep zero defaults and normal properties");
    BAHAMUT_REQUIRE((commandPlan.Succeeded() && normalPlan.Succeeded() && hasProperty(commandPlan, "npcWork.pushCommand") && hasProperty(commandPlan, "npcWork.pushCommandSub") && hasProperty(commandPlan, "npcWork.pushCommandPriority") && !hasProperty(normalPlan, "npcWork.pushCommand") && !hasProperty(normalPlan, "npcWork.pushCommandSub") && !hasProperty(normalPlan, "npcWork.pushCommandPriority") && hasProperty(normalPlan, "npcWork.hateType")), "query definitions should reach the production init projection without zero commands");
}

TEST_CASE("Actor spawn definitions build a map object door", "[map][script-actors]")
{
    ScopedFakeDatabase            fake;
    std::array<std::uint32_t, 39> appearance = {};
    fake.db.enqueueSelect(kActorSpawnColumns, { MakeActorSpawnRow(MakeScriptActorRow(628, 5900004, "Door1", 184, "", 0, -14.0, 196.0, 112.0, 0.0, 0, 0, Cell{}, "/Chara/Npc/MapObj/DoorStandard"), 1, 0xFFFFFFFFU, Cell{}, appearance,
                                                                  /*spawnKind=*/1,
                                                                  /*mapObjLayout=*/421,
                                                                  /*mapObjInstance=*/2829,
                                                                  /*openingActiveTarget=*/0) });
    bahamut::map::QueryScriptActors repository;
    bahamut::map::ZoneRegistry      zoneRegistry = MakeSpawnZoneRegistry();

    bahamut::map::ActorSpawnDefinitionsResult result =
        repository.GetActorSpawnDefinitions(zoneRegistry);

    BAHAMUT_REQUIRE(result.Succeeded(), "door spawn query should succeed");
    BAHAMUT_REQUIRE(result.definitions.size() == 1, "door spawn should build one definition");

    const bahamut::map::ScriptActorSpawnDefinition& door = result.definitions[0];
    const std::vector<std::uint8_t>                 expectedInitParams =
        bahamut::map::BuildScriptActorInitParams(
            "/chara/npc/mapobj/DoorStandard",
            5900004,
            bahamut::map::BuildDoorStandardInitReturnParams(421, 2829));

    BAHAMUT_REQUIRE(door.mapObjectProperties.has_value(), "door definition should carry BG-object properties");
    BAHAMUT_REQUIRE(door.mapObjectProperties->layout == 421, "door BG layout should come from the override");
    BAHAMUT_REQUIRE(door.mapObjectProperties->instance == 2829, "door BG instance should come from the override");
    BAHAMUT_REQUIRE(door.encodedInitParams == expectedInitParams, "door init params should encode the door tail");
}

TEST_CASE("Actor spawn definitions give a door without a spawn row the door tail", "[map][script-actors]")
{
    ScopedFakeDatabase            fake;
    std::array<std::uint32_t, 39> appearance = {};
    fake.db.enqueueSelect(kActorSpawnColumns, { MakeActorSpawnRow(MakeScriptActorRow(629, 5900001, "Door2", 230, "", 0, -14.0, 196.0, 112.0, 0.0, 0, 0, Cell{}, "/Chara/Npc/MapObj/DoorStandard"), 1, 0xFFFFFFFFU, Cell{}, appearance) });
    bahamut::map::QueryScriptActors repository;
    bahamut::map::ZoneRegistry      zoneRegistry = MakeSpawnZoneRegistry();
    bahamut::map::ZoneDefinition    limsaZone;
    limsaZone.id       = 230;
    limsaZone.zoneName = "ffx0Town00";
    (void)zoneRegistry.AddZone(std::move(limsaZone));

    bahamut::map::ActorSpawnDefinitionsResult result =
        repository.GetActorSpawnDefinitions(zoneRegistry);

    BAHAMUT_REQUIRE(result.Succeeded(), "no-spawn-row door query should succeed");
    BAHAMUT_REQUIRE(result.definitions.size() == 1, "no-spawn-row door should build one definition");

    const bahamut::map::ScriptActorSpawnDefinition& door = result.definitions[0];
    const std::vector<std::uint8_t>                 expectedInitParams =
        bahamut::map::BuildScriptActorInitParams(
            "/chara/npc/mapobj/DoorStandard",
            5900001,
            bahamut::map::BuildDoorStandardInitReturnParams(0, 0));

    BAHAMUT_REQUIRE(!door.mapObjectProperties.has_value(), "no-spawn-row door must not carry a placeholder BG-object bind");
    BAHAMUT_REQUIRE(door.encodedInitParams == expectedInitParams, "no-spawn-row door init params should still encode the door tail");
}

TEST_CASE("Actor spawn definitions build the request warden tail", "[map][script-actors]")
{
    using bahamut::protocol::game::support::AppendLuaBoolean;
    using bahamut::protocol::game::support::AppendLuaInt32;
    using bahamut::protocol::game::support::AppendLuaString;

    ScopedFakeDatabase            fake;
    std::array<std::uint32_t, 39> appearance = {};
    const std::string             wardenPath = "/Chara/Npc/Populace/PopulaceRequestWarden";
    fake.db.enqueueSelect(kActorSpawnColumns, { MakeActorSpawnRow(MakeScriptActorRow(701, 1500038, "Warden38", 166, "", 0, 1.0, 2.0, 3.0, 0.0, 0, 0, Cell{}, wardenPath), 1, 0xFFFFFFFFU, Cell{}, appearance), MakeActorSpawnRow(MakeScriptActorRow(702, 1500034, "Warden34", 166, "", 0, 4.0, 5.0, 6.0, 0.0, 0, 0, Cell{}, wardenPath), 1, 0xFFFFFFFFU, Cell{}, appearance) });
    bahamut::map::QueryScriptActors repository;
    bahamut::map::ZoneRegistry      zoneRegistry = MakeSpawnZoneRegistry();

    bahamut::map::ActorSpawnDefinitionsResult result =
        repository.GetActorSpawnDefinitions(zoneRegistry);

    BAHAMUT_REQUIRE(result.Succeeded(), "warden spawn query should succeed");
    BAHAMUT_REQUIRE(result.definitions.size() == 2, "warden spawn query should build two definitions");

    // Retail vector (1500038, false, false, 0, 1, "TEST", 3, 2); the authored band gives town 1 to 1500034.
    const auto expectedTail = [](const std::int32_t town)
    {
        std::vector<std::uint8_t> tail;
        AppendLuaBoolean(tail, false);
        AppendLuaBoolean(tail, false);
        AppendLuaInt32(tail, 0);
        AppendLuaInt32(tail, 1);
        AppendLuaString(tail, "TEST");
        AppendLuaInt32(tail, 3);
        AppendLuaInt32(tail, town);
        return tail;
    };

    BAHAMUT_REQUIRE(result.definitions[0].encodedInitParams ==
                        bahamut::map::BuildScriptActorInitParams("/chara/npc/populace/PopulaceRequestWarden", 1500038, expectedTail(2)),
                    "the retained warden class should emit the retail initializer tail");
    BAHAMUT_REQUIRE(result.definitions[1].encodedInitParams ==
                        bahamut::map::BuildScriptActorInitParams("/chara/npc/populace/PopulaceRequestWarden", 1500034, expectedTail(1)),
                    "an authored warden class should emit its band town in the tail");
}

TEST_CASE("Actor spawn definitions build a Gridania door", "[map][script-actors]")
{
    ScopedFakeDatabase            fake;
    std::array<std::uint32_t, 39> appearance = {};
    fake.db.enqueueSelect(kActorSpawnColumns, { MakeActorSpawnRow(MakeScriptActorRow(623, 5900001, "Fenyll_Fineries", 206, "", 0, 114.0, 20.0, -1402.0, 0.0, 0, 0, Cell{}, "/Chara/Npc/MapObj/DoorStandard"), 1, 0xFFFFFFFFU, Cell{}, appearance,
                                                                  /*spawnKind=*/1,
                                                                  /*mapObjLayout=*/321,
                                                                  /*mapObjInstance=*/2947,
                                                                  /*openingActiveTarget=*/0) });
    bahamut::map::QueryScriptActors repository;
    bahamut::map::ZoneRegistry      zoneRegistry = MakeSpawnZoneRegistry();
    bahamut::map::ZoneDefinition    gridaniaZone;
    gridaniaZone.id       = 206;
    gridaniaZone.zoneName = "fst0Town01a";
    (void)zoneRegistry.AddZone(std::move(gridaniaZone));

    bahamut::map::ActorSpawnDefinitionsResult result =
        repository.GetActorSpawnDefinitions(zoneRegistry);

    BAHAMUT_REQUIRE(result.Succeeded(), "Gridania door spawn query should succeed");
    BAHAMUT_REQUIRE(result.definitions.size() == 1, "Gridania door spawn should build one definition");

    const bahamut::map::ScriptActorSpawnDefinition& door = result.definitions[0];
    const std::vector<std::uint8_t>                 expectedInitParams =
        bahamut::map::BuildScriptActorInitParams(
            "/chara/npc/mapobj/DoorStandard",
            5900001,
            bahamut::map::BuildDoorStandardInitReturnParams(321, 2947));

    BAHAMUT_REQUIRE(door.mapObjectProperties.has_value(), "Gridania door definition should carry BG-object properties");
    BAHAMUT_REQUIRE(door.mapObjectProperties->layout == 321, "Gridania door BG layout should come from the override");
    BAHAMUT_REQUIRE(door.mapObjectProperties->instance == 2947, "Gridania door BG instance should come from the override");
    BAHAMUT_REQUIRE(door.encodedInitParams == expectedInitParams, "Gridania door init params should encode the door tail");
}

TEST_CASE("Natalan gate seed has a six-value door tail", "[map][script-actors]")
{
    // Natalan seed 3116 BG owner: XIVLegacy/xivl-decomp:docs/resource/stronghold-door-owners.md
    // (zone 143, layout 201, instance 4008).
    INFO("Seed 3116 must pair Natalan_Gate_4008 without an open or hide request");
    const auto definitions = bahamut::test::ProductionActorSpawnDefinitions(143);

    const auto gate = std::find_if(definitions.begin(), definitions.end(), [](const auto& actor)
                                   {
                                       return actor.uniqueId == "Natalan_Gate_4008";
                                   });
    REQUIRE(gate != definitions.end());
    REQUIRE(gate->mapObjectProperties.has_value());
    REQUIRE(gate->mapObjectProperties->layout == 201);
    REQUIRE(gate->mapObjectProperties->instance == 4008);

    // false, false, 0, 0, 201, 4008; no seventh value requests open or hide.
    const std::vector<std::uint8_t> expectedTail = {
        0x04, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xC9, 0x00, 0x00, 0x00, 0x0F, 0xA8
    };
    const auto expectedInit = bahamut::map::BuildScriptActorInitParams(
        "/chara/npc/mapobj/DoorServer", 5900015, expectedTail);
    REQUIRE(gate->encodedInitParams == expectedInit);
}

TEST_CASE("Actor spawn definitions build a door server", "[map][script-actors]")
{
    ScopedFakeDatabase            fake;
    std::array<std::uint32_t, 39> appearance = {};
    fake.db.enqueueSelect(kActorSpawnColumns, { MakeActorSpawnRow(MakeScriptActorRow(891, 5900015, "Seadun6_Door_Centralfurnaces", 137, "", 0, 79.8, -12.2, -2949.8, 0.0, 0, 0, Cell{}, "/Chara/Npc/MapObj/DoorServer"), 1, 0xFFFFFFFFU, Cell{}, appearance,
                                                                  /*spawnKind=*/3,
                                                                  /*mapObjLayout=*/116,
                                                                  /*mapObjInstance=*/1333,
                                                                  /*openingActiveTarget=*/0) });
    bahamut::map::QueryScriptActors repository;
    bahamut::map::ZoneRegistry      zoneRegistry = MakeSpawnZoneRegistry();
    bahamut::map::ZoneDefinition    ughamaroZone;
    ughamaroZone.id       = 137;
    ughamaroZone.zoneName = "sea0Dungeon06";
    (void)zoneRegistry.AddZone(std::move(ughamaroZone));

    bahamut::map::ActorSpawnDefinitionsResult result =
        repository.GetActorSpawnDefinitions(zoneRegistry);

    BAHAMUT_REQUIRE(result.Succeeded(), "door server spawn query should succeed");
    BAHAMUT_REQUIRE(result.definitions.size() == 1, "door server spawn should build one definition");

    const bahamut::map::ScriptActorSpawnDefinition& door = result.definitions[0];
    const std::vector<std::uint8_t>                 expectedInitParams =
        bahamut::map::BuildScriptActorInitParams(
            "/chara/npc/mapobj/DoorServer",
            5900015,
            bahamut::map::BuildDoorServerInitReturnParams(116, 1333));

    BAHAMUT_REQUIRE(door.mapObjectProperties.has_value(), "door server definition should carry BG-object properties");
    BAHAMUT_REQUIRE(door.mapObjectProperties->layout == 116, "door server BG layout should come from the override");
    BAHAMUT_REQUIRE(door.mapObjectProperties->instance == 1333, "door server BG instance should come from the override");
    BAHAMUT_REQUIRE(door.encodedInitParams == expectedInitParams, "door server init params should encode the seven-value door tail");
}

TEST_CASE("Actor spawn definitions build a Mun Tuy door server", "[map][script-actors]")
{
    ScopedFakeDatabase            fake;
    std::array<std::uint32_t, 39> appearance = {};
    fake.db.enqueueSelect(kActorSpawnColumns, { MakeActorSpawnRow(MakeScriptActorRow(2919, 5900016, "Muntuy_Cellars_Door_3160", 157, "", 0, -968.302, -24.0, -2194.46, 0.0, 0, 0, Cell{}, "/Chara/Npc/MapObj/DoorServer"), 1, 0xFFFFFFFFU, Cell{}, appearance,
                                                                  /*spawnKind=*/3,
                                                                  /*mapObjLayout=*/311,
                                                                  /*mapObjInstance=*/3160,
                                                                  /*openingActiveTarget=*/0) });
    bahamut::map::QueryScriptActors repository;
    bahamut::map::ZoneRegistry      zoneRegistry = MakeSpawnZoneRegistry();
    bahamut::map::ZoneDefinition    munTuyZone;
    munTuyZone.id       = 157;
    munTuyZone.zoneName = "fst0Dungeon01";
    (void)zoneRegistry.AddZone(std::move(munTuyZone));

    bahamut::map::ActorSpawnDefinitionsResult result =
        repository.GetActorSpawnDefinitions(zoneRegistry);

    BAHAMUT_REQUIRE(result.Succeeded(), "Mun-Tuy door spawn query should succeed");
    BAHAMUT_REQUIRE(result.definitions.size() == 1, "Mun-Tuy door spawn should build one definition");

    const bahamut::map::ScriptActorSpawnDefinition& door = result.definitions[0];
    const std::vector<std::uint8_t>                 expectedInitParams =
        bahamut::map::BuildScriptActorInitParams(
            "/chara/npc/mapobj/DoorServer",
            5900016,
            bahamut::map::BuildDoorServerInitReturnParams(311, 3160));

    BAHAMUT_REQUIRE(door.mapObjectProperties.has_value(), "Mun-Tuy door definition should carry BG-object properties");
    BAHAMUT_REQUIRE(door.mapObjectProperties->layout == 311, "Mun-Tuy door BG layout should come from the spawn row");
    BAHAMUT_REQUIRE(door.mapObjectProperties->instance == 3160, "Mun-Tuy door BG instance should come from the spawn row");
    BAHAMUT_REQUIRE(door.encodedInitParams == expectedInitParams, "Mun-Tuy door class 5900016 should encode the seven-value door tail");
}

TEST_CASE("Actor spawn definitions build a map object ship port", "[map][script-actors]")
{
    ScopedFakeDatabase            fake;
    std::array<std::uint32_t, 39> appearance = {};
    fake.db.enqueueSelect(kActorSpawnColumns, { MakeActorSpawnRow(MakeScriptActorRow(589, 5900011, "Gridania_Shipport", 206, "", 0, 0.0, 0.0, 0.0, 0.0, 0, 0, Cell{}, "/Chara/Npc/MapObj/MapObjShipPort"), 1, 0xFFFFFFFFU, Cell{}, appearance,
                                                                  /*spawnKind=*/1,
                                                                  /*mapObjLayout=*/321,
                                                                  /*mapObjInstance=*/3294,
                                                                  /*openingActiveTarget=*/0) });
    bahamut::map::QueryScriptActors repository;
    bahamut::map::ZoneRegistry      zoneRegistry = MakeSpawnZoneRegistry();
    bahamut::map::ZoneDefinition    gridaniaZone;
    gridaniaZone.id       = 206;
    gridaniaZone.zoneName = "fst0Town01a";
    (void)zoneRegistry.AddZone(std::move(gridaniaZone));

    bahamut::map::ActorSpawnDefinitionsResult result =
        repository.GetActorSpawnDefinitions(zoneRegistry);

    BAHAMUT_REQUIRE(result.Succeeded(), "ship port spawn query should succeed");
    BAHAMUT_REQUIRE(result.definitions.size() == 1, "ship port spawn should build one definition");

    const bahamut::map::ScriptActorSpawnDefinition& shipPort = result.definitions[0];
    const std::vector<std::uint8_t>                 expectedInitParams =
        bahamut::map::BuildScriptActorInitParams(
            "/chara/npc/mapobj/MapObjShipPort",
            5900011,
            bahamut::map::BuildDoorStandardInitReturnParams(321, 3294));

    BAHAMUT_REQUIRE(shipPort.mapObjectProperties.has_value(), "ship port definition should carry BG-object properties");
    BAHAMUT_REQUIRE(shipPort.mapObjectProperties->layout == 321, "ship port BG layout should come from the override");
    BAHAMUT_REQUIRE(shipPort.mapObjectProperties->instance == 3294, "ship port BG instance should come from the override");
    BAHAMUT_REQUIRE(shipPort.encodedInitParams == expectedInitParams, "ship port init params should encode the six-value door tail");
}

TEST_CASE("Actor spawn definitions build a map object port door", "[map][script-actors]")
{
    ScopedFakeDatabase            fake;
    std::array<std::uint32_t, 39> appearance = {};
    fake.db.enqueueSelect(kActorSpawnColumns, { MakeActorSpawnRow(MakeScriptActorRow(926, 5900010, "Ferry_Door1_Thantonoscea", 200, "", 0, -10.242, 7.75, 133.405, 0.0, 0, 0, Cell{}, "/Chara/Npc/MapObj/MapObjPortDoor"), 1, 0xFFFFFFFFU, Cell{}, appearance,
                                                                  /*spawnKind=*/1,
                                                                  /*mapObjLayout=*/5143,
                                                                  /*mapObjInstance=*/323,
                                                                  /*openingActiveTarget=*/0) });
    bahamut::map::QueryScriptActors repository;
    bahamut::map::ZoneRegistry      zoneRegistry = MakeSpawnZoneRegistry();

    bahamut::map::ActorSpawnDefinitionsResult result =
        repository.GetActorSpawnDefinitions(zoneRegistry);

    BAHAMUT_REQUIRE(result.Succeeded(), "port door spawn query should succeed");
    BAHAMUT_REQUIRE(result.definitions.size() == 1, "port door spawn should build one definition");

    const bahamut::map::ScriptActorSpawnDefinition& portDoor = result.definitions[0];
    const std::vector<std::uint8_t>                 expectedInitParams =
        bahamut::map::BuildScriptActorInitParams(
            "/chara/npc/mapobj/MapObjPortDoor",
            5900010,
            bahamut::map::BuildDoorStandardInitReturnParams(5143, 323));

    BAHAMUT_REQUIRE(portDoor.className == "MapObjPortDoor", "port door should retain its source actor class");
    BAHAMUT_REQUIRE(portDoor.mapObjectProperties.has_value(), "port door definition should carry BG-object properties");
    BAHAMUT_REQUIRE((portDoor.mapObjectProperties->layout == 5143 && portDoor.mapObjectProperties->instance == 323), "port door should use the source BG-object pair");
    BAHAMUT_REQUIRE(portDoor.encodedInitParams == expectedInitParams, "port door init params should encode the six-value door tail");
}

TEST_CASE("Actor spawn definitions build an opening NPC", "[map][script-actors]")
{
    ScopedFakeDatabase            fake;
    std::array<std::uint32_t, 39> appearance = {};
    appearance[0]                            = 8;
    fake.db.enqueueSelect(kActorSpawnColumns, { MakeActorSpawnRow(MakeScriptActorRow(531, 2290001, "Opening_Yshtola", 193, "", 0, -8.0, 16.35, 6.0, 0.5, 0, 0, Cell{}, "/Chara/Npc/Monster/Fighter/FighterAllyOpeningHealer"), 23, 1900006, Cell{}, appearance,
                                                                  /*spawnKind=*/2,
                                                                  /*mapObjLayout=*/0,
                                                                  /*mapObjInstance=*/0,
                                                                  /*openingActiveTarget=*/1) });
    bahamut::map::QueryScriptActors repository;
    bahamut::map::ZoneRegistry      zoneRegistry = MakeSpawnZoneRegistry();

    bahamut::map::ActorSpawnDefinitionsResult result =
        repository.GetActorSpawnDefinitions(zoneRegistry);

    BAHAMUT_REQUIRE(result.Succeeded(), "opening-npc spawn query should succeed");
    BAHAMUT_REQUIRE(result.definitions.size() == 1, "opening-npc spawn should build one definition");

    const bahamut::map::ScriptActorSpawnDefinition& npc = result.definitions[0];
    const std::vector<std::uint8_t>                 expectedInitParams =
        bahamut::map::BuildScriptActorInitParams(
            "/chara/npc/monster/fighter/FighterAllyOpeningHealer",
            2290001,
            bahamut::map::BuildOpeningNpcInitReturnParams(true));

    BAHAMUT_REQUIRE(!npc.mapObjectProperties.has_value(), "opening npc should not carry BG-object properties");
    BAHAMUT_REQUIRE(npc.encodedInitParams == expectedInitParams, "opening npc init params should encode the active-target opening tail");
}

TEST_CASE("Actor spawn definitions bind by zone filter", "[map][script-actors]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kActorSpawnColumns, {});
    bahamut::map::QueryScriptActors repository;
    bahamut::map::ZoneRegistry      zoneRegistry = MakeSpawnZoneRegistry();

    bahamut::map::ActorSpawnDefinitionsResult result =
        repository.GetActorSpawnDefinitions(zoneRegistry, 166);

    BAHAMUT_REQUIRE(result.Succeeded(), "zone-filtered spawn query should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "zone-filtered spawn query should run once");

    const auto& call = fake.db.calls[0];
    BAHAMUT_REQUIRE(call.params.size() == 1, "zone filter should bind one parameter");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(call.params[0]) == 166, "zone filter should bind the zone id");
    BAHAMUT_REQUIRE(call.query.find("zone_id = ?") != std::string::npos, "zone filter should be present in the SQL");
    BAHAMUT_REQUIRE(call.query.find("ORDER BY actor_spawn_locations.id") != std::string::npos, "zone-filtered SQL should retain the order by");
}

TEST_CASE("Actor spawn definitions build a private area actor", "[map][script-actors]")
{
    ScopedFakeDatabase            fake;
    std::array<std::uint32_t, 39> appearance = {};
    appearance[0]                            = 1;

    fake.db.enqueueSelect(kActorSpawnColumns, { MakeActorSpawnRow(MakeScriptActorRow(700, 1000458, "Vkorolon", 166, "PrivateAreaMasterPast", 2, 1.0, 2.0, 3.0, 0.0, 0, 0, std::string("V'korolon"), "/Chara/Npc/Populace/PopulaceStandard"), 19, 1000001, Cell{}, appearance) });
    bahamut::map::QueryScriptActors repository;
    bahamut::map::ZoneRegistry      zoneRegistry = MakeSpawnZoneRegistry();

    bahamut::map::ActorSpawnDefinitionsResult result =
        repository.GetActorSpawnDefinitions(zoneRegistry);

    BAHAMUT_REQUIRE(result.Succeeded(), "private-area spawn query should succeed");
    BAHAMUT_REQUIRE(result.definitions.size() == 1, "private-area spawn query should build one scoped definition");

    const bahamut::map::ScriptActorSpawnDefinition& actor = result.definitions[0];
    BAHAMUT_REQUIRE(actor.actorId == bahamut::map::MakeNpcActorId(166, 2), "private-area spawn actor should use the lookup actor id");
    BAHAMUT_REQUIRE(actor.privateAreaName == "PrivateAreaMasterPast", "private-area spawn actor should retain its area name");
    BAHAMUT_REQUIRE(actor.privateAreaLevel == 2, "private-area spawn actor should retain its area level");
    BAHAMUT_REQUIRE(!actor.isPrivateArea, "spawn-catalog private-area actors should retain the observed public init shape");
    BAHAMUT_REQUIRE((actor.customDisplayName.has_value() && *actor.customDisplayName == "V'korolon"), "private-area spawn actor should retain its custom display name");
}

TEST_CASE("Actor spawn definitions map a quest gate", "[map][script-actors]")
{
    ScopedFakeDatabase            fake;
    std::array<std::uint32_t, 39> appearance = {};
    appearance[0]                            = 1;

    const auto makeRow = [&appearance](std::uint32_t spawnId, std::string uniqueId, Cell questIds)
    {
        return MakeActorSpawnRow(
            MakeScriptActorRow(spawnId, 1000020, std::move(uniqueId), 166, "PrivateAreaMasterPast", 0, 1.0, 2.0, 3.0, 0.0, 0, 0, Cell{}, "/Chara/Npc/Populace/PopulaceStandard"),
            19,
            1000001,
            Cell{},
            appearance,
            0,
            0,
            0,
            0,
            0,
            0,
            0,
            std::move(questIds));
    };
    fake.db.enqueueSelect(kActorSpawnColumns, { makeRow(700, "Gated", std::string("111606")), makeRow(701, "Ungated", Cell{}), makeRow(702, "Shared", std::string("110061,110062")) });
    bahamut::map::QueryScriptActors repository;
    bahamut::map::ZoneRegistry      zoneRegistry = MakeSpawnZoneRegistry();

    bahamut::map::ActorSpawnDefinitionsResult result =
        repository.GetActorSpawnDefinitions(zoneRegistry);

    BAHAMUT_REQUIRE(result.Succeeded(), "quest-gate spawn query should succeed");
    BAHAMUT_REQUIRE(result.definitions.size() == 3, "quest-gate spawn query should build every definition");

    const auto questIdsOf = [&result](std::string_view uniqueId)
    {
        for (const bahamut::map::ScriptActorSpawnDefinition& actor : result.definitions)
        {
            if (actor.uniqueId == uniqueId)
            {
                return actor.requiredQuestIds;
            }
        }
        return std::vector<std::uint32_t>{ 0xFFFFFFFFU };
    };
    BAHAMUT_REQUIRE(questIdsOf("Gated") == std::vector<std::uint32_t>{ 111606 }, "a gate row should map its quest id onto the definition");
    BAHAMUT_REQUIRE((questIdsOf("Shared") == std::vector<std::uint32_t>{ 110061, 110062 }), "several gate rows should map every quest id onto the definition");
    BAHAMUT_REQUIRE(questIdsOf("Ungated").empty(), "a NULL gate column should leave the placement ungated");
}

TEST_CASE("Actor spawn query failure maps to query failed", "[map][script-actors]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);
    bahamut::map::QueryScriptActors repository;
    bahamut::map::ZoneRegistry      zoneRegistry = MakeSpawnZoneRegistry();

    bahamut::map::ActorSpawnDefinitionsResult result =
        repository.GetActorSpawnDefinitions(zoneRegistry);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed spawn query should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::ScriptActorsError::QueryFailed, "failed spawn query should report query failed");
    BAHAMUT_REQUIRE(result.definitions.empty(), "failed spawn query should return no definitions");
}

TEST_CASE("Script actor query maps rows", "[map][script-actors]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kSpawnColumns, { MakeScriptActorRow(599, 1001707, "Pfarahr", 155, "", 0, 64.18, -6.8, -1217.46, 0.6, 0, 1003, Cell{}, "/Chara/Npc/Populace/PopulaceStandard"), MakeScriptActorRow(870, 1000458, "Vkorolon", 155, "PrivateAreaMasterPast", 2, 55.82, 4.0, -1212.23, 1.91, 0, 0, std::string("V'korolon"), "/Chara/Npc/Populace/PopulaceStandard") });
    bahamut::map::QueryScriptActors repository;

    bahamut::map::ScriptActorsResult result = repository.GetScriptActors();

    BAHAMUT_REQUIRE(result.Succeeded(), "script actor query should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "script actor query should execute once");
    BAHAMUT_REQUIRE(result.spawns.size() == 2, "script actor query should map two rows");

    const bahamut::map::ScriptActorSpawn& first  = result.spawns[0];
    const bahamut::map::ScriptActorSpawn& second = result.spawns[1];

    BAHAMUT_REQUIRE(fake.db.calls[0].query == bahamut::map::kGetMapScriptActorsSql, "script actor query should use Project spawn and actor class tables");
    BAHAMUT_REQUIRE(fake.db.calls[0].params.empty(), "script actor query should not bind endpoint");
    BAHAMUT_REQUIRE(first.spawnId == 599, "script actor should map spawn id");
    BAHAMUT_REQUIRE(first.actorClassId == 1001707, "script actor should map actor class id");
    BAHAMUT_REQUIRE(first.uniqueId == "Pfarahr", "script actor should map unique id");
    BAHAMUT_REQUIRE(first.zoneId == 155, "script actor should map zone id");
    BAHAMUT_REQUIRE(first.privateAreaName.empty(), "script actor should map empty private area");
    BAHAMUT_REQUIRE(first.privateAreaLevel == 0, "script actor should map private area level");
    BAHAMUT_REQUIRE(first.position.x == 64.18, "script actor should map position x");
    BAHAMUT_REQUIRE(first.actorState == 0, "script actor should map actor state");
    BAHAMUT_REQUIRE(first.animationId == 1003, "script actor should map animation id");
    BAHAMUT_REQUIRE(!first.customDisplayName.has_value(), "script actor should map null custom display name");
    BAHAMUT_REQUIRE(first.classPath == "/Chara/Npc/Populace/PopulaceStandard", "script actor should map class path");
    BAHAMUT_REQUIRE(first.className == "PopulaceStandard", "script actor should derive class name");
    BAHAMUT_REQUIRE(second.privateAreaName == "PrivateAreaMasterPast", "script actor should preserve private area name");
    BAHAMUT_REQUIRE((second.customDisplayName.has_value() && *second.customDisplayName == "V'korolon"), "script actor should map custom display name");
}

TEST_CASE("An empty script actor query succeeds", "[map][script-actors]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kSpawnColumns, {});
    bahamut::map::QueryScriptActors repository;

    bahamut::map::ScriptActorsResult result = repository.GetScriptActors();

    BAHAMUT_REQUIRE(result.Succeeded(), "empty script actor query should succeed");
    BAHAMUT_REQUIRE(result.spawns.empty(), "empty script actor query should return no spawns");
}

TEST_CASE("Script actor query failure maps to query failed", "[map][script-actors]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);
    bahamut::map::QueryScriptActors repository;

    bahamut::map::ScriptActorsResult result = repository.GetScriptActors();

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed script actor query should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::ScriptActorsError::QueryFailed, "failed script actor query should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed script actor query should preserve db status");
    BAHAMUT_REQUIRE(result.spawns.empty(), "failed script actor query should return no spawns");
}

TEST_CASE("An invalid script actor row maps to invalid row", "[map][script-actors]")
{
    ScopedFakeDatabase fake;
    Row                row = MakeScriptActorRow(
        599, 1001707, "Pfarahr", 155, "", 0, 1.0, 2.0, 3.0, 4.0, 0, 1003, Cell{}, "/Chara/Npc/Populace/PopulaceStandard");
    row[3] = Cell{};
    fake.db.enqueueSelect(kSpawnColumns, { row });

    bahamut::map::QueryScriptActors repository;

    bahamut::map::ScriptActorsResult result = repository.GetScriptActors();

    BAHAMUT_REQUIRE(!result.Succeeded(), "invalid script actor row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::ScriptActorsError::InvalidRow, "invalid script actor row should report invalid row");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "invalid script actor row should report db query failed status");
    BAHAMUT_REQUIRE(result.dbStatus.message.find("index 0") != std::string::npos, "invalid script actor row should report the offending row index");
    BAHAMUT_REQUIRE(result.dbStatus.message.find("spawn id 599") != std::string::npos, "invalid script actor row should report the offending spawn id");
}

TEST_CASE("Actor state overflow maps to invalid row", "[map][script-actors]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kSpawnColumns, { MakeScriptActorRow(599, 1001707, "Pfarahr", 155, "", 0, 1.0, 2.0, 3.0, 4.0, 70000, 1003, Cell{}, "/Chara/Npc/Populace/PopulaceStandard") });
    bahamut::map::QueryScriptActors repository;

    bahamut::map::ScriptActorsResult result = repository.GetScriptActors();

    BAHAMUT_REQUIRE(!result.Succeeded(), "overflow script actor row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::ScriptActorsError::InvalidRow, "overflow script actor row should report invalid row");
}

} // namespace
