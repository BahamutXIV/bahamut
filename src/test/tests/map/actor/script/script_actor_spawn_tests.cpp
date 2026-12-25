#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string_view>
#include <vector>

#include "actor/script/script_actor_init_params.h"
#include "actor/script/script_actor_lookup.h"
#include "actor/script/script_actor_spawn.h"
#include "data/loader.h"
#include "harness/packet_opcode.h"
#include "harness/require.h"
#include "hash/murmur2.h"
#include "mob/mob_parts.h"
#include "mob/monster_speeds.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/support/lua_params.h"
#include "protocol/opcodes.h"

namespace
{

bool PayloadMatchesString(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset,
    std::string_view                    value)
{
    if (offset + value.size() > packet.payload.size())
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

bool PayloadMatchesString(
    const std::vector<std::uint8_t>& payload,
    std::size_t                      offset,
    std::string_view                 value)
{
    if (offset + value.size() > payload.size())
    {
        return false;
    }

    for (std::size_t index = 0; index < value.size(); ++index)
    {
        if (payload[offset + index] != static_cast<std::uint8_t>(value[index]))
        {
            return false;
        }
    }

    return true;
}

bool PayloadContainsString(
    const bahamut::protocol::SubPacket& packet,
    std::string_view                    value)
{
    if (value.empty() || value.size() > packet.payload.size())
    {
        return false;
    }

    for (std::size_t offset = 0; offset + value.size() <= packet.payload.size(); ++offset)
    {
        if (PayloadMatchesString(packet, offset, value))
        {
            return true;
        }
    }

    return false;
}

struct PropertyView
{
    std::uint8_t size        = 0;
    std::size_t  valueOffset = 0;
};

std::optional<PropertyView> FindProperty(
    const bahamut::protocol::SubPacket& packet,
    std::string_view                    name)
{
    const std::uint32_t propertyId = bahamut::hash::MurmurHash2(name);
    std::size_t         offset     = 1;
    while (offset < packet.payload.size() && offset <= packet.payload[0])
    {
        const std::uint8_t size = packet.payload[offset];
        if (size >= 0x60 || offset + 1 + sizeof(std::uint32_t) + size > packet.payload.size())
        {
            return std::nullopt;
        }

        const std::uint32_t actualId =
            static_cast<std::uint32_t>(packet.payload[offset + 1]) | (static_cast<std::uint32_t>(packet.payload[offset + 2]) << 8) | (static_cast<std::uint32_t>(packet.payload[offset + 3]) << 16) | (static_cast<std::uint32_t>(packet.payload[offset + 4]) << 24);
        if (actualId == propertyId)
        {
            return PropertyView{ size, offset + 1 + sizeof(std::uint32_t) };
        }

        offset += 1 + sizeof(std::uint32_t) + size;
    }

    return std::nullopt;
}

const bahamut::protocol::SubPacket* FindInitPacket(
    const bahamut::map::ScriptActorSpawnPlan& plan)
{
    for (const bahamut::map::ScriptActorSpawnEntry& entry : plan.entries)
    {
        if (entry.kind == bahamut::map::ScriptActorSpawnEntryKind::SetActorPropertyInitPacket && entry.packet.has_value())
        {
            return &(*entry.packet);
        }
    }

    return nullptr;
}

bahamut::map::ScriptActorSpawnDefinition MakeContentBattleNpcActor(
    bahamut::map::ScriptActorBattleKind battleKind,
    std::string_view                    classPath)
{
    bahamut::map::ScriptActorSpawnDefinition actor;
    actor.actorNumber   = 3;
    actor.actorId       = bahamut::map::MakeNpcActorId(166, actor.actorNumber);
    actor.actorClassId  = 2201407;
    actor.propertyFlags = 23; // bits 0/1/2/4 -- includes the battle-branch bit 2
    actor.battleKind    = battleKind;
    actor.uniqueId      = "Mob1";
    actor.zoneId        = 166;
    actor.zoneName      = "fst0Battle03";
    actor.classPath     = std::string(classPath);
    actor.className     = bahamut::map::BuildScriptActorClassName(actor.classPath);
    actor.position      = { 0.000, 0.000, 0.000, 0.000 };
    return actor;
}

TEST_CASE("Hostile content battle NPC spawn init hate type keeps property two", "[map][script-actor-spawn]")
{
    bahamut::map::ScriptActorSpawnDefinition actor = MakeContentBattleNpcActor(
        bahamut::map::ScriptActorBattleKind::HostileBattleNpc,
        "/Chara/Npc/Monster/Wolf/WolfStandard");
    bahamut::map::ScriptActorSpawnPlan plan =
        bahamut::map::BuildScriptActorInitPlan(actor);
    BAHAMUT_REQUIRE(plan.Succeeded(), "hostile content npc init plan should succeed");

    const bahamut::protocol::SubPacket* init = FindInitPacket(plan);
    BAHAMUT_REQUIRE(init != nullptr, "init plan should contain a SetActorProperty packet");

    std::optional<PropertyView> hateType  = FindProperty(*init, "npcWork.hateType");
    std::optional<PropertyView> property0 = FindProperty(*init, "charaWork.property[0]");
    std::optional<PropertyView> property2 = FindProperty(*init, "charaWork.property[2]");
    std::optional<PropertyView> property4 = FindProperty(*init, "charaWork.property[4]");

    BAHAMUT_REQUIRE((hateType.has_value() && init->payload[hateType->valueOffset] == 1), "hostile content BattleNpc should spawn npcWork.hateType 1 (passive "
                                                                                         "plate; 3 is the claimed state gated on unwired occupancy groups - "
                                                                                         "engage flips to 2)");
    BAHAMUT_REQUIRE(property2.has_value(), "mob-path actor should keep charaWork.property[2] unmasked (the "
                                           "battle nameplate/overhead HP gauge branch)");
    BAHAMUT_REQUIRE((property0.has_value() && property4.has_value()), "mob-path actor should keep its other property flags");
}

TEST_CASE("Ally content battle NPC spawn init ships hate type 1 and keeps property two", "[map][script-actor-spawn]")
{
    bahamut::map::ScriptActorSpawnDefinition actor = MakeContentBattleNpcActor(
        bahamut::map::ScriptActorBattleKind::AllyBattleNpc,
        "/Chara/Npc/Monster/Fighter/FighterAllyOpeningHealer");
    bahamut::map::ScriptActorSpawnPlan plan =
        bahamut::map::BuildScriptActorInitPlan(actor);
    BAHAMUT_REQUIRE(plan.Succeeded(), "ally content npc init plan should succeed");

    const bahamut::protocol::SubPacket* init = FindInitPacket(plan);
    BAHAMUT_REQUIRE(init != nullptr, "ally init plan should contain a SetActorProperty packet");

    std::optional<PropertyView> hateType  = FindProperty(*init, "npcWork.hateType");
    std::optional<PropertyView> property2 = FindProperty(*init, "charaWork.property[2]");

    BAHAMUT_REQUIRE((hateType.has_value() && init->payload[hateType->valueOffset] == 1), "ally content BattleNpc should ship npcWork.hateType 1");
    BAHAMUT_REQUIRE(property2.has_value(), "ally mob-path actor should NOT mask charaWork.property[2] (the mask "
                                           "was killing the overhead HP gauge)");
}

std::uint16_t ReadPropertyUInt16(
    const bahamut::protocol::SubPacket& packet,
    const PropertyView&                 view)
{
    return static_cast<std::uint16_t>(
        packet.payload[view.valueOffset] |
        (static_cast<std::uint16_t>(packet.payload[view.valueOffset + 1]) << 8));
}

TEST_CASE("Content battle NPC spawn init ships real resources and level", "[map][script-actor-spawn]")
{
    bahamut::map::ScriptActorSpawnDefinition actor = MakeContentBattleNpcActor(
        bahamut::map::ScriptActorBattleKind::AllyBattleNpc,
        "/Chara/Npc/Monster/Fighter/FighterAllyOpeningHealer");
    actor.hp    = 500;
    actor.hpMax = 500;
    actor.mp    = 12;
    actor.mpMax = 12;
    actor.level = 5;
    bahamut::map::ScriptActorSpawnPlan plan =
        bahamut::map::BuildScriptActorInitPlan(actor);
    BAHAMUT_REQUIRE(plan.Succeeded(), "content npc init plan with real hp/level should succeed");

    const bahamut::protocol::SubPacket* init = FindInitPacket(plan);
    BAHAMUT_REQUIRE(init != nullptr, "init plan should contain a SetActorProperty packet");

    std::optional<PropertyView> hp    = FindProperty(*init, "charaWork.parameterSave.hp[0]");
    std::optional<PropertyView> hpMax = FindProperty(*init, "charaWork.parameterSave.hpMax[0]");
    std::optional<PropertyView> mp    = FindProperty(*init, "charaWork.parameterSave.mp");
    std::optional<PropertyView> mpMax = FindProperty(*init, "charaWork.parameterSave.mpMax");
    std::optional<PropertyView> level =
        FindProperty(*init, "charaWork.parameterSave.state_mainSkillLevel");

    BAHAMUT_REQUIRE((hp.has_value() && ReadPropertyUInt16(*init, *hp) == 500), "content BattleNpc init should ship the definition's real hp, not the "
                                                                               "hardcoded 80");
    BAHAMUT_REQUIRE((hpMax.has_value() && ReadPropertyUInt16(*init, *hpMax) == 500), "content BattleNpc init should ship the definition's real hpMax, not the "
                                                                                     "hardcoded 80");
    BAHAMUT_REQUIRE((mp.has_value() && ReadPropertyUInt16(*init, *mp) == 12), "content BattleNpc init should ship the definition's resolved mp");
    BAHAMUT_REQUIRE((mpMax.has_value() && ReadPropertyUInt16(*init, *mpMax) == 12), "content BattleNpc init should ship the definition's resolved mpMax");
    BAHAMUT_REQUIRE((level.has_value() && ReadPropertyUInt16(*init, *level) == 5), "content BattleNpc init should ship the definition's real level, not the "
                                                                                   "hardcoded 1");
}

// Retail Ifrit /_init: hp[0] = hpMax[0] = 1000 while its real HP is about
// 32,000 (enter_ifrit.xiv, 1.23b, packet 220).
TEST_CASE("Per-mille battle NPC spawn init ships scaled HP", "[map][script-actor-spawn]")
{
    bahamut::map::ScriptActorSpawnDefinition actor = MakeContentBattleNpcActor(
        bahamut::map::ScriptActorBattleKind::HostileBattleNpc,
        "/Chara/Npc/Monster/Ifrit/IfritNormal");
    actor.hp         = 16000;
    actor.hpMax      = 32000;
    actor.mp         = 4400;
    actor.mpMax      = 4400;
    actor.hpPerMille = true;
    bahamut::map::ScriptActorSpawnPlan plan =
        bahamut::map::BuildScriptActorInitPlan(actor);
    const bahamut::protocol::SubPacket* init = plan.Succeeded() ? FindInitPacket(plan) : nullptr;
    BAHAMUT_REQUIRE(init != nullptr, "per-mille content npc init plan should succeed");

    std::optional<PropertyView> hp    = FindProperty(*init, "charaWork.parameterSave.hp[0]");
    std::optional<PropertyView> hpMax = FindProperty(*init, "charaWork.parameterSave.hpMax[0]");
    std::optional<PropertyView> mp    = FindProperty(*init, "charaWork.parameterSave.mp");

    BAHAMUT_REQUIRE((hp.has_value() && ReadPropertyUInt16(*init, *hp) == 500), "a per-mille BattleNpc should ship hp in tenths of a percent");
    BAHAMUT_REQUIRE((hpMax.has_value() && ReadPropertyUInt16(*init, *hpMax) == 1000), "a per-mille BattleNpc should ship hpMax 1000");
    BAHAMUT_REQUIRE((mp.has_value() && ReadPropertyUInt16(*init, *mp) == 4400), "a per-mille BattleNpc should keep its real mp");
}

// Retail Gridania opening /_init: the wolves ship potencial -1.0, which the
// client reads as notorious and shows '??' for the level.
TEST_CASE("Battle NPC spawn init ships potencial", "[map][script-actor-spawn]")
{
    bahamut::map::ScriptActorSpawnDefinition actor = MakeContentBattleNpcActor(
        bahamut::map::ScriptActorBattleKind::HostileBattleNpc,
        "/Chara/Npc/Monster/Wolf/WolfStandard");
    const auto readPotencial = [](const bahamut::map::ScriptActorSpawnDefinition& spawn) -> std::optional<float>
    {
        bahamut::map::ScriptActorSpawnPlan  plan = bahamut::map::BuildScriptActorInitPlan(spawn);
        const bahamut::protocol::SubPacket* init = plan.Succeeded() ? FindInitPacket(plan) : nullptr;
        if (init == nullptr)
        {
            return std::nullopt;
        }
        std::optional<PropertyView> view = FindProperty(*init, "charaWork.battleSave.potencial");
        if (!view.has_value())
        {
            return std::nullopt;
        }
        float value = 0.0F;
        std::memcpy(&value, init->payload.data() + view->valueOffset, sizeof(value));
        return value;
    };

    const std::optional<float> defaultValue = readPotencial(actor);
    actor.potencial                         = -1.0F;
    const std::optional<float> notorious    = readPotencial(actor);
    BAHAMUT_REQUIRE((defaultValue.has_value() && *defaultValue == 1.0F), "a BattleNpc should ship potencial 1.0 by default");
    BAHAMUT_REQUIRE((notorious.has_value() && *notorious == -1.0F), "a BattleNpc should ship its definition's potencial");
}

bahamut::map::CharacterAppearance MakeAppearance()
{
    bahamut::map::CharacterAppearance appearance;
    appearance.baseId        = 8;
    appearance.modelId       = 8;
    appearance.appearanceIds = {
        2, 9454603, 8192, 4096, 113, 331351046, 0, 0, 0, 0, 0, 0, 0, 4387, 5347, 1024, 5443, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
    };
    return appearance;
}

bahamut::map::ScriptActorSpawnDefinition MakeOpeningYshActor()
{
    bahamut::map::ScriptActorSpawnDefinition actor;
    actor.actorNumber                                  = 18;
    actor.actorId                                      = bahamut::map::MakeNpcActorId(193, actor.actorNumber);
    actor.actorClassId                                 = 2290001;
    actor.propertyFlags                                = 23;
    actor.uniqueId                                     = "Opening_Yshtola";
    actor.zoneId                                       = 193;
    actor.zoneName                                     = "ocn0Battle02";
    actor.classPath                                    = "/Chara/Npc/Monster/Fighter/FighterAllyOpeningHealer";
    actor.className                                    = bahamut::map::BuildScriptActorClassName(actor.classPath);
    actor.position                                     = { -8.000, 16.350, 6.000, 0.500 };
    actor.displayNameId                                = 1900006;
    actor.appearance                                   = MakeAppearance();
    const std::vector<std::uint8_t> sourceReturnParams = {
        0x03, 0x03, 0x00, 0x00, 0x00, 0x00, 0x0A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x03, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00
    };
    actor.encodedInitParams = bahamut::map::BuildScriptActorInitParams(
        actor.classPath,
        actor.actorClassId,
        sourceReturnParams);
    return actor;
}

void AppendTestLuaInt32(std::vector<std::uint8_t>& bytes, std::int32_t value)
{
    bytes.push_back(0x00);
    bytes.push_back(static_cast<std::uint8_t>((static_cast<std::uint32_t>(value) >> 24) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>((static_cast<std::uint32_t>(value) >> 16) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>((static_cast<std::uint32_t>(value) >> 8) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>(static_cast<std::uint32_t>(value) & 0xFF));
}

std::vector<std::uint8_t> MakeDoorStandardInitReturnParams(
    std::uint32_t layout,
    std::uint32_t instance)
{
    std::vector<std::uint8_t> params;
    params.push_back(0x04);
    params.push_back(0x04);
    AppendTestLuaInt32(params, 0);
    AppendTestLuaInt32(params, 0);
    AppendTestLuaInt32(params, static_cast<std::int32_t>(layout));
    AppendTestLuaInt32(params, static_cast<std::int32_t>(instance));
    return params;
}

bahamut::map::ScriptActorSpawnDefinition MakeUldahDoorActor()
{
    constexpr std::uint32_t kDoorLayout   = 0x1A5;
    constexpr std::uint32_t kDoorInstance = 2829;

    bahamut::map::ScriptActorSpawnDefinition actor;
    actor.actorNumber         = 13;
    actor.actorId             = bahamut::map::MakeNpcActorId(184, actor.actorNumber);
    actor.actorClassId        = 5900004;
    actor.propertyFlags       = 1;
    actor.uniqueId            = "Door1";
    actor.zoneId              = 184;
    actor.zoneName            = "wil0Battle01";
    actor.classPath           = "/Chara/Npc/MapObj/DoorStandard";
    actor.className           = bahamut::map::BuildScriptActorClassName(actor.classPath);
    actor.position            = { -14.000, 196.000, 112.000, 0.000 };
    actor.displayNameId       = 0;
    actor.mapObjectProperties = bahamut::map::ScriptActorMapObjectProperties{
        kDoorLayout,
        kDoorInstance
    };
    actor.encodedInitParams = bahamut::map::BuildScriptActorInitParams(
        actor.classPath,
        actor.actorClassId,
        MakeDoorStandardInitReturnParams(kDoorLayout, kDoorInstance));
    return actor;
}

std::vector<std::uint8_t> MakeDoorServerInitReturnParams(
    std::uint32_t layout,
    std::uint32_t instance)
{
    std::vector<std::uint8_t> params;
    params.push_back(0x04);
    params.push_back(0x04);
    AppendTestLuaInt32(params, 0);
    AppendTestLuaInt32(params, 0);
    AppendTestLuaInt32(params, static_cast<std::int32_t>(layout));
    AppendTestLuaInt32(params, static_cast<std::int32_t>(instance));
    params.push_back(0x03);
    return params;
}

bahamut::map::ScriptActorSpawnDefinition MakeDoorServerActor()
{
    constexpr std::uint32_t kDoorLayout   = 116;
    constexpr std::uint32_t kDoorInstance = 1333;

    bahamut::map::ScriptActorSpawnDefinition actor;
    actor.actorNumber         = 5;
    actor.actorId             = bahamut::map::MakeNpcActorId(137, actor.actorNumber);
    actor.actorClassId        = 5900015;
    actor.propertyFlags       = 1;
    actor.uniqueId            = "Seadun6_Door_Centralfurnaces";
    actor.zoneId              = 137;
    actor.zoneName            = "sea0Dungeon06";
    actor.classPath           = "/Chara/Npc/MapObj/DoorServer";
    actor.className           = bahamut::map::BuildScriptActorClassName(actor.classPath);
    actor.position            = { 79.800, -12.200, -2949.800, 0.000 };
    actor.displayNameId       = 0;
    actor.mapObjectProperties = bahamut::map::ScriptActorMapObjectProperties{
        kDoorLayout,
        kDoorInstance
    };
    actor.encodedInitParams = bahamut::map::BuildScriptActorInitParams(
        actor.classPath,
        actor.actorClassId,
        MakeDoorServerInitReturnParams(kDoorLayout, kDoorInstance));
    return actor;
}

TEST_CASE("Script actor name uses abbreviations", "[map][script-actor-spawn]")
{
    const std::string actorName = bahamut::map::BuildScriptActorName(
        "FighterAllyOpeningHealer",
        "ocn0Battle02",
        18,
        193);

    BAHAMUT_REQUIRE(actorName == "fighterAlly_ocn0Btl02_0i@0C100", "script actor name should match abbreviation and base63 shape");
}

TEST_CASE("Script actor init params prefix return values", "[map][script-actor-spawn]")
{
    const std::vector<std::uint8_t> sourceReturnParams = { 0x03, 0x04 };
    std::vector<std::uint8_t>       params             = bahamut::map::BuildScriptActorInitParams(
        "/Chara/Npc/Monster/Fighter/FighterAllyOpeningHealer",
        2290001,
        sourceReturnParams);

    BAHAMUT_REQUIRE(!params.empty(), "script actor init params should build");
    BAHAMUT_REQUIRE(params.front() == 0x02, "script actor init params should start with class path string");
    BAHAMUT_REQUIRE(PayloadMatchesString(params, 1, "/chara/npc/monster/fighter/FighterAllyOpeningHealer"), "script actor init params should use client class path");
    BAHAMUT_REQUIRE(params[params.size() - 3] == 0x03, "script actor init params should retain first source return value");
    BAHAMUT_REQUIRE(params[params.size() - 2] == 0x04, "script actor init params should retain second source return value");
    BAHAMUT_REQUIRE(params.back() == bahamut::protocol::game::support::LUA_PARAM_END, "script actor init params should end with Lua terminator");
}

TEST_CASE("Script actor spawn plan mirrors NPC order", "[map][script-actor-spawn]")
{
    bahamut::map::ScriptActorSpawnDefinition actor = MakeOpeningYshActor();
    bahamut::map::ScriptActorSpawnPlan       plan =
        bahamut::map::BuildScriptActorSpawnPlan(actor);
    BAHAMUT_REQUIRE(plan.Succeeded(), "script actor spawn plan should succeed");
    BAHAMUT_REQUIRE(plan.entries.size() == 12, "script actor spawn should include NPC packet family");

    bahamut::protocol::ByteReader positionReader(plan.entries[2].packet->payload);
    std::optional<std::uint32_t>  leadingZero  = positionReader.ReadUInt32();
    std::optional<std::uint32_t>  actorIdField = positionReader.ReadUInt32();

    BAHAMUT_REQUIRE(plan.entries[0].kind == bahamut::map::ScriptActorSpawnEntryKind::AddActorPacket, "script actor spawn should start with AddActor");
    BAHAMUT_REQUIRE((plan.entries[0].HasPacket() && HasOpcode(*plan.entries[0].packet, bahamut::protocol::MapServerOpcode::AddActor)), "script actor spawn should build AddActor");
    BAHAMUT_REQUIRE((plan.entries[1].HasPacket() && HasOpcode(*plan.entries[1].packet, bahamut::protocol::MapServerOpcode::SetActorSpeed)), "script actor spawn should send speed after AddActor");
    BAHAMUT_REQUIRE((plan.entries[2].HasPacket() && HasOpcode(*plan.entries[2].packet, bahamut::protocol::MapServerOpcode::SetActorPosition)), "script actor spawn should send position");
    BAHAMUT_REQUIRE((leadingZero.has_value() && *leadingZero == 0), "script actor position packet should keep leading zero");
    BAHAMUT_REQUIRE((actorIdField.has_value() && *actorIdField == actor.actorId), "script actor position packet should identify the spawned actor");
    BAHAMUT_REQUIRE((plan.entries[4].HasPacket() && HasOpcode(*plan.entries[4].packet, bahamut::protocol::MapServerOpcode::SetActorAppearance)), "script actor spawn should send appearance");
    BAHAMUT_REQUIRE((plan.entries[5].HasPacket() && HasOpcode(*plan.entries[5].packet, bahamut::protocol::MapServerOpcode::SetDisplayName)), "script actor spawn should send display name");
    BAHAMUT_REQUIRE((plan.entries[11].HasPacket() && HasOpcode(*plan.entries[11].packet, bahamut::protocol::MapServerOpcode::ActorInstantiate)), "script actor spawn should finish with ActorInstantiate");
    BAHAMUT_REQUIRE(PayloadMatchesString(*plan.entries[11].packet, 4, "fighterAlly_ocn0Btl02_0i@0C100"), "script actor ActorInstantiate should use generated actor name");
}

TEST_CASE("Script actor spawn repeats the position as a stationary move", "[map][script-actor-spawn]")
{
    const bahamut::map::ScriptActorSpawnPlan plan =
        bahamut::map::BuildScriptActorSpawnPlan(MakeOpeningYshActor());
    BAHAMUT_REQUIRE(plan.Succeeded(), "script actor spawn plan should succeed");
    BAHAMUT_REQUIRE((plan.entries.size() > 3 && plan.entries[3].kind == bahamut::map::ScriptActorSpawnEntryKind::MoveActorToPositionPacket), "0x00CF should follow 0x00CE");
    BAHAMUT_REQUIRE((plan.entries[2].HasPacket() && plan.entries[3].HasPacket() && HasOpcode(*plan.entries[3].packet, bahamut::protocol::MapServerOpcode::MoveActorToPosition)), "the repeated position should be a MoveActorToPosition packet");

    const std::vector<std::uint8_t>& position  = plan.entries[2].packet->payload;
    const std::vector<std::uint8_t>& moveBytes = plan.entries[3].packet->payload;
    BAHAMUT_REQUIRE((position.size() >= 0x18 && moveBytes.size() >= 0x1A), "position and move payloads should reach the move state");
    BAHAMUT_REQUIRE(std::equal(position.begin() + 8, position.begin() + 0x18, moveBytes.begin() + 8), "the move should carry the spawn coordinates and rotation");
    BAHAMUT_REQUIRE((moveBytes[0x18] == 0 && moveBytes[0x19] == 0), "the spawn move state should be stationary");
}

TEST_CASE("Script actor spawn lists retail speed slot counts", "[map][script-actor-spawn]")
{
    const auto slotCount = [](const char* classPath)
    {
        bahamut::map::ScriptActorSpawnDefinition actor = MakeOpeningYshActor();
        actor.classPath                                = classPath;
        const auto plan                                = bahamut::map::BuildScriptActorSpawnPlan(actor);
        BAHAMUT_REQUIRE(plan.Succeeded(), "script actor spawn plan should succeed");
        bahamut::protocol::ByteReader reader(std::span<const std::uint8_t>(plan.entries[1].packet->payload).subspan(0x80));
        return reader.ReadUInt32().value_or(0U);
    };

    BAHAMUT_REQUIRE(slotCount("/Chara/Npc/Monster/Rodent/HareStandard") == 3U, "monsters list three speed slots");
    BAHAMUT_REQUIRE(slotCount("/Chara/Npc/Object/ObjectStandard") == 3U, "objects list three speed slots");
    BAHAMUT_REQUIRE(slotCount("/Chara/Npc/MapObj/MapObjStandard") == 3U, "map objects list three speed slots");
    BAHAMUT_REQUIRE(slotCount("/Chara/Npc/Populace/PopulaceStandard") == 4U, "populace keeps four speed slots");
}

TEST_CASE("Script actor spawn projects movement speed", "[map][script-actor-spawn]")
{
    bahamut::map::ScriptActorSpawnDefinition actor = MakeOpeningYshActor();
    actor.movementSpeed                            = 8.0F;
    bahamut::map::ScriptActorSpawnPlan plan =
        bahamut::map::BuildScriptActorSpawnPlan(actor);
    BAHAMUT_REQUIRE(plan.Succeeded(), "script actor movement-speed spawn should succeed");
    BAHAMUT_REQUIRE((plan.entries.size() > 1 && plan.entries[1].HasPacket()), "script actor movement-speed spawn should include speed packet");

    bahamut::protocol::ByteReader reader(plan.entries[1].packet->payload);
    const std::optional<float>    stop = reader.ReadFloat32();
    static_cast<void>(reader.ReadUInt32());
    const std::optional<float> walk = reader.ReadFloat32();
    static_cast<void>(reader.ReadUInt32());
    const std::optional<float> run = reader.ReadFloat32();
    BAHAMUT_REQUIRE(stop == 0.0F, "movement speed 8 should keep stop 0");
    BAHAMUT_REQUIRE(walk == 3.2F, "movement speed 8 should scale walk to 3.2");
    BAHAMUT_REQUIRE(run == 8.0F, "movement speed 8 should project run 8");
}

TEST_CASE("Script actor spawn carries sub stat mode", "[map][script-actor-spawn]")
{
    bahamut::map::ScriptActorSpawnDefinition actor = MakeOpeningYshActor();
    actor.animationId                              = 0x1234;
    actor.subStatMode                              = 0x50;
    bahamut::map::ScriptActorSpawnPlan plan =
        bahamut::map::BuildScriptActorSpawnPlan(actor);
    const auto subStat = std::find_if(
        plan.entries.begin(),
        plan.entries.end(),
        [](const bahamut::map::ScriptActorSpawnEntry& entry)
        {
            return entry.kind == bahamut::map::ScriptActorSpawnEntryKind::SetActorSubStatPacket;
        });
    BAHAMUT_REQUIRE((plan.Succeeded() && subStat != plan.entries.end() && subStat->HasPacket() && subStat->packet->payload.size() >= 8), "script actor spawn should send SetActorSubStat");

    const std::vector<std::uint8_t>& payload = subStat->packet->payload;
    BAHAMUT_REQUIRE(payload[4] == 0x50, "script actor spawn should replay the sub-stat mode");
    BAHAMUT_REQUIRE((payload[6] == 0x34 && payload[7] == 0x12), "script actor spawn should keep the idle motion pack beside the mode");
}

TEST_CASE("Script actor map object spawn uses BG properties", "[map][script-actor-spawn]")
{
    bahamut::map::ScriptActorSpawnDefinition actor = MakeUldahDoorActor();
    bahamut::map::ScriptActorSpawnPlan       plan =
        bahamut::map::BuildScriptActorSpawnPlan(actor);
    BAHAMUT_REQUIRE(plan.Succeeded(), "map-object script actor spawn plan should succeed");
    BAHAMUT_REQUIRE(plan.entries.size() == 12, "map-object script actor spawn should keep NPC packet family");

    bahamut::protocol::ByteReader bgReader(plan.entries[4].packet->payload);
    std::optional<std::uint32_t>  instance            = bgReader.ReadUInt32();
    std::optional<std::uint32_t>  layout              = bgReader.ReadUInt32();
    const bool                    hasAppearancePacket = std::any_of(
        plan.entries.begin(),
        plan.entries.end(),
        [](const bahamut::map::ScriptActorSpawnEntry& entry)
        {
            return entry.HasPacket() && HasOpcode(
                                            *entry.packet,
                                            bahamut::protocol::MapServerOpcode::SetActorAppearance);
        });

    BAHAMUT_REQUIRE(plan.entries[4].kind == bahamut::map::ScriptActorSpawnEntryKind::SetActorBGPropertiesPacket, "map-object script actor should use SetActorBGProperties slot");
    BAHAMUT_REQUIRE((plan.entries[4].HasPacket() && HasOpcode(*plan.entries[4].packet, bahamut::protocol::MapServerOpcode::SetActorBGProperties)), "map-object script actor should send SetActorBGProperties");
    BAHAMUT_REQUIRE((instance.has_value() && *instance == 2829), "map-object BG properties should write instance first");
    BAHAMUT_REQUIRE((layout.has_value() && *layout == 0x1A5), "map-object BG properties should write layout second");
    BAHAMUT_REQUIRE(!hasAppearancePacket, "map-object script actor should not synthesize appearance packet");
}

TEST_CASE("Script actor map object spawn uses BG properties for a door server", "[map][script-actor-spawn]")
{
    bahamut::map::ScriptActorSpawnDefinition actor = MakeDoorServerActor();
    bahamut::map::ScriptActorSpawnPlan       plan =
        bahamut::map::BuildScriptActorSpawnPlan(actor);
    BAHAMUT_REQUIRE(plan.Succeeded(), "door server spawn plan should succeed");
    BAHAMUT_REQUIRE(plan.entries.size() == 12, "door server spawn should keep NPC packet family");

    bahamut::protocol::ByteReader bgReader(plan.entries[4].packet->payload);
    std::optional<std::uint32_t>  instance            = bgReader.ReadUInt32();
    std::optional<std::uint32_t>  layout              = bgReader.ReadUInt32();
    const bool                    hasAppearancePacket = std::any_of(
        plan.entries.begin(),
        plan.entries.end(),
        [](const bahamut::map::ScriptActorSpawnEntry& entry)
        {
            return entry.HasPacket() && HasOpcode(
                                            *entry.packet,
                                            bahamut::protocol::MapServerOpcode::SetActorAppearance);
        });

    BAHAMUT_REQUIRE(plan.entries[4].kind == bahamut::map::ScriptActorSpawnEntryKind::SetActorBGPropertiesPacket, "door server should use SetActorBGProperties slot");
    BAHAMUT_REQUIRE((plan.entries[4].HasPacket() && HasOpcode(*plan.entries[4].packet, bahamut::protocol::MapServerOpcode::SetActorBGProperties)), "door server should send SetActorBGProperties");
    BAHAMUT_REQUIRE((instance.has_value() && *instance == 1333), "door server BG properties should write instance first");
    BAHAMUT_REQUIRE((layout.has_value() && *layout == 116), "door server BG properties should write layout second");
    BAHAMUT_REQUIRE(!hasAppearancePacket, "door server should not synthesize appearance packet");
}

TEST_CASE("Script actor spawn and init plan appends the login replay tail", "[map][script-actor-spawn]")
{
    bahamut::map::ActorEventConditions conditions;
    conditions.noticeEventConditions.push_back({ 0, 1, "noticeEvent" });

    bahamut::map::ScriptActorSpawnDefinition actor = MakeOpeningYshActor();
    actor.eventConditions                          = conditions;
    bahamut::map::ScriptActorSpawnPlan plan =
        bahamut::map::BuildScriptActorSpawnAndInitPlan(actor);
    BAHAMUT_REQUIRE(plan.Succeeded(), "script actor spawn/init plan should succeed");
    BAHAMUT_REQUIRE(plan.entries.size() == 15, "script actor spawn/init plan should append init and event status packets");

    BAHAMUT_REQUIRE(plan.entries[1].kind == bahamut::map::ScriptActorSpawnEntryKind::ActorEventConditionPacket, "script actor spawn/init should keep event condition inside spawn block");
    BAHAMUT_REQUIRE(plan.entries[13].kind == bahamut::map::ScriptActorSpawnEntryKind::SetActorPropertyInitPacket, "script actor spawn/init should append init properties after spawn");
    BAHAMUT_REQUIRE((plan.entries[13].HasPacket() && HasOpcode(*plan.entries[13].packet, bahamut::protocol::MapServerOpcode::SetActorProperty)), "script actor init should build SetActorProperty");
    BAHAMUT_REQUIRE(PayloadContainsString(*plan.entries[13].packet, "/_init"), "script actor init should target init lane");
    BAHAMUT_REQUIRE(plan.entries[14].kind == bahamut::map::ScriptActorSpawnEntryKind::ActorEventStatusPacket, "script actor spawn/init should append event status after init");
    BAHAMUT_REQUIRE((plan.entries[14].HasPacket() && HasOpcode(*plan.entries[14].packet, bahamut::protocol::MapServerOpcode::SetEventStatus)), "script actor event status should build SetEventStatus");
    BAHAMUT_REQUIRE(PayloadMatchesString(*plan.entries[14].packet, 5, "noticeEvent"), "script actor event status should preserve condition name");
}

TEST_CASE("Script actor init projects push commands", "[map][script-actor-spawn]")
{
    auto actor                = MakeOpeningYshActor();
    actor.pushCommand         = 10002;
    actor.pushCommandSub      = 54321;
    actor.pushCommandPriority = 8;
    bahamut::map::ActorEventConditions conditions;
    conditions.noticeEventConditions.push_back({ 4, 0, "pushCommand" });
    conditions.pushWithCircleEventConditions.push_back({ "pushCommandIn", 3.0F, false, true, true });
    actor.eventConditions = conditions;
    const auto  plan      = bahamut::map::BuildScriptActorSpawnAndInitPlan(actor);
    const auto* init      = FindInitPacket(plan);
    BAHAMUT_REQUIRE((plan.Succeeded() && init != nullptr), "nonzero push command should build normal init properties");
    const auto command  = FindProperty(*init, "npcWork.pushCommand");
    const auto sub      = FindProperty(*init, "npcWork.pushCommandSub");
    const auto priority = FindProperty(*init, "npcWork.pushCommandPriority");
    BAHAMUT_REQUIRE((command.has_value() && command->size == 2 && ReadPropertyUInt16(*init, *command) == 10002), "push command should be an independent UInt16 wire property");
    BAHAMUT_REQUIRE((sub.has_value() && sub->size == 4 && init->payload[sub->valueOffset] == 0x31 && init->payload[sub->valueOffset + 1] == 0xD4 && init->payload[sub->valueOffset + 2] == 0 && init->payload[sub->valueOffset + 3] == 0), "nonzero schema subcommand should widen to UInt32 on the wire");
    BAHAMUT_REQUIRE((priority.has_value() && priority->size == 1 && init->payload[priority->valueOffset] == 8), "push priority should be an independent Byte wire property");
    BAHAMUT_REQUIRE((init->header.sourceId == actor.actorId && PayloadContainsString(*init, "/_init")), "command properties should target the normal actor init lane");

    std::size_t conditionIndex   = plan.entries.size();
    std::size_t instantiateIndex = plan.entries.size();
    std::size_t initIndex        = plan.entries.size();
    std::size_t statusIndex      = plan.entries.size();
    for (std::size_t index = 0; index < plan.entries.size(); ++index)
    {
        switch (plan.entries[index].kind)
        {
            case bahamut::map::ScriptActorSpawnEntryKind::ActorEventConditionPacket:
                conditionIndex = std::min(conditionIndex, index);
                break;
            case bahamut::map::ScriptActorSpawnEntryKind::ActorInstantiatePacket:
                instantiateIndex = index;
                break;
            case bahamut::map::ScriptActorSpawnEntryKind::SetActorPropertyInitPacket:
                initIndex = index;
                break;
            case bahamut::map::ScriptActorSpawnEntryKind::ActorEventStatusPacket:
                statusIndex = std::min(statusIndex, index);
                break;
            default:
                break;
        }
    }
    BAHAMUT_REQUIRE((conditionIndex < instantiateIndex && instantiateIndex < initIndex && initIndex < statusIndex), "command projection should preserve conditions, instantiate, init and status order");

    actor.pushCommandSub      = 0;
    actor.pushCommandPriority = 0;
    const auto  noSubPlan     = bahamut::map::BuildScriptActorInitPlan(actor);
    const auto* noSubInit     = FindInitPacket(noSubPlan);
    BAHAMUT_REQUIRE((noSubPlan.Succeeded() && noSubInit != nullptr), "zero subcommand and priority should build");
    const auto zeroPriority = FindProperty(*noSubInit, "npcWork.pushCommandPriority");
    BAHAMUT_REQUIRE((FindProperty(*noSubInit, "npcWork.pushCommand").has_value() && !FindProperty(*noSubInit, "npcWork.pushCommandSub").has_value() && zeroPriority.has_value() && zeroPriority->size == 1 && noSubInit->payload[zeroPriority->valueOffset] == 0), "nonzero command should omit zero subcommand but publish zero priority");

    actor.pushCommand         = 0;
    actor.pushCommandSub      = 54321;
    actor.pushCommandPriority = 8;
    const auto  noCommandPlan = bahamut::map::BuildScriptActorInitPlan(actor);
    const auto* noCommandInit = FindInitPacket(noCommandPlan);
    BAHAMUT_REQUIRE((noCommandPlan.Succeeded() && noCommandInit != nullptr), "zero command should preserve the normal init plan");
    BAHAMUT_REQUIRE((!FindProperty(*noCommandInit, "npcWork.pushCommand").has_value() && !FindProperty(*noCommandInit, "npcWork.pushCommandSub").has_value() && !FindProperty(*noCommandInit, "npcWork.pushCommandPriority").has_value() && FindProperty(*noCommandInit, "npcWork.hateType").has_value()), "zero command should omit all command properties without losing normal init");
}

TEST_CASE("Script actor event condition keeps source talk unknowns", "[map][script-actor-spawn]")
{
    bahamut::map::ActorEventConditions conditions;
    conditions.talkEventConditions.push_back({ 1, 0, "talkDefault" });

    bahamut::map::ScriptActorSpawnDefinition actor = MakeOpeningYshActor();
    actor.eventConditions                          = conditions;
    bahamut::map::ScriptActorSpawnPlan plan =
        bahamut::map::BuildScriptActorSpawnPlan(actor);
    BAHAMUT_REQUIRE(plan.Succeeded(), "script actor spawn with source talk unknown should succeed");
    BAHAMUT_REQUIRE(plan.entries.size() == 13, "script actor spawn should include one event condition packet");

    const bahamut::protocol::SubPacket& talk = *plan.entries[1].packet;
    BAHAMUT_REQUIRE(HasOpcode(talk, bahamut::protocol::MapServerOpcode::SetTalkEventCondition), "script actor spawn should build talk event condition");
    BAHAMUT_REQUIRE(talk.payload[0] == 1, "script actor talk condition should preserve the priority byte");
    BAHAMUT_REQUIRE(PayloadMatchesString(talk, 2, "talkDefault"), "script actor talk condition should preserve condition name");
}

} // namespace

TEST_CASE("Door server init return params compose into script actor init params", "[map][script-actor-spawn]")
{
    const auto                      fragment         = bahamut::map::BuildDoorServerInitReturnParams(0x12345678, 0x10203040);
    const std::vector<std::uint8_t> expectedFragment = {
        0x04, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x12, 0x34, 0x56, 0x78, 0x00, 0x10, 0x20, 0x30, 0x40, 0x03
    };
    REQUIRE(fragment == expectedFragment);
    const auto                      composed = bahamut::map::BuildScriptActorInitParams("/A", 0x12345678, fragment);
    const std::vector<std::uint8_t> expected = {
        0x02, '/', 'A', 0x00, 0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x12, 0x34, 0x56, 0x78, 0x04, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x12, 0x34, 0x56, 0x78, 0x00, 0x10, 0x20, 0x30, 0x40, 0x03, 0x0F
    };
    CHECK(composed == expected);
}

TEST_CASE("Battle NPC init return params carry the parts exists tail", "[map][script-actor-spawn]")
{
    using bahamut::map::BuildBattleNpcInitReturnParams;
    using bahamut::map::PartsForRace;

    struct MaskReset
    {
        ~MaskReset()
        {
            bahamut::map::SetRacePartMasks({});
        }
    } reset;

    bahamut::map::SetRacePartMasks(
        bahamut::map::DecodeRacePartMasks(bahamut::map::data::ReadFile("data/mob_race_parts.yaml")));

    const auto expectedTail = [](const std::array<bool, 8>& exists, std::uint8_t aggro = 0)
    {
        std::vector<std::uint8_t> bytes = {
            0x03, 0x03, 0x00, 0x00, 0x00, 0x00, 0x0A, 0x00, 0x00, 0x00, 0x00, aggro, 0x00, 0x00, 0x00, 0x00, 0x01
        };
        for (const bool value : exists)
        {
            bytes.push_back(value ? 0x03 : 0x04);
        }
        bytes.insert(bytes.end(), { 0x00, 0x00, 0x00, 0x00, 0x00 });
        return bytes;
    };

    // Flytrap and Wolf break at the head, Dodo at head and legs, Salamander at both
    // Other sides; Ogre and Coeurl are not listed and have the body only.
    CHECK(BuildBattleNpcInitReturnParams(PartsForRace(1027U), false) ==
          expectedTail({ true, false, false, false, true, false, false, false }));
    CHECK(BuildBattleNpcInitReturnParams(PartsForRace(1014U), false) ==
          expectedTail({ true, false, false, false, true, false, false, false }));
    CHECK(BuildBattleNpcInitReturnParams(PartsForRace(1036U), false) ==
          expectedTail({ true, false, false, true, true, false, false, false }));
    CHECK(BuildBattleNpcInitReturnParams(PartsForRace(1013U), false) ==
          expectedTail({ true, false, false, false, false, true, true, false }));
    CHECK(BuildBattleNpcInitReturnParams(PartsForRace(1025U), false) ==
          expectedTail({ true, false, false, false, false, false, false, false }));
    CHECK(BuildBattleNpcInitReturnParams(PartsForRace(1032U), false) ==
          expectedTail({ true, false, false, false, false, false, false, false }));

    // An active mob carries the retail aggro value 2 that selects the red icon.
    CHECK(BuildBattleNpcInitReturnParams(PartsForRace(1014U), true) ==
          expectedTail({ true, false, false, false, true, false, false, false }, 0x02));

    // Non-mob battle NPCs keep the single activeTarget boolean.
    CHECK(bahamut::map::BuildOpeningNpcInitReturnParams(true) ==
          expectedTail({ true, false, false, false, false, false, false, false }));
    CHECK(bahamut::map::BuildOpeningNpcInitReturnParams(false) ==
          expectedTail({ false, false, false, false, false, false, false, false }));
}

// Speeds: xivl-decomp:config/monster_movement_speeds.json
TEST_CASE("Script actor spawn sends the monster class speed list", "[map][script-actor-spawn]")
{
    bahamut::map::SetMonsterSpeeds(bahamut::map::DecodeMonsterSpeeds(bahamut::map::data::ReadFile("data/monster_speeds.yaml")));

    const auto speeds = [](std::uint32_t actorClassId, std::optional<float> authoredRun)
    {
        bahamut::map::ScriptActorSpawnDefinition actor = MakeOpeningYshActor();
        actor.actorClassId                             = actorClassId;
        actor.movementSpeed                            = authoredRun;
        const auto plan                                = bahamut::map::BuildScriptActorSpawnPlan(actor);
        BAHAMUT_REQUIRE(plan.Succeeded(), "script actor spawn plan should succeed");
        bahamut::protocol::ByteReader reader(plan.entries[1].packet->payload);
        std::array<float, 3>          result{};
        for (float& slot : result)
        {
            slot = reader.ReadFloat32().value_or(-1.0F);
            static_cast<void>(reader.ReadUInt32());
        }
        return result;
    };

    CHECK(speeds(2104009U, std::nullopt) == std::array<float, 3>{ 0.0F, 1.2F, 3.7F });
    CHECK(speeds(2104009U, 7.4F) == std::array<float, 3>{ 0.0F, 2.4F, 7.4F });
    CHECK(speeds(2104009U, 0.0F) == std::array<float, 3>{ 0.0F, 0.0F, 0.0F });
    CHECK(speeds(2290001U, std::nullopt) == std::array<float, 3>{ 0.0F, 2.0F, 5.0F });
}

TEST_CASE("An airborne class keeps one of its captured hover heights", "[map][script-actor-spawn]")
{
    bahamut::map::SetMonsterSpeeds(bahamut::map::DecodeMonsterSpeeds(bahamut::map::data::ReadFile("data/monster_speeds.yaml")));
    for (std::uint32_t actorId = 0x400; actorId < 0x410; ++actorId)
    {
        const float height = bahamut::map::ResolveActorHoverHeight(2104102, actorId);
        CHECK((height == 1.3F || height == 1.5F || height == 1.6F));
        CHECK(bahamut::map::ResolveActorHoverHeight(2104102, actorId) == height);
    }
    CHECK(bahamut::map::ResolveActorHoverHeight(2104006, 0x400) == 0.0F);
    CHECK(bahamut::map::ResolveActorHoverHeight(0, 0x400) == 0.0F);

    bahamut::map::ScriptActorSpawnDefinition actor = MakeOpeningYshActor();
    actor.actorClassId                             = 2104102;
    const auto plan                                = bahamut::map::BuildScriptActorSpawnPlan(actor);
    REQUIRE(plan.Succeeded());
    const auto move = std::find_if(plan.entries.begin(), plan.entries.end(), [](const auto& entry)
                                   {
                                       return entry.kind == bahamut::map::ScriptActorSpawnEntryKind::MoveActorToPositionPacket;
                                   });
    REQUIRE(move != plan.entries.end());
    bahamut::protocol::ByteReader reader(std::span{ move->packet->payload }.subspan(0x24));
    CHECK(reader.ReadFloat32().value_or(0.0F) == bahamut::map::ResolveActorHoverHeight(2104102, actor.actorId));
}
