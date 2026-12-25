#include "harness/require.h"
#include "harness/starter_actions.h"
// map_runtime.h must precede the Lua fixture header, whose dependency chain
// reaches <windows.h> and its SendMessage macro.
#include "map_runtime_tests_common.h"

#include "map_lua_runtime_tests_common.h"

// The helpers defined in this file are used by this domain only, so they
// carry internal linkage; anything a second domain needs lives in
// map_runtime_tests_common.h instead of being copied here.

struct SavedNpcLinkshellChatCall
{
    std::uint32_t characterId    = 0;
    std::uint16_t npcLinkshellId = 0;
    bool          isCalling      = false;
    bool          isExtra        = false;
};

static std::vector<SavedNpcLinkshellChatCall> SavedNpcLinkshellChatCalls(
    const bahamut::tests::harness::CharacterInterfaceDatabase& dbInterface)
{
    std::vector<SavedNpcLinkshellChatCall> calls;
    for (const auto& call : dbInterface.callsMatching(bahamut::map::kSaveCharacterNpcLinkshellSql))
    {
        SavedNpcLinkshellChatCall entry;
        entry.characterId    = ParamAs<std::uint32_t>(call.params.at(0));
        entry.npcLinkshellId = ParamAs<std::uint16_t>(call.params.at(1));
        entry.isCalling      = ParamAs<bool>(call.params.at(2));
        entry.isExtra        = ParamAs<bool>(call.params.at(3));
        calls.push_back(entry);
    }
    return calls;
}

struct SavedIssuedChocoboCall
{
    std::uint32_t characterId  = 0;
    std::uint8_t  appearanceId = 0;
    std::string   name;
};

static std::vector<SavedIssuedChocoboCall> SavedIssuedChocoboCalls(
    const bahamut::tests::harness::CharacterInterfaceDatabase& dbInterface)
{
    std::vector<SavedIssuedChocoboCall> calls;
    for (const auto& call : dbInterface.callsMatching(bahamut::map::kGrantChocoboSql))
    {
        SavedIssuedChocoboCall entry;
        entry.characterId  = ParamAs<std::uint32_t>(call.params.at(0));
        entry.appearanceId = ParamAs<std::uint8_t>(call.params.at(2));
        entry.name         = ParamAs<std::string>(call.params.at(3));
        calls.push_back(entry);
    }
    return calls;
}

struct SavedChangedChocoboAppearanceCall
{
    std::uint32_t characterId  = 0;
    std::uint8_t  appearanceId = 0;
};

static std::vector<SavedChangedChocoboAppearanceCall> SavedChangedChocoboAppearanceCalls(
    const bahamut::tests::harness::CharacterInterfaceDatabase& dbInterface)
{
    std::vector<SavedChangedChocoboAppearanceCall> calls;
    for (const auto& call : dbInterface.callsMatching(bahamut::map::kSetChocoboAppearanceSql))
    {
        SavedChangedChocoboAppearanceCall entry;
        entry.appearanceId = ParamAs<std::uint8_t>(call.params.at(0));
        entry.characterId  = ParamAs<std::uint32_t>(call.params.at(1));
        calls.push_back(entry);
    }
    return calls;
}

struct SavedSetCompanionCall
{
    std::uint32_t characterId = 0;
    std::uint8_t  skin        = 0;
    std::uint8_t  personality = 0;
    std::int16_t  coordinate  = 0;
    std::string   nickname;
};

static std::vector<SavedSetCompanionCall> SavedSetCompanionCalls(
    const bahamut::tests::harness::CharacterInterfaceDatabase& dbInterface)
{
    std::vector<SavedSetCompanionCall> calls;
    for (const auto& call : dbInterface.callsMatching(bahamut::map::kSaveCharacterCompanionSql))
    {
        SavedSetCompanionCall entry;
        entry.characterId = ParamAs<std::uint32_t>(call.params.at(0));
        entry.skin        = ParamAs<std::uint8_t>(call.params.at(1));
        entry.personality = ParamAs<std::uint8_t>(call.params.at(2));
        entry.coordinate  = ParamAs<std::int16_t>(call.params.at(3));
        entry.nickname    = ParamAs<std::string>(call.params.at(4));
        calls.push_back(entry);
    }
    return calls;
}

static void ExpectNpcLinkshellChatPacket(
    const bahamut::protocol::SubPacket& packet,
    std::uint32_t                       actorId,
    std::uint16_t                       npcLinkshellId,
    bool                                isCalling,
    bool                                isExtra,
    std::string_view                    messagePrefix)
{
    const std::string message(messagePrefix);
    const std::string extraName =
        "playerWork.npcLinkshellChatExtra[" + std::to_string(npcLinkshellId) + "]";
    const std::string callingName =
        "playerWork.npcLinkshellChatCalling[" + std::to_string(npcLinkshellId) + "]";
    std::optional<PropertyView> extra   = FindProperty(packet, extraName);
    std::optional<PropertyView> calling = FindProperty(packet, callingName);

    BAHAMUT_REQUIRE(HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorProperty), message + " should use SetActorProperty");
    BAHAMUT_REQUIRE(packet.header.sourceId == actorId, message + " should use player actor source");
    BAHAMUT_REQUIRE(extra.has_value(), message + " should include npc linkshell extra property");
    BAHAMUT_REQUIRE(extra->size == 1, message + " should write byte extra property");
    BAHAMUT_REQUIRE(ReadUInt8At(packet.payload, extra->valueOffset) == (isExtra ? 1 : 0), message + " should write extra flag");
    BAHAMUT_REQUIRE(calling.has_value(), message + " should include npc linkshell calling property");
    BAHAMUT_REQUIRE(calling->size == 1, message + " should write byte calling property");
    BAHAMUT_REQUIRE(ReadUInt8At(packet.payload, calling->valueOffset) == (isCalling ? 1 : 0), message + " should write calling flag");
    BAHAMUT_REQUIRE(PayloadMatchesString(packet, calling->valueOffset + calling->size + 1, "playerWork/npcLinkshellChat"), message + " should target npc linkshell playerWork");
}

TEST_CASE("Login runtime routes a Lua actor quest graphic action", "[map][map-runtime-actor-presentation]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction questGraphic;
    questGraphic.kind         = bahamut::map::MapLuaRuntimeActionKind::SetActorQuestGraphic;
    questGraphic.actorId      = 0x44D00001;
    questGraphic.questGraphic = bahamut::protocol::map::kSetActorQuestGraphicQuest;
    luaRuntime.runtimeActions = { questGraphic };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua quest graphic setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua quest graphic stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);

    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua quest graphic stream should process");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "login Lua quest graphic should send one client packet");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::SetActorQuestGraphic), "login Lua quest graphic should route SetActorQuestGraphic");
    BAHAMUT_REQUIRE(result.clientSends[0].header.sourceId == 0x44D00001, "login Lua quest graphic should use script actor source");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x00) == bahamut::protocol::map::kSetActorQuestGraphicQuest, "login Lua quest graphic should preserve graphic code");
}

TEST_CASE("Map runtime sets an actor quest graphic", "[map][map-runtime-actor-presentation]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.SetActorQuestGraphic(
            0x100,
            0x300,
            bahamut::protocol::map::kSetActorQuestGraphicQuestImportant);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime actor quest graphic should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "runtime actor quest graphic should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::SetActorQuestGraphic), "runtime actor quest graphic should send SetActorQuestGraphic");
    BAHAMUT_REQUIRE(result.clientSends[0].header.sourceId == 0x300, "runtime actor quest graphic should write source actor");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x00) == bahamut::protocol::map::kSetActorQuestGraphicQuestImportant, "runtime actor quest graphic should write graphic number");
}

TEST_CASE("Map runtime rejects an actor quest graphic without a target", "[map][map-runtime-actor-presentation]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.SetActorQuestGraphic(
            0x100,
            0,
            bahamut::protocol::map::kSetActorQuestGraphicQuestImportant);

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime actor quest graphic should reject missing actor");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::MissingEventTarget, "runtime actor quest graphic should report missing target");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime actor quest graphic should not send without actor");
}

TEST_CASE("Map runtime sets an actor icon", "[map][map-runtime-actor-presentation]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.ChangeActorExtraStat(
            0x100,
            0x300,
            bahamut::protocol::map::kSetActorIconAfk);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime actor icon should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "runtime actor icon should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::SetActorIcon), "runtime actor icon should send ChangeActorExtraStat");
    BAHAMUT_REQUIRE(result.clientSends[0].header.sourceId == 0x300, "runtime actor icon should write source actor");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x00) == bahamut::protocol::map::kSetActorIconAfk, "runtime actor icon should write icon code");
}

TEST_CASE("Map runtime rejects an actor icon without a target", "[map][map-runtime-actor-presentation]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.ChangeActorExtraStat(
            0x100,
            0,
            bahamut::protocol::map::kSetActorIconAfk);

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime actor icon should reject missing actor");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::MissingEventTarget, "runtime actor icon should report missing target");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime actor icon should not send without actor");
}

TEST_CASE("Map runtime sets an actor name", "[map][map-runtime-actor-presentation]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.SetDisplayName(
            0x100,
            0x300,
            bahamut::protocol::map::kSetDisplayNameInvalidDisplayNameId,
            "Aldric");

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime actor name should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "runtime actor name should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::SetDisplayName), "runtime actor name should send SetDisplayName");
    BAHAMUT_REQUIRE(result.clientSends[0].header.sourceId == 0x300, "runtime actor name should write source actor");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x00) == bahamut::protocol::map::kSetDisplayNameInvalidDisplayNameId, "runtime actor name should write display name id");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.clientSends[0], 0x04, "Aldric"), "runtime actor name should write custom name");
}

TEST_CASE("Map runtime rejects an actor name without a target", "[map][map-runtime-actor-presentation]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.SetDisplayName(
            0x100,
            0,
            bahamut::protocol::map::kSetDisplayNameInvalidDisplayNameId,
            "Aldric");

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime actor name should reject missing actor");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::MissingEventTarget, "runtime actor name should report missing target");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime actor name should not send without actor");
}

TEST_CASE("Map runtime sets actor appearance", "[map][map-runtime-actor-presentation]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    std::vector<std::uint32_t> appearanceIds(
        bahamut::protocol::map::kSetActorAppearanceIdCount,
        0);
    appearanceIds[0]  = 0x10;
    appearanceIds[13] = 0x20;
    appearanceIds[27] = 0x30;

    bahamut::map::EventRuntimeResult result =
        runtime.SetActorAppearance(0x100, 0x300, 0x2000, appearanceIds);
    BAHAMUT_REQUIRE(result.Succeeded(), "runtime actor appearance should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "runtime actor appearance should send one packet");

    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::SetActorAppearance), "runtime actor appearance should send SetActorAppearance");
    BAHAMUT_REQUIRE(result.clientSends[0].header.sourceId == 0x300, "runtime actor appearance should write source actor");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x00) == 0x2000, "runtime actor appearance should write model id");
    BAHAMUT_REQUIRE((ReadUInt32At(result.clientSends[0].payload, 0x04) == 0 && ReadUInt32At(result.clientSends[0].payload, 0x08) == 0x10), "runtime actor appearance should write first index-value pair");
    BAHAMUT_REQUIRE((ReadUInt32At(result.clientSends[0].payload, 0x04 + (13 * 8)) == 13 && ReadUInt32At(result.clientSends[0].payload, 0x08 + (13 * 8)) == 0x20), "runtime actor appearance should write body index-value pair");
    BAHAMUT_REQUIRE((ReadUInt32At(result.clientSends[0].payload, 0x04 + (27 * 8)) == 27 && ReadUInt32At(result.clientSends[0].payload, 0x08 + (27 * 8)) == 0x30), "runtime actor appearance should write final index-value pair");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x100) == bahamut::protocol::map::kSetActorAppearanceIdCount, "runtime actor appearance should write appearance count");
}

TEST_CASE("Map runtime rejects actor appearance with the wrong count", "[map][map-runtime-actor-presentation]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    const std::uint32_t              appearanceIds[] = { 1, 2, 3 };
    bahamut::map::EventRuntimeResult result =
        runtime.SetActorAppearance(0x100, 0x300, 0x2000, appearanceIds);

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime actor appearance should reject wrong count");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::PacketBuildFailed, "runtime actor appearance wrong count should report packet failure");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime actor appearance wrong count should not send packets");
}

TEST_CASE("Map runtime sets actor BG properties", "[map][map-runtime-actor-presentation]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.SetActorBGProperties(0x100, 0x300, 0x200, 0x400);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime actor bg properties should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "runtime actor bg properties should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::SetActorBGProperties), "runtime actor bg properties should send SetActorBGProperties");
    BAHAMUT_REQUIRE(result.clientSends[0].header.sourceId == 0x300, "runtime actor bg properties should write source actor");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x00) == 0x200, "runtime actor bg properties should write first value");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x04) == 0x400, "runtime actor bg properties should write second value");
}

TEST_CASE("Map runtime sets actor property values", "[map][map-runtime-actor-presentation]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    const bahamut::protocol::map::SetActorPropertyValue values[] = {
        bahamut::protocol::map::MakeSetActorPropertyByte(0x11223344, 0x55),
        bahamut::protocol::map::MakeSetActorPropertyUInt16(0x66778899, 0xAABB)
    };
    bahamut::map::EventRuntimeResult result =
        runtime.SetActorPropertyValues(0x100, 0x300, "/_init", values);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime actor property values should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "runtime actor property values should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::SetActorProperty), "runtime actor property values should send SetActorProperty");
    BAHAMUT_REQUIRE(result.clientSends[0].header.sourceId == 0x300, "runtime actor property values should write source actor");
    BAHAMUT_REQUIRE(result.clientSends[0].payload.size() == bahamut::protocol::map::kSetActorPropertyPayloadSize, "runtime actor property values should write payload size");
    BAHAMUT_REQUIRE(ReadUInt8At(result.clientSends[0].payload, 0x00) == 0x14, "runtime actor property values should write running byte total");
    BAHAMUT_REQUIRE(ReadUInt8At(result.clientSends[0].payload, 0x01) == 0x01, "runtime actor property values should encode byte value size");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x02) == 0x11223344, "runtime actor property values should write first property id");
    BAHAMUT_REQUIRE(ReadUInt8At(result.clientSends[0].payload, 0x06) == 0x55, "runtime actor property values should write byte value");
    BAHAMUT_REQUIRE(ReadUInt8At(result.clientSends[0].payload, 0x07) == 0x02, "runtime actor property values should encode short value size");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x08) == 0x66778899, "runtime actor property values should write second property id");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[0].payload, 0x0C) == 0xAABB, "runtime actor property values should write short value");
    BAHAMUT_REQUIRE(ReadUInt8At(result.clientSends[0].payload, 0x0E) == 0x88, "runtime actor property values should write target marker");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.clientSends[0], 0x0F, "/_init"), "runtime actor property values should write target name");
}

TEST_CASE("Map runtime sets an actor property buffer", "[map][map-runtime-actor-presentation]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    const std::uint8_t               buffer[] = { 0x10, 0x20, 0x30 };
    bahamut::map::EventRuntimeResult result =
        runtime.SetActorPropertyBuffer(
            0x100,
            0x300,
            bahamut::protocol::map::kCharaExperienceParameterName,
            0x11223344,
            buffer,
            bahamut::protocol::map::kSetActorPropertyPageFinal);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime actor property buffer should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "runtime actor property buffer should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::SetActorProperty), "runtime actor property buffer should send SetActorProperty");
    BAHAMUT_REQUIRE(result.clientSends[0].header.sourceId == 0x300, "runtime actor property buffer should write source actor");
    BAHAMUT_REQUIRE(ReadUInt8At(result.clientSends[0].payload, 0x00) == 0x17, "runtime actor property buffer should write running byte total");
    BAHAMUT_REQUIRE(ReadUInt8At(result.clientSends[0].payload, 0x01) == 0x04, "runtime actor property buffer should encode buffer length plus page");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x02) == 0x11223344, "runtime actor property buffer should write property id");
    BAHAMUT_REQUIRE((ReadUInt8At(result.clientSends[0].payload, 0x06) == 0x10 && ReadUInt8At(result.clientSends[0].payload, 0x07) == 0x20 && ReadUInt8At(result.clientSends[0].payload, 0x08) == 0x30), "runtime actor property buffer should write buffer bytes");
    BAHAMUT_REQUIRE(ReadUInt8At(result.clientSends[0].payload, 0x09) == bahamut::protocol::map::kSetActorPropertyPageFinal, "runtime actor property buffer should write page");
    BAHAMUT_REQUIRE(ReadUInt8At(result.clientSends[0].payload, 0x0A) == 0xB1, "runtime actor property buffer should write array target marker");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.clientSends[0], 0x0B, bahamut::protocol::map::kCharaExperienceParameterName), "runtime actor property buffer should write target name");
}

TEST_CASE("Map runtime rejects an actor property without an actor", "[map][map-runtime-actor-presentation]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    const bahamut::protocol::map::SetActorPropertyValue values[] = {
        bahamut::protocol::map::MakeSetActorPropertyByte(0x11223344, 0x55)
    };
    bahamut::map::EventRuntimeResult result =
        runtime.SetActorPropertyValues(0x100, 0, "/_init", values);

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime actor property should reject missing actor");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::MissingEventTarget, "runtime actor property should report missing target");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime actor property should not send without actor");
}

TEST_CASE("Map runtime sets NPC linkshell chat active", "[map][map-runtime-actor-presentation]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::EventRuntimeResult result =
        runtime.SetNpcLinkshellChat(0x100, 5, bahamut::map::kNpcLinkshellActive);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime npc linkshell active should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 2, "runtime npc linkshell active should send a property packet plus the first-possession toast");
    BAHAMUT_REQUIRE(SavedNpcLinkshellChatCalls(characterInterface.db).size() == 1, "runtime npc linkshell active should persist one row");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "runtime npc linkshell active should keep character session");
    BAHAMUT_REQUIRE(session->character->npcLinkshells.size() == 1, "runtime npc linkshell active should add one runtime row");

    const bahamut::protocol::SubPacket& toast = result.clientSends[1];

    const bahamut::map::CharacterNpcLinkshell& npcLinkshell =
        session->character->npcLinkshells.front();

    BAHAMUT_REQUIRE(HasOpcode(toast, bahamut::protocol::MapServerOpcode::GameMessageWithoutActor2), "first-possession toast should use the no-actor game message");
    BAHAMUT_REQUIRE(ReadUInt16At(toast.payload, 0x04) == 25118, "first-possession toast should carry text 25118");
    BAHAMUT_REQUIRE(ReadUInt16At(toast.payload, 0x06) == bahamut::protocol::map::kMessageTypeSystem, "first-possession toast should use the system message channel");
    BAHAMUT_REQUIRE((toast.payload[0x08] == 0x00 && ReadBigEndianUInt32At(toast.payload, 0x09) == 6), "first-possession toast should carry the 1-based linkshell id");
    BAHAMUT_REQUIRE(SavedNpcLinkshellChatCalls(characterInterface.db)[0].characterId == 0x100, "runtime npc linkshell active should save character id");
    BAHAMUT_REQUIRE(SavedNpcLinkshellChatCalls(characterInterface.db)[0].npcLinkshellId == 5, "runtime npc linkshell active should save linkshell id");
    BAHAMUT_REQUIRE(SavedNpcLinkshellChatCalls(characterInterface.db)[0].isCalling, "runtime npc linkshell active should save calling true");
    BAHAMUT_REQUIRE(!SavedNpcLinkshellChatCalls(characterInterface.db)[0].isExtra, "runtime npc linkshell active should save extra false");
    BAHAMUT_REQUIRE(npcLinkshell.npcLinkshellId == 5, "runtime npc linkshell active should update runtime id");
    BAHAMUT_REQUIRE(npcLinkshell.isCalling, "runtime npc linkshell active should update runtime calling");
    BAHAMUT_REQUIRE(!npcLinkshell.isExtra, "runtime npc linkshell active should update runtime extra");
    ExpectNpcLinkshellChatPacket(result.clientSends[0], 0x100, 5, true, false, "runtime npc linkshell active");
}

TEST_CASE("Map runtime setting NPC linkshell chat active is a no-op when unchanged", "[map][map-runtime-actor-presentation]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.npcLinkshells.push_back({ 5, true, false });
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::EventRuntimeResult result =
        runtime.SetNpcLinkshellChat(0x100, 5, bahamut::map::kNpcLinkshellActive);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime npc linkshell active noop should succeed");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime npc linkshell active noop should not send packets");
    BAHAMUT_REQUIRE(SavedNpcLinkshellChatCalls(characterInterface.db).empty(), "runtime npc linkshell active noop should not persist");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "runtime npc linkshell active noop should keep character session");
    BAHAMUT_REQUIRE(session->character->npcLinkshells.size() == 1, "runtime npc linkshell active noop should keep runtime row");
    BAHAMUT_REQUIRE(session->character->npcLinkshells[0].isCalling, "runtime npc linkshell active noop should keep calling");
    BAHAMUT_REQUIRE(!session->character->npcLinkshells[0].isExtra, "runtime npc linkshell active noop should keep extra false");
}

TEST_CASE("NPC linkshell chat alert on an owned index skips the toast", "[map][map-runtime-actor-presentation]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.npcLinkshells.push_back({ 5, true, false });
    PrimedMapRuntime          primed(std::move(character));
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.SetNpcLinkshellChat(0x100, 5, bahamut::map::kNpcLinkshellAlert);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime npc linkshell alert should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "an already-owned linkshell should send only the property packet");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::SetActorProperty), "an already-owned linkshell should not repeat the first-possession toast");
}

TEST_CASE("Map runtime clears NPC linkshell chat to gone", "[map][map-runtime-actor-presentation]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.npcLinkshells.push_back({ 5, true, true });
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::EventRuntimeResult result =
        runtime.SetNpcLinkshellChat(0x100, 5, bahamut::map::kNpcLinkshellGone);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime npc linkshell gone should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "runtime npc linkshell gone should send one property packet");
    BAHAMUT_REQUIRE(SavedNpcLinkshellChatCalls(characterInterface.db).size() == 1, "runtime npc linkshell gone should persist one row");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "runtime npc linkshell gone should keep character session");
    BAHAMUT_REQUIRE(session->character->npcLinkshells.size() == 1, "runtime npc linkshell gone should keep runtime row");

    BAHAMUT_REQUIRE(SavedNpcLinkshellChatCalls(characterInterface.db)[0].npcLinkshellId == 5, "runtime npc linkshell gone should save linkshell id");
    BAHAMUT_REQUIRE(!SavedNpcLinkshellChatCalls(characterInterface.db)[0].isCalling, "runtime npc linkshell gone should save calling false");
    BAHAMUT_REQUIRE(!SavedNpcLinkshellChatCalls(characterInterface.db)[0].isExtra, "runtime npc linkshell gone should save extra false");
    BAHAMUT_REQUIRE(!session->character->npcLinkshells[0].isCalling, "runtime npc linkshell gone should clear runtime calling");
    BAHAMUT_REQUIRE(!session->character->npcLinkshells[0].isExtra, "runtime npc linkshell gone should clear runtime extra");
    ExpectNpcLinkshellChatPacket(result.clientSends[0], 0x100, 5, false, false, "runtime npc linkshell gone");
}

TEST_CASE("Map runtime rejects NPC linkshell chat with an invalid index", "[map][map-runtime-actor-presentation]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::EventRuntimeResult result =
        runtime.SetNpcLinkshellChat(
            0x100,
            bahamut::map::kNpcLinkshellChatCount,
            bahamut::map::kNpcLinkshellActive);

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime npc linkshell invalid index should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::InvalidNpcLinkshellId, "runtime npc linkshell invalid index should report invalid id");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime npc linkshell invalid index should not send packets");
    BAHAMUT_REQUIRE(SavedNpcLinkshellChatCalls(characterInterface.db).empty(), "runtime npc linkshell invalid index should not persist");
}

TEST_CASE("Map runtime rejects NPC linkshell chat with an invalid state", "[map][map-runtime-actor-presentation]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::EventRuntimeResult result =
        runtime.SetNpcLinkshellChat(0x100, 5, 99);

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime npc linkshell invalid state should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::InvalidNpcLinkshellState, "runtime npc linkshell invalid state should report invalid state");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime npc linkshell invalid state should not send packets");
    BAHAMUT_REQUIRE(SavedNpcLinkshellChatCalls(characterInterface.db).empty(), "runtime npc linkshell invalid state should not persist");
}

TEST_CASE("Map runtime rejects NPC linkshell chat on a save failure", "[map][map-runtime-actor-presentation]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    characterInterface.db.onFailure(std::string(bahamut::map::kSaveCharacterNpcLinkshellSql), 1);
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::EventRuntimeResult result =
        runtime.SetNpcLinkshellChat(0x100, 5, bahamut::map::kNpcLinkshellActive);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime npc linkshell save failure should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::CharacterRepositoryFailed, "runtime npc linkshell save failure should report repository failure");
    BAHAMUT_REQUIRE(result.characterRepositoryError == bahamut::map::CharacterRepositoryError::QueryFailed, "runtime npc linkshell save failure should preserve repository error");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime npc linkshell save failure should not send packets");
    BAHAMUT_REQUIRE(SavedNpcLinkshellChatCalls(characterInterface.db).size() == 1, "runtime npc linkshell save failure should attempt persistence");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "runtime npc linkshell save failure should keep character session");
    BAHAMUT_REQUIRE(session->character->npcLinkshells.empty(), "runtime npc linkshell save failure should not update runtime state");
}

TEST_CASE("Map runtime sets player profile packets", "[map][map-runtime-actor-presentation]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult grandCompany =
        runtime.SetGrandCompany(0x100, 0x300, 1, 2, 3, 4);
    bahamut::map::EventRuntimeResult playerTitle =
        runtime.SetPlayerTitle(0x100, 0x100, 0);

    BAHAMUT_REQUIRE(grandCompany.Succeeded(), "runtime grand company should succeed");
    BAHAMUT_REQUIRE(grandCompany.clientSends.size() == 1, "runtime grand company should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(grandCompany.clientSends[0], bahamut::protocol::MapServerOpcode::SetGrandCompany), "runtime grand company should send SetGrandCompany");
    BAHAMUT_REQUIRE(grandCompany.clientSends[0].header.sourceId == 0x300, "runtime grand company should write source actor");
    BAHAMUT_REQUIRE(grandCompany.clientSends[0].payload.size() == 0x08, "runtime grand company should use payload size");
    BAHAMUT_REQUIRE(ReadUInt8At(grandCompany.clientSends[0].payload, 0x00) == 1, "runtime grand company should write current allegiance");
    BAHAMUT_REQUIRE(ReadUInt8At(grandCompany.clientSends[0].payload, 0x01) == 2, "runtime grand company should write Limsa rank");
    BAHAMUT_REQUIRE(ReadUInt8At(grandCompany.clientSends[0].payload, 0x02) == 3, "runtime grand company should write Gridania rank");
    BAHAMUT_REQUIRE(ReadUInt8At(grandCompany.clientSends[0].payload, 0x03) == 4, "runtime grand company should write Uldah rank");
    BAHAMUT_REQUIRE(playerTitle.Succeeded(), "runtime player title should succeed");
    BAHAMUT_REQUIRE(playerTitle.clientSends.size() == 1, "runtime player title should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(playerTitle.clientSends[0], bahamut::protocol::MapServerOpcode::SetPlayerTitle), "runtime player title should send SetPlayerTitle");
    BAHAMUT_REQUIRE(playerTitle.clientSends[0].header.sourceId == 0x100, "runtime player title should write source actor");
    BAHAMUT_REQUIRE(playerTitle.clientSends[0].payload.size() == 0x08, "runtime player title should use payload size");
    BAHAMUT_REQUIRE(ReadUInt32At(playerTitle.clientSends[0].payload, 0x00) == 0, "runtime player title should write title id");
}

TEST_CASE("Map runtime rejects a player profile without an actor", "[map][map-runtime-actor-presentation]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.SetPlayerTitle(0x100, 0, 22);

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime player profile should reject missing actor");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::MissingEventTarget, "runtime player profile should report missing target");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime player profile should not send without actor");
}

TEST_CASE("Map runtime updates self title and achievement points", "[map][map-runtime-actor-presentation]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    const auto                                                zones = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zones);
    REQUIRE(bahamut::db::PreparedStmt(
        "INSERT INTO chara_achievements (character_id, achievement_id, completed_at, progress) VALUES (?, 197, 1, 1)", 0x100U));
    PrimeLoggedInRuntime(runtime);

    bahamut::map::EventRuntimeResult title =
        runtime.SetPlayerTitle(0x100, 0x100, 200);
    bahamut::map::EventRuntimeResult points =
        runtime.SetAchievementPoints(0x100, 0x100, 1234);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(title.Succeeded(), "self title update should succeed");
    BAHAMUT_REQUIRE(points.Succeeded(), "self achievement points update should succeed");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "self title update should keep hydrated character");
    BAHAMUT_REQUIRE((session != nullptr && session->character->currentTitle == 200), "self title update should mutate session currentTitle");
    BAHAMUT_REQUIRE((session != nullptr && session->character->achievementPoints == 1234), "self achievement points update should mutate session achievementPoints");
}

TEST_CASE("Map runtime does not mutate the profile for another actor", "[map][map-runtime-actor-presentation]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult title =
        runtime.SetPlayerTitle(0x100, 0x300, 99);
    bahamut::map::EventRuntimeResult points =
        runtime.SetAchievementPoints(0x100, 0x300, 1234);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    INFO("A title target without a live saved owner is rejected");
    REQUIRE(title.error == bahamut::map::EventRuntimeError::MissingEventTarget);
    REQUIRE(title.clientSends.empty());
    BAHAMUT_REQUIRE(points.Succeeded(), "other actor achievement points update should still send packet");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "other actor profile update should keep hydrated character");
    BAHAMUT_REQUIRE((session != nullptr && session->character->currentTitle == 0), "other actor title update should not mutate self currentTitle");
    BAHAMUT_REQUIRE((session != nullptr && session->character->achievementPoints == 0), "other actor achievement points update should not mutate self achievementPoints");
}

TEST_CASE("Map runtime sends Calamity event work to online players", "[map][map-runtime-actor-presentation]")
{
    const bahamut::map::MapSettings prior    = bahamut::map::ActiveMapSettings();
    bahamut::map::MapSettings       settings = prior;
    settings.calamityMode                    = false;
    bahamut::map::SetActiveMapSettings(settings);

    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;
    static_cast<void>(runtime.DrainPendingSessionSends(0x100));

    const auto sentWork = [&runtime]
    {
        std::vector<std::uint16_t> work;
        for (const auto& packet : runtime.DrainPendingSessionSends(0x100))
        {
            if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetSpecialEventWork))
            {
                work.push_back(ReadUInt16At(packet.payload, 0x02));
            }
        }
        return work;
    };

    CHECK(runtime.ReconcileSpecialEventWork());
    CHECK(sentWork().empty());
    CHECK(runtime.SetCalamityMode(true));
    CHECK(sentWork() == std::vector<std::uint16_t>{ 20U });
    CHECK(runtime.SetCalamityMode(true));
    CHECK(sentWork().empty());

    // A settings reload changes the active value without the command.
    bahamut::map::SetActiveMapSettings(settings);
    runtime.TickWorld(1000U);
    CHECK(sentWork() == std::vector<std::uint16_t>{ 18U });

    bahamut::map::SetActiveMapSettings(prior);
}

TEST_CASE("Map runtime sets player achievement packets", "[map][map-runtime-actor-presentation]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    const std::uint32_t              latest[]           = { 101, 202, 303, 404, 505, 606 };
    const std::uint32_t              completedOffsets[] = { 0, 7, 8, 1023, 1024 };
    bahamut::map::EventRuntimeResult specialEventWork =
        runtime.SetSpecialEventWork(0x100, 0x300);
    bahamut::map::EventRuntimeResult achievementPoints =
        runtime.SetAchievementPoints(0x100, 0x300, 1234);
    bahamut::map::EventRuntimeResult latestAchievements =
        runtime.SetLatestAchievements(0x100, 0x300, latest);
    bahamut::map::EventRuntimeResult completedAchievements =
        runtime.SetCompletedAchievements(0x100, 0x300, completedOffsets);
    bahamut::map::EventRuntimeResult achievementEarned =
        runtime.AchievementEarned(0x100, 0x300, 0x1234);

    BAHAMUT_REQUIRE(specialEventWork.Succeeded(), "runtime special event work should succeed");
    BAHAMUT_REQUIRE(specialEventWork.clientSends.size() == 1, "runtime special event work should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(specialEventWork.clientSends[0], bahamut::protocol::MapServerOpcode::SetSpecialEventWork), "runtime special event work should send SetSpecialEventWork");
    BAHAMUT_REQUIRE(specialEventWork.clientSends[0].header.sourceId == 0x300, "runtime special event work should write source actor");
    BAHAMUT_REQUIRE(specialEventWork.clientSends[0].payload.size() == 0x18, "runtime special event work should write payload size");
    BAHAMUT_REQUIRE(ReadUInt16At(specialEventWork.clientSends[0].payload, 0x00) == 0, "runtime special event work should write reserved event work");
    BAHAMUT_REQUIRE(ReadUInt16At(specialEventWork.clientSends[0].payload, 0x02) == bahamut::protocol::map::kSetSpecialEventWorkBombFestival, "runtime special event work should write bomb festival value");
    BAHAMUT_REQUIRE(achievementPoints.Succeeded(), "runtime achievement points should succeed");
    BAHAMUT_REQUIRE(achievementPoints.clientSends.size() == 1, "runtime achievement points should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(achievementPoints.clientSends[0], bahamut::protocol::MapServerOpcode::SetAchievementPoints), "runtime achievement points should send SetAchievementPoints");
    BAHAMUT_REQUIRE(achievementPoints.clientSends[0].header.sourceId == 0x300, "runtime achievement points should write source actor");
    BAHAMUT_REQUIRE(achievementPoints.clientSends[0].payload.size() == 0x08, "runtime achievement points should use payload size");
    BAHAMUT_REQUIRE(ReadUInt64At(achievementPoints.clientSends[0].payload, 0x00) == 1234, "runtime achievement points should write point count");
    BAHAMUT_REQUIRE(latestAchievements.Succeeded(), "runtime latest achievements should succeed");
    BAHAMUT_REQUIRE(latestAchievements.clientSends.size() == 1, "runtime latest achievements should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(latestAchievements.clientSends[0], bahamut::protocol::MapServerOpcode::SetLatestAchievements), "runtime latest achievements should send SetLatestAchievements");
    BAHAMUT_REQUIRE(latestAchievements.clientSends[0].header.sourceId == 0x300, "runtime latest achievements should write source actor");
    BAHAMUT_REQUIRE(latestAchievements.clientSends[0].payload.size() == bahamut::protocol::map::kSetLatestAchievementsPayloadSize, "runtime latest achievements should write payload size");
    BAHAMUT_REQUIRE(ReadUInt32At(latestAchievements.clientSends[0].payload, 0x00) == 101, "runtime latest achievements should write first id");
    BAHAMUT_REQUIRE(ReadUInt32At(latestAchievements.clientSends[0].payload, 0x04) == 202, "runtime latest achievements should write second id");
    BAHAMUT_REQUIRE(ReadUInt32At(latestAchievements.clientSends[0].payload, 0x10) == 505, "runtime latest achievements should write fifth id");
    BAHAMUT_REQUIRE(ReadUInt32At(latestAchievements.clientSends[0].payload, 0x14) == 0, "runtime latest achievements should zero-pad ignored ids");
    BAHAMUT_REQUIRE(completedAchievements.Succeeded(), "runtime completed achievements should succeed");
    BAHAMUT_REQUIRE(completedAchievements.clientSends.size() == 1, "runtime completed achievements should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(completedAchievements.clientSends[0], bahamut::protocol::MapServerOpcode::SetCompletedAchievements), "runtime completed achievements should send SetCompletedAchievements");
    BAHAMUT_REQUIRE(completedAchievements.clientSends[0].header.sourceId == 0x300, "runtime completed achievements should write source actor");
    BAHAMUT_REQUIRE(completedAchievements.clientSends[0].payload.size() == bahamut::protocol::map::kSetCompletedAchievementsPayloadSize, "runtime completed achievements should write payload size");
    BAHAMUT_REQUIRE(completedAchievements.clientSends[0].payload[0] == 0x81, "runtime completed achievements should pack first byte");
    BAHAMUT_REQUIRE(completedAchievements.clientSends[0].payload[1] == 0x80, "runtime completed achievements should pack second byte");
    BAHAMUT_REQUIRE(completedAchievements.clientSends[0].payload[127] == 0x01, "runtime completed achievements should pack last byte");
    BAHAMUT_REQUIRE(completedAchievements.clientSends[0].payload[126] == 0, "runtime completed achievements should ignore out-of-range offsets");
    BAHAMUT_REQUIRE(achievementEarned.Succeeded(), "runtime achievement earned should succeed");
    BAHAMUT_REQUIRE(achievementEarned.clientSends.size() == 1, "runtime achievement earned should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(achievementEarned.clientSends[0], bahamut::protocol::MapServerOpcode::AchievementEarned), "runtime achievement earned should send AchievementEarned");
    BAHAMUT_REQUIRE(achievementEarned.clientSends[0].header.sourceId == 0x300, "runtime achievement earned should write source actor");
    BAHAMUT_REQUIRE(achievementEarned.clientSends[0].payload.size() == 0x08, "runtime achievement earned should use payload size");
    BAHAMUT_REQUIRE(ReadUInt64At(achievementEarned.clientSends[0].payload, 0x00) == 0x1234, "runtime achievement earned should write achievement id");
}

TEST_CASE("Map runtime rejects a player achievement without an actor", "[map][map-runtime-actor-presentation]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.SetAchievementPoints(0x100, 0, 1234);

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime player achievement should reject missing actor");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::MissingEventTarget, "runtime player achievement should report missing target");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime player achievement should not send without actor");
}

TEST_CASE("Map runtime sets player mount packets", "[map][map-runtime-actor-presentation]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult chocoboName =
        runtime.SetChocoboName(0x100, 0x300, "Boko");
    bahamut::map::EventRuntimeResult longChocoboName =
        runtime.SetChocoboName(0x100, 0x300, "ABCDEFGHIJKLMNOP");
    bahamut::map::EventRuntimeResult hasChocobo =
        runtime.SetHasChocobo(0x100, 0x300, true);
    bahamut::map::EventRuntimeResult hasGoobbue =
        runtime.SetHasGoobbue(0x100, 0x300, true);
    bahamut::map::EventRuntimeResult currentChocobo =
        runtime.SetCurrentMountChocobo(0x100, 0x300, 7, 0x12345678, 9);
    bahamut::map::EventRuntimeResult currentGoobbue =
        runtime.SetCurrentMountGoobbue(0x100, 0x300, 1);

    BAHAMUT_REQUIRE(chocoboName.Succeeded(), "runtime chocobo name should succeed");
    BAHAMUT_REQUIRE(chocoboName.clientSends.size() == 1, "runtime chocobo name should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(chocoboName.clientSends[0], bahamut::protocol::MapServerOpcode::SetChocoboName), "runtime chocobo name should send SetChocoboName");
    BAHAMUT_REQUIRE(chocoboName.clientSends[0].header.sourceId == 0x300, "runtime chocobo name should write source actor");
    BAHAMUT_REQUIRE(PayloadMatchesString(chocoboName.clientSends[0], 0x00, "Boko"), "runtime chocobo name should write unpadded ASCII");
    BAHAMUT_REQUIRE(longChocoboName.Succeeded(), "runtime long chocobo name should succeed");
    BAHAMUT_REQUIRE(longChocoboName.clientSends.size() == 1, "runtime long chocobo name should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(longChocoboName.clientSends[0], bahamut::protocol::MapServerOpcode::SetChocoboName), "runtime long chocobo name should send SetChocoboName");
    BAHAMUT_REQUIRE(PayloadMatchesString(longChocoboName.clientSends[0], 0x00, bahamut::protocol::map::kSetChocoboNameTooLong), "runtime long chocobo name should preserve fallback");
    BAHAMUT_REQUIRE(hasChocobo.Succeeded(), "runtime has chocobo should succeed");
    BAHAMUT_REQUIRE(hasChocobo.clientSends.size() == 1, "runtime has chocobo should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(hasChocobo.clientSends[0], bahamut::protocol::MapServerOpcode::SetHasChocobo), "runtime has chocobo should send SetHasChocobo");
    BAHAMUT_REQUIRE(hasChocobo.clientSends[0].header.sourceId == 0x300, "runtime has chocobo should write source actor");
    BAHAMUT_REQUIRE(hasChocobo.clientSends[0].payload.size() == 0x08, "runtime has chocobo should use payload size");
    BAHAMUT_REQUIRE(ReadUInt8At(hasChocobo.clientSends[0].payload, 0x00) == 1, "runtime has chocobo should write boolean flag");
    BAHAMUT_REQUIRE(hasGoobbue.Succeeded(), "runtime has goobbue should succeed");
    BAHAMUT_REQUIRE(hasGoobbue.clientSends.size() == 1, "runtime has goobbue should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(hasGoobbue.clientSends[0], bahamut::protocol::MapServerOpcode::VehicleGrade), "runtime has goobbue should send SetHasGoobbue");
    BAHAMUT_REQUIRE(hasGoobbue.clientSends[0].header.sourceId == 0x300, "runtime has goobbue should write source actor");
    BAHAMUT_REQUIRE(hasGoobbue.clientSends[0].payload.size() == 0x08, "runtime has goobbue should use payload size");
    BAHAMUT_REQUIRE(ReadUInt8At(hasGoobbue.clientSends[0].payload, 0x00) == 1, "runtime has goobbue should write boolean flag");
    BAHAMUT_REQUIRE(currentChocobo.Succeeded(), "runtime current chocobo should succeed");
    BAHAMUT_REQUIRE(currentChocobo.clientSends.size() == 1, "runtime current chocobo should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(currentChocobo.clientSends[0], bahamut::protocol::MapServerOpcode::ChocoboGrade), "runtime current chocobo should send SetCurrentMountChocobo");
    BAHAMUT_REQUIRE(currentChocobo.clientSends[0].header.sourceId == 0x300, "runtime current chocobo should write source actor");
    BAHAMUT_REQUIRE(currentChocobo.clientSends[0].payload.size() == 0x08, "runtime current chocobo should use payload size");
    BAHAMUT_REQUIRE(ReadUInt32At(currentChocobo.clientSends[0].payload, 0x00) == 0x12345678, "runtime current chocobo should write rental expire time");
    BAHAMUT_REQUIRE(ReadUInt8At(currentChocobo.clientSends[0].payload, 0x04) == 9, "runtime current chocobo should write rental minutes");
    BAHAMUT_REQUIRE(ReadUInt8At(currentChocobo.clientSends[0].payload, 0x05) == 7, "runtime current chocobo should write appearance");
    BAHAMUT_REQUIRE(currentGoobbue.Succeeded(), "runtime current goobbue should succeed");
    BAHAMUT_REQUIRE(currentGoobbue.clientSends.size() == 1, "runtime current goobbue should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(currentGoobbue.clientSends[0], bahamut::protocol::MapServerOpcode::SetCurrentMountGoobbue), "runtime current goobbue should send SetCurrentMountGoobbue");
    BAHAMUT_REQUIRE(currentGoobbue.clientSends[0].header.sourceId == 0x300, "runtime current goobbue should write source actor");
    BAHAMUT_REQUIRE(currentGoobbue.clientSends[0].payload.size() == 0x08, "runtime current goobbue should use payload size");
    BAHAMUT_REQUIRE(ReadUInt8At(currentGoobbue.clientSends[0].payload, 0x00) == 1, "runtime current goobbue should write appearance id");
}

TEST_CASE("Map runtime grants a chocobo with projection", "[map][map-runtime-actor-presentation]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::EventRuntimeResult result =
        runtime.GrantChocobo(0x100, 0x100, 7, "Boko");
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime issue chocobo should succeed");
    BAHAMUT_REQUIRE(SavedIssuedChocoboCalls(characterInterface.db).size() == 1, "runtime issue chocobo should persist one row");
    BAHAMUT_REQUIRE(SavedIssuedChocoboCalls(characterInterface.db)[0].characterId == 0x100, "runtime issue chocobo should persist selected character");
    BAHAMUT_REQUIRE(SavedIssuedChocoboCalls(characterInterface.db)[0].appearanceId == 7, "runtime issue chocobo should persist appearance");
    BAHAMUT_REQUIRE(SavedIssuedChocoboCalls(characterInterface.db)[0].name == "Boko", "runtime issue chocobo should persist name");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "runtime issue chocobo should keep session character");
    BAHAMUT_REQUIRE(session->character->chocobo.hasChocobo, "runtime issue chocobo should update ownership");
    BAHAMUT_REQUIRE((session->character->chocobo.chocoboAppearance.has_value() && *session->character->chocobo.chocoboAppearance == 7), "runtime issue chocobo should update appearance");
    BAHAMUT_REQUIRE(session->character->chocobo.chocoboName == "Boko", "runtime issue chocobo should update name");
    BAHAMUT_REQUIRE(result.clientSends.size() == 2, "runtime issue chocobo should queue packet projection");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::SetChocoboName), "runtime issue chocobo should send name first");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.clientSends[0], 0x00, "Boko"), "runtime issue chocobo should write name");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[1], bahamut::protocol::MapServerOpcode::SetHasChocobo), "runtime issue chocobo should send ownership second");
    BAHAMUT_REQUIRE(ReadUInt8At(result.clientSends[1].payload, 0x00) == 1, "runtime issue chocobo should write ownership flag");
}

TEST_CASE("Map runtime rejects a chocobo grant on a save failure", "[map][map-runtime-actor-presentation]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.chocobo.hasChocobo          = false;
    character.chocobo.chocoboAppearance.reset();
    character.chocobo.chocoboName.clear();
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    characterInterface.db.onFailure(std::string(bahamut::map::kGrantChocoboSql), 1);
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::EventRuntimeResult result =
        runtime.GrantChocobo(0x100, 0x100, 7, "Boko");
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime issue chocobo save failure should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::CharacterRepositoryFailed, "runtime issue chocobo save failure should report repository failure");
    BAHAMUT_REQUIRE(result.characterRepositoryError == bahamut::map::CharacterRepositoryError::QueryFailed, "runtime issue chocobo save failure should preserve repository error");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime issue chocobo save failure should not emit packets");
    BAHAMUT_REQUIRE(SavedIssuedChocoboCalls(characterInterface.db).size() == 1, "runtime issue chocobo save failure should attempt persistence");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "runtime issue chocobo save failure should keep session character");
    BAHAMUT_REQUIRE(!session->character->chocobo.hasChocobo, "runtime issue chocobo save failure should not update ownership");
    BAHAMUT_REQUIRE(!session->character->chocobo.chocoboAppearance.has_value(), "runtime issue chocobo save failure should not update appearance");
    BAHAMUT_REQUIRE(session->character->chocobo.chocoboName.empty(), "runtime issue chocobo save failure should not update name");
}

TEST_CASE("Map runtime sets chocobo appearance silently", "[map][map-runtime-actor-presentation]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.chocobo.hasChocobo          = true;
    character.chocobo.chocoboAppearance   = 7;
    character.chocobo.chocoboName         = "Boko";
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::EventRuntimeResult result =
        runtime.SetChocoboAppearance(0x100, 0x100, 9);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime change chocobo appearance should succeed");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime change chocobo appearance should match packet silence");
    BAHAMUT_REQUIRE(SavedChangedChocoboAppearanceCalls(characterInterface.db).size() == 1, "runtime change chocobo appearance should persist one update");
    BAHAMUT_REQUIRE(SavedChangedChocoboAppearanceCalls(characterInterface.db)[0].characterId == 0x100, "runtime change chocobo appearance should persist selected character");
    BAHAMUT_REQUIRE(SavedChangedChocoboAppearanceCalls(characterInterface.db)[0].appearanceId == 9, "runtime change chocobo appearance should persist appearance");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->chocobo.chocoboAppearance.has_value() && *session->character->chocobo.chocoboAppearance == 9), "runtime change chocobo appearance should update session");
}

TEST_CASE("Map runtime rejects a chocobo appearance change on a save failure", "[map][map-runtime-actor-presentation]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.chocobo.hasChocobo          = true;
    character.chocobo.chocoboAppearance   = 7;
    character.chocobo.chocoboName         = "Boko";
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    characterInterface.db.onFailure(std::string(bahamut::map::kSetChocoboAppearanceSql), 1);
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::EventRuntimeResult result =
        runtime.SetChocoboAppearance(0x100, 0x100, 9);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime chocobo appearance save failure should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::CharacterRepositoryFailed, "runtime chocobo appearance save failure should report repository failure");
    BAHAMUT_REQUIRE(result.characterRepositoryError == bahamut::map::CharacterRepositoryError::QueryFailed, "runtime chocobo appearance save failure should preserve repository error");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime chocobo appearance save failure should not emit packets");
    BAHAMUT_REQUIRE(SavedChangedChocoboAppearanceCalls(characterInterface.db).size() == 1, "runtime chocobo appearance save failure should attempt persistence");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->chocobo.chocoboAppearance.has_value() && *session->character->chocobo.chocoboAppearance == 7), "runtime chocobo appearance save failure should keep prior appearance");
}

static bahamut::map::CharacterAppearance MakeSnpcGraphicRow(
    std::uint32_t baseId,
    std::uint32_t modelId)
{
    bahamut::map::CharacterAppearance appearance;
    appearance.baseId           = baseId;
    appearance.modelId          = modelId;
    appearance.appearanceIds[1] = 0x04000021U;
    return appearance;
}

TEST_CASE("Map runtime sets a companion silently", "[map][map-runtime-actor-presentation]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.companion.coordinate        = 5;
    character.companion.nickname          = "Momo";
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);
    runtime.SetBattleNpcAppearances({ { 1070003U, MakeSnpcGraphicRow(4U, 3U) } });

    PrimeLoggedInRuntime(runtime);

    bahamut::map::EventRuntimeResult result =
        runtime.SetCompanion(0x100, 0x100, 1070003);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime set companion should succeed");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime set companion should match packet silence");
    BAHAMUT_REQUIRE(SavedSetCompanionCalls(characterInterface.db).size() == 1, "runtime set companion should persist one upsert");
    BAHAMUT_REQUIRE(SavedSetCompanionCalls(characterInterface.db)[0].characterId == 0x100, "runtime set companion should persist selected character");
    BAHAMUT_REQUIRE(SavedSetCompanionCalls(characterInterface.db)[0].skin == 3, "runtime set companion should derive skin from actor class id");
    BAHAMUT_REQUIRE(SavedSetCompanionCalls(characterInterface.db)[0].personality == 4, "runtime set companion should persist the derived personality");
    BAHAMUT_REQUIRE(SavedSetCompanionCalls(characterInterface.db)[0].coordinate == 5, "runtime set companion should persist the preserved coordinate");
    BAHAMUT_REQUIRE(SavedSetCompanionCalls(characterInterface.db)[0].nickname == "Momo", "runtime set companion should persist the stored nickname");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->companion.skin == 3), "runtime set companion should update session skin");
    BAHAMUT_REQUIRE(session->character->companion.personality == 4, "runtime set companion should update session personality");
    BAHAMUT_REQUIRE(session->character->companion.coordinate == 5, "runtime set companion should leave session coordinate untouched");
    BAHAMUT_REQUIRE(session->character->companion.nickname == "Momo", "runtime set companion should leave the session nickname untouched");
}

// Personality is actor_class_graphic.base for the chosen preset, not anything a
// script hands over: the selection scene only ever returns the class id.
TEST_CASE("Map runtime derives companion personality from the graphic row", "[map][map-runtime-actor-presentation]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);
    runtime.SetBattleNpcAppearances({ { 1070001U, MakeSnpcGraphicRow(1U, 1U) },
                                      { 1070011U, MakeSnpcGraphicRow(3U, 11U) },
                                      { 1070016U, MakeSnpcGraphicRow(6U, 16U) },
                                      { 1070084U, MakeSnpcGraphicRow(9U, 84U) },
                                      { 1070100U, MakeSnpcGraphicRow(99U, 100U) } });

    PrimeLoggedInRuntime(runtime);

    const std::array<std::pair<std::uint32_t, std::uint8_t>, 4> expected = {
        std::pair<std::uint32_t, std::uint8_t>{ 1070001U, 1U },
        std::pair<std::uint32_t, std::uint8_t>{ 1070011U, 3U },
        std::pair<std::uint32_t, std::uint8_t>{ 1070016U, 6U },
        std::pair<std::uint32_t, std::uint8_t>{ 1070084U, 9U }
    };

    for (const auto& [actorClassId, personality] : expected)
    {
        const bahamut::map::EventRuntimeResult result =
            runtime.SetCompanion(0x100, 0x100, actorClassId);
        const std::vector<SavedSetCompanionCall> calls =
            SavedSetCompanionCalls(characterInterface.db);
        BAHAMUT_REQUIRE(result.Succeeded(), "runtime companion derivation should succeed");
        BAHAMUT_REQUIRE((!calls.empty() && calls.back().skin == static_cast<std::uint8_t>(actorClassId - bahamut::map::kSnpcCompanionClassBase)), "runtime companion derivation should persist the preset skin");
        BAHAMUT_REQUIRE((!calls.empty() && calls.back().personality == personality), "runtime companion derivation should persist actor_class_graphic.base");
    }

    // A base outside 1..9 and a class with no row both fall back to 1.
    const bahamut::map::EventRuntimeResult outOfRange =
        runtime.SetCompanion(0x100, 0x100, 1070100);
    const bahamut::map::EventRuntimeResult missingRow =
        runtime.SetCompanion(0x100, 0x100, 1070116);
    const std::vector<SavedSetCompanionCall> calls =
        SavedSetCompanionCalls(characterInterface.db);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE((outOfRange.Succeeded() && missingRow.Succeeded()), "runtime companion fallbacks should succeed");
    BAHAMUT_REQUIRE(calls.size() == 6, "runtime companion derivation should persist one upsert per call");
    BAHAMUT_REQUIRE(calls[4].personality == 1, "runtime companion derivation should clamp an out-of-range base to one");
    BAHAMUT_REQUIRE(calls[5].personality == 1, "runtime companion derivation should fall back to one without a graphic row");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->companion.skin == 116), "runtime companion derivation should update the session skin");
    BAHAMUT_REQUIRE(session->character->companion.personality == 1, "runtime companion derivation should update the session personality");
}

TEST_CASE("Map runtime sets a companion nickname", "[map][map-runtime-actor-presentation]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.companion.skin              = 5;
    character.companion.personality       = 2;
    character.companion.coordinate        = 1;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::EventRuntimeResult result =
        runtime.SetCompanionNickname(0x100, 0x100, "Momo");
    const bahamut::map::MapSession*         session  = runtime.Sessions().GetSession(0x100);
    const bahamut::map::CharacterLoadResult reloaded = bahamut::map::LoadCharacterCore(0x100);

    BAHAMUT_REQUIRE((reloaded.Succeeded() && reloaded.character.has_value() && reloaded.character->companion.nickname == "Momo"), "a reloaded character should carry the stored nickname");
    BAHAMUT_REQUIRE((reloaded.character->companion.skin == 5 && reloaded.character->companion.personality == 2 && reloaded.character->companion.coordinate == 1), "a reloaded character should carry the rest of the companion row");
    BAHAMUT_REQUIRE(result.Succeeded(), "runtime set companion nickname should succeed");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime set companion nickname should match packet silence");
    BAHAMUT_REQUIRE(SavedSetCompanionCalls(characterInterface.db).size() == 1, "runtime set companion nickname should persist one upsert");
    BAHAMUT_REQUIRE(SavedSetCompanionCalls(characterInterface.db)[0].nickname == "Momo", "runtime set companion nickname should persist the nickname");
    BAHAMUT_REQUIRE(SavedSetCompanionCalls(characterInterface.db)[0].skin == 5, "runtime set companion nickname should keep the stored skin");
    BAHAMUT_REQUIRE(SavedSetCompanionCalls(characterInterface.db)[0].personality == 2, "runtime set companion nickname should keep the stored personality");
    BAHAMUT_REQUIRE(SavedSetCompanionCalls(characterInterface.db)[0].coordinate == 1, "runtime set companion nickname should keep the stored coordinate");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->companion.nickname == "Momo"), "runtime set companion nickname should update the session nickname");
    BAHAMUT_REQUIRE(session->character->companion.skin == 5, "runtime set companion nickname should leave the session skin untouched");
}

TEST_CASE("Map runtime sets companion skin to zero below the actor class floor", "[map][map-runtime-actor-presentation]")
{
    bahamut::map::CharacterCore                               character = MakeCharacter();
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::EventRuntimeResult result  = runtime.SetCompanion(0x100, 0x100, 42);
    const bahamut::map::MapSession*  session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "runtime set companion below floor should succeed");
    BAHAMUT_REQUIRE(SavedSetCompanionCalls(characterInterface.db)[0].skin == 0, "runtime set companion below floor should clamp skin to zero");
    BAHAMUT_REQUIRE(SavedSetCompanionCalls(characterInterface.db)[0].personality == 1, "runtime set companion below floor should fall back to personality one");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->companion.skin == 0), "runtime set companion below floor should update session skin to zero");
}

TEST_CASE("Map runtime rejects a companion change on a save failure", "[map][map-runtime-actor-presentation]")
{
    bahamut::map::CharacterCore                               character = MakeCharacter();
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    characterInterface.db.onFailure(std::string(bahamut::map::kSaveCharacterCompanionSql), 1);
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::EventRuntimeResult result  = runtime.SetCompanion(0x100, 0x100, 1070003);
    const bahamut::map::MapSession*  session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime set companion save failure should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::CharacterRepositoryFailed, "runtime set companion save failure should report repository failure");
    BAHAMUT_REQUIRE(result.characterRepositoryError == bahamut::map::CharacterRepositoryError::QueryFailed, "runtime set companion save failure should preserve repository error");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime set companion save failure should not emit packets");
    BAHAMUT_REQUIRE(SavedSetCompanionCalls(characterInterface.db).size() == 1, "runtime set companion save failure should attempt persistence");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->companion.skin == 1), "runtime set companion save failure should keep the prior skin");
}

TEST_CASE("Map runtime rejects a player mount without an actor", "[map][map-runtime-actor-presentation]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.SetHasChocobo(0x100, 0, true);

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime player mount should reject missing actor");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::MissingEventTarget, "runtime player mount should report missing target");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime player mount should not send without actor");
}

TEST_CASE("Armoire storage requires a saved set", "[map][map-runtime-actor-presentation]")
{
    const bahamut::map::CharacterCore character = MakeCharacter();
    PrimedMapRuntime                  primed(character);
    bahamut::map::MapRuntime&         runtime = primed.runtime;
    bahamut::map::MapSession*         session = runtime.Sessions().GetSession(0x100);

    INFO("Armoire projection session");
    REQUIRE(session != nullptr);
    {
        INFO("unloaded saved set");
        const bahamut::map::EventRuntimeResult unloaded = runtime.SetPlayerItemStorage(0x100, 0x300);
        REQUIRE(unloaded.clientSends.empty());
        REQUIRE(!unloaded.Succeeded());
        REQUIRE(unloaded.error == bahamut::map::EventRuntimeError::InvalidArgument);
    }

    struct ProjectionCase
    {
        std::string_view           name;
        bahamut::map::ArmoireState saved;
        std::vector<std::uint16_t> expectedSavedBits;
    };

    ProjectionCase allStored{ "all stored", {}, {} };
    for (const bahamut::map::ArmoireEntry& entry : bahamut::map::kArmoireCatalog)
    {
        allStored.saved.storedIds.insert(entry.catalogId);
    }
    for (std::uint16_t bit = 0; bit <= 125; ++bit)
    {
        allStored.expectedSavedBits.push_back(bit);
    }
    allStored.expectedSavedBits.insert(allStored.expectedSavedBits.end(), { 150, 151, 152, 153 });

    const std::array cases = {
        ProjectionCase{ "loaded empty", {}, {} },
        ProjectionCase{ "singleton", { { 8013501 } }, { 0 } },
        ProjectionCase{ "sparse with bonus entries",
                        { { 8013501, 8013635, 8010225, 8012101, 8070512, 8080512 } },
                        { 0, 125, 150, 151, 152, 153 } },
        allStored,
    };

    for (const ProjectionCase& testCase : cases)
    {
        INFO(testCase.name);
        session->savedArmoire                         = testCase.saved;
        const bahamut::map::EventRuntimeResult result = runtime.SetPlayerItemStorage(0x100, 0x300);
        REQUIRE(result.Succeeded());
        REQUIRE(result.clientSends.size() == 1);
        const bahamut::protocol::SubPacket& packet = result.clientSends.front();
        REQUIRE(HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetPlayerItemStorage));
        REQUIRE(packet.header.sourceId == character.id);
        REQUIRE(packet.payload.size() == 0x30);

        std::vector<std::uint16_t> decodedBits;
        for (std::uint16_t bit = 0; bit < 256; ++bit)
        {
            if ((packet.payload[bit / 8] & (1U << (bit % 8))) != 0)
            {
                decodedBits.push_back(bit);
            }
        }
        REQUIRE(decodedBits == testCase.expectedSavedBits);
    }
}

TEST_CASE("Map runtime sets the player dream and cutscene book", "[map][map-runtime-actor-presentation]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.companion.skin              = 11;
    character.companion.personality       = 1;
    character.companion.coordinate        = 2;
    character.companion.nickname          = "Momo";
    PrimedMapRuntime          primed(character);
    bahamut::map::MapRuntime& runtime = primed.runtime;

    std::array<bool, bahamut::protocol::map::kSetCutsceneBookFlagCount> flags{};
    flags[0]    = true;
    flags[7]    = true;
    flags[8]    = true;
    flags[2047] = true;

    bahamut::map::EventRuntimeResult playerDream =
        runtime.SetPlayerDream(0x100, 0x300, 0x16, 3);
    bahamut::map::EventRuntimeResult cutsceneBook =
        runtime.SetCutsceneBook(
            0x100,
            0x300,
            flags,
            "Momo",
            static_cast<std::int16_t>(character.companion.skin),
            character.companion.personality,
            static_cast<std::uint8_t>(character.companion.coordinate));

    BAHAMUT_REQUIRE(playerDream.Succeeded(), "runtime player dream should succeed");
    BAHAMUT_REQUIRE(playerDream.clientSends.size() == 1, "runtime player dream should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(playerDream.clientSends[0], bahamut::protocol::MapServerOpcode::SetPlayerDream), "runtime player dream should send SetPlayerDream");
    BAHAMUT_REQUIRE(playerDream.clientSends[0].header.sourceId == 0x300, "runtime player dream should write source actor");
    BAHAMUT_REQUIRE(playerDream.clientSends[0].payload.size() == 0x08, "runtime player dream should use payload size");
    BAHAMUT_REQUIRE(ReadUInt8At(playerDream.clientSends[0].payload, 0x00) == 0x16, "runtime player dream should write dream id");
    BAHAMUT_REQUIRE(ReadUInt8At(playerDream.clientSends[0].payload, 0x01) == 3, "runtime player dream should write inn id");
    BAHAMUT_REQUIRE(cutsceneBook.Succeeded(), "runtime cutscene book should succeed");
    BAHAMUT_REQUIRE(cutsceneBook.clientSends.size() == 1, "runtime cutscene book should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(cutsceneBook.clientSends[0], bahamut::protocol::MapServerOpcode::SetCutsceneBook), "runtime cutscene book should send SetCutsceneBook");
    BAHAMUT_REQUIRE(cutsceneBook.clientSends[0].header.sourceId == 0x300, "runtime cutscene book should write source actor");
    BAHAMUT_REQUIRE(cutsceneBook.clientSends[0].payload.size() == bahamut::protocol::map::kSetCutsceneBookPayloadSize, "runtime cutscene book should use payload size");
    BAHAMUT_REQUIRE(ReadUInt32At(cutsceneBook.clientSends[0].payload, 0x00) == 0, "runtime cutscene book should leave unestablished special completions disabled");
    BAHAMUT_REQUIRE(ReadUInt16At(cutsceneBook.clientSends[0].payload, 0x04) == 11, "runtime cutscene book should write companion skin");
    BAHAMUT_REQUIRE(ReadUInt8At(cutsceneBook.clientSends[0].payload, 0x06) == 1, "runtime cutscene book should write companion personality");
    BAHAMUT_REQUIRE(ReadUInt8At(cutsceneBook.clientSends[0].payload, 0x07) == 2, "runtime cutscene book should write companion coordinate");
    BAHAMUT_REQUIRE(cutsceneBook.clientSends[0].payload[0x08] == 0, "runtime cutscene book should leave byte 8 special completions disabled");
    BAHAMUT_REQUIRE(cutsceneBook.clientSends[0].payload[0x09] == 0x81, "runtime cutscene book should pack first flag byte");
    BAHAMUT_REQUIRE(cutsceneBook.clientSends[0].payload[0x0A] == 0x01, "runtime cutscene book should pack second flag byte least significant first");
    BAHAMUT_REQUIRE(cutsceneBook.clientSends[0].payload[0x108] == 0x80, "runtime cutscene book should pack final flag byte");
    BAHAMUT_REQUIRE(PayloadMatchesString(cutsceneBook.clientSends[0], bahamut::protocol::map::kSetCutsceneBookNpcNameOffset, "Momo"), "runtime cutscene book should write companion NPC name");
    BAHAMUT_REQUIRE(cutsceneBook.clientSends[0].payload[bahamut::protocol::map::kSetCutsceneBookNpcNameOffset + 4] == 0, "runtime cutscene book should zero terminate by payload padding");
}

TEST_CASE("Inn replay talk delegates and ends after the client return", "[map][lua][map-runtime-actor-presentation]")
{
    namespace fixtures = bahamut::test::map_lua_runtime;
    using namespace bahamut::map;
    MapSession session                 = fixtures::MakeSession();
    session.character->completedQuests = { 110001 };
    const MapLuaStaticActorEntry actor{
        MakeNpcActorId(session.zoneId, 7), "inn_replay_probe", 1080120, "chara/npc/populace/PopulaceCutScenePlayer", "PopulaceCutScenePlayer"
    };
    session.currentEventOwner = actor.actorId;
    session.currentEventType  = 2;
    session.currentEventName  = "talkDefault";
    session.streamedActorIds.push_back(actor.actorId);

    bahamut::lua::LuaHost host(fixtures::ProjectScriptsRoot());
    REQUIRE(host.PreloadGlobalScript().Succeeded());
    LuaHostMapRuntime         runtime(host, fixtures::ProjectStaticActors(), { actor });
    const MapLuaRuntimeStatus started = runtime.CallEventStartedHook(session, session.zoneId, "sea0Field01");
    REQUIRE(started.Succeeded());
    REQUIRE(started.executed);
    REQUIRE(started.eventCoroutineId != 0);
    REQUIRE(started.runtimeActions.size() == 1);
    CHECK(started.runtimeActions[0].kind == MapLuaRuntimeActionKind::RunEventFunction);
    CHECK(started.runtimeActions[0].eventFunctionName == "processClientTalkEvent");
    CHECK(started.runtimeActions[0].luaParams.empty());

    const MapLuaRuntimeStatus finished = runtime.ResumeEventCoroutine(
        session, session.zoneId, "sea0Field01", started.eventCoroutineId, {});
    REQUIRE(finished.Succeeded());
    REQUIRE(finished.runtimeActions.size() == 1);
    CHECK(finished.runtimeActions[0].kind == MapLuaRuntimeActionKind::EndEvent);
    CHECK(session.character->completedQuests == std::vector<std::uint32_t>{ 110001 });
}

// The naming area's spawn record covers the whole companion band, so it carries
// no model id and no appearance ids; the actor's own actor_class_graphic row is
// the only appearance it can spawn with.
TEST_CASE("Map runtime streams content actor graphic appearance", "[map][map-runtime-actor-presentation]")
{
    constexpr std::uint32_t kCompanionClassId = 1070005;
    constexpr std::uint32_t kCompanionModelId = 3;
    constexpr std::size_t   kAppearanceSlot   = 1;
    constexpr std::uint32_t kAppearanceValue  = 0x04000021;
    constexpr std::size_t   kModelIdOffset    = 0x00;

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(181));
    bahamut::map::ZoneRegistry zoneRegistry;
    (void)zoneRegistry.AddZone(MakeZone(181, "wil0Event01"));

    FakeMapLuaRuntime luaRuntime;
    luaRuntime.runtimeActionHook   = bahamut::map::MapLuaHookKind::OnLogin;
    luaRuntime.contentHookExecuted = true;

    const std::uint32_t directorActorId = bahamut::map::MakeDirectorActorId(181, 0);
    const std::uint32_t contentActorId  = bahamut::map::MakeNpcActorId(181, 1);

    bahamut::map::MapLuaRuntimeAction createContentArea;
    createContentArea.kind          = bahamut::map::MapLuaRuntimeActionKind::ZoneCreateContentArea;
    createContentArea.actorId       = directorActorId;
    createContentArea.memberActorId = 0x100;
    createContentArea.contentAreaClassPath =
        "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    createContentArea.contentAreaContentScript = "Man200Naming";
    createContentArea.contentAreaName          = "SimpleContent30080";
    createContentArea.directorPath             = "Quest/QuestDirectorMan200";

    bahamut::map::MapLuaRuntimeAction spawnActor;
    spawnActor.kind                    = bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnActor;
    spawnActor.contentAreaId           = 0;
    spawnActor.actorId                 = contentActorId;
    spawnActor.contentActorClassId     = kCompanionClassId;
    spawnActor.contentActorUniqueId    = "Path_Companion";
    spawnActor.contentActorPosition    = bahamut::map::CharacterPosition{ -203.470, 0.000, -159.578, 1.552 };
    spawnActor.contentActorDisplayName = "Momo";

    luaRuntime.runtimeActions                              = { createContentArea };
    luaRuntime.contentRuntimeActionsByFunction["onCreate"] = { spawnActor };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetBattleNpcAppearances(
        { { kCompanionClassId, MakeSnpcGraphicRow(5U, kCompanionModelId) } });

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "companion appearance stream should build");

    bahamut::map::MapRuntimeResult loginResult = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(loginResult.Succeeded(), "companion appearance login should process");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->contentAreas.size() == 1 && session->contentAreas[0].spawnedActors.size() == 1), "the onCreate hook should spawn the companion");

    session->character->currentPrivateArea     = "SimpleContent30080";
    session->character->currentPrivateAreaType = 1;

    std::optional<bahamut::protocol::SubPacket> move =
        BuildPositionUpdatePacket(0x100, -200.262F, 0.0F, -159.890F, -1.568F, 2);
    BAHAMUT_REQUIRE(move.has_value(), "companion appearance move packet should build");

    bahamut::map::MapRuntimeResult streamResult = ProcessClientPacket(runtime, *move);
    BAHAMUT_REQUIRE(streamResult.Succeeded(), "companion appearance stream tick should process");
    BAHAMUT_REQUIRE(ContainsAddActorFromSource(streamResult.clientSends, contentActorId), "the content stream should ship the companion");

    const bahamut::protocol::SubPacket* appearance = nullptr;
    for (const bahamut::protocol::SubPacket& packet : streamResult.clientSends)
    {
        if (packet.header.sourceId == contentActorId &&
            HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorAppearance))
        {
            appearance = &packet;
        }
    }
    const std::optional<std::uint32_t> slot = FindSetActorAppearanceSlotFromSource(
        streamResult.clientSends,
        contentActorId,
        kAppearanceSlot);

    BAHAMUT_REQUIRE(appearance != nullptr, "the companion spawn should carry a SetActorAppearance packet");
    BAHAMUT_REQUIRE(ReadUInt32At(appearance->payload, kModelIdOffset) == kCompanionModelId, "the companion should spawn with the graphic row model id, not zero");
    BAHAMUT_REQUIRE((slot.has_value() && *slot == kAppearanceValue), "the companion should spawn with the graphic row appearance ids");
}

// spawnActor's trailing display name is how the naming scene shows the nickname
// the player just chose, so it has to reach the 0x013D name packet.
TEST_CASE("Map runtime streams a content actor custom display name", "[map][map-runtime-actor-presentation]")
{
    constexpr std::uint32_t kCompanionClassId = 1070005;
    constexpr std::size_t   kNameIdOffset     = 0x00;
    constexpr std::size_t   kNameOffset       = 0x04;

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(181));
    bahamut::map::ZoneRegistry zoneRegistry;
    (void)zoneRegistry.AddZone(MakeZone(181, "wil0Event01"));

    FakeMapLuaRuntime luaRuntime;
    luaRuntime.runtimeActionHook   = bahamut::map::MapLuaHookKind::OnLogin;
    luaRuntime.contentHookExecuted = true;

    const std::uint32_t directorActorId = bahamut::map::MakeDirectorActorId(181, 0);
    const std::uint32_t contentActorId  = bahamut::map::MakeNpcActorId(181, 1);

    bahamut::map::MapLuaRuntimeAction createContentArea;
    createContentArea.kind          = bahamut::map::MapLuaRuntimeActionKind::ZoneCreateContentArea;
    createContentArea.actorId       = directorActorId;
    createContentArea.memberActorId = 0x100;
    createContentArea.contentAreaClassPath =
        "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    createContentArea.contentAreaContentScript = "Man200Naming";
    createContentArea.contentAreaName          = "SimpleContent30080";
    createContentArea.directorPath             = "Quest/QuestDirectorMan200";

    bahamut::map::MapLuaRuntimeAction spawnActor;
    spawnActor.kind                    = bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnActor;
    spawnActor.contentAreaId           = 0;
    spawnActor.actorId                 = contentActorId;
    spawnActor.contentActorClassId     = kCompanionClassId;
    spawnActor.contentActorUniqueId    = "Path_Companion";
    spawnActor.contentActorPosition    = bahamut::map::CharacterPosition{ -203.470, 0.000, -159.578, 1.552 };
    spawnActor.contentActorDisplayName = "Momo";

    luaRuntime.runtimeActions                              = { createContentArea };
    luaRuntime.contentRuntimeActionsByFunction["onCreate"] = { spawnActor };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetBattleNpcAppearances({ { kCompanionClassId, MakeSnpcGraphicRow(5U, 3U) } });

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "companion display name stream should build");

    bahamut::map::MapRuntimeResult loginResult = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(loginResult.Succeeded(), "companion display name login should process");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->contentAreas.size() == 1 && session->contentAreas[0].spawnedActors.size() == 1), "the onCreate hook should spawn the companion");
    BAHAMUT_REQUIRE(session->contentAreas[0].spawnedActors[0].customDisplayName == "Momo", "the spawned content actor should carry the display name the Lua call passed");

    session->character->currentPrivateArea     = "SimpleContent30080";
    session->character->currentPrivateAreaType = 1;

    std::optional<bahamut::protocol::SubPacket> move =
        BuildPositionUpdatePacket(0x100, -200.262F, 0.0F, -159.890F, -1.568F, 2);
    BAHAMUT_REQUIRE(move.has_value(), "companion display name move packet should build");

    bahamut::map::MapRuntimeResult streamResult = ProcessClientPacket(runtime, *move);
    BAHAMUT_REQUIRE(streamResult.Succeeded(), "companion display name stream tick should process");

    const bahamut::protocol::SubPacket* actorName = nullptr;
    for (const bahamut::protocol::SubPacket& packet : streamResult.clientSends)
    {
        if (packet.header.sourceId == contentActorId &&
            HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetDisplayName))
        {
            actorName = &packet;
        }
    }

    BAHAMUT_REQUIRE(actorName != nullptr, "the companion spawn should carry a SetDisplayName packet");
    BAHAMUT_REQUIRE(ReadUInt32At(actorName->payload, kNameIdOffset) == bahamut::protocol::map::kSetDisplayNameCustomNameId, "a custom display name should ship the custom name id");
    BAHAMUT_REQUIRE(PayloadMatchesString(*actorName, kNameOffset, "Momo"), "the spawn should write the display name the Lua call passed");
}

TEST_CASE("Map runtime rejects a player dream without an actor", "[map][map-runtime-actor-presentation]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.SetPlayerDream(0x100, 0, 0x16, 3);

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime player dream should reject missing actor");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::MissingEventTarget, "runtime player dream should report missing target");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime player dream should not send without actor");
}

TEST_CASE("Map runtime sends root helper packets", "[map][map-runtime-actor-presentation]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult message =
        runtime.SendMessage(
            0x100,
            0x300,
            bahamut::protocol::map::kMessageTypeGeneralInfo,
            "Aldric",
            "hello");
    const std::vector<std::uint8_t> gameMessageParams = {
        0x00,
        0xE5,
        0x0A,
        0x00,
        0x00,
        0x00,
        0x01,
        0x00,
        0x00,
        0x00,
        bahamut::protocol::game::support::LUA_PARAM_END
    };
    bahamut::map::EventRuntimeResult gameMessage =
        runtime.SendGameMessage(
            0x100,
            0x300,
            0x400,
            25061,
            bahamut::protocol::map::kMessageTypeSystem,
            gameMessageParams);
    bahamut::map::EventRuntimeResult gameMessageWithActor =
        runtime.SendGameMessageWithActor(
            0x100,
            0x300,
            0x100,
            0x400,
            25061,
            bahamut::protocol::map::kMessageTypeSystem,
            gameMessageParams);
    bahamut::map::EventRuntimeResult gameMessageCustomSender =
        runtime.SendGameMessageCustomSender(
            0x100,
            0x300,
            0x400,
            25075,
            "custom",
            bahamut::protocol::map::kMessageTypeSystem,
            gameMessageParams);
    bahamut::map::EventRuntimeResult gameMessageDisplayIdSender =
        runtime.SendGameMessageDisplayIdSender(
            0x100,
            0x300,
            0x400,
            25071,
            12345,
            bahamut::protocol::map::kMessageTypeSystem,
            gameMessageParams);
    bahamut::map::EventRuntimeResult pong =
        runtime.Pong(0x100, 0x300, 0x11223344);
    bahamut::map::EventRuntimeResult unknown0x02 =
        runtime.Unknown0x02(0x100, 0x300);
    bahamut::map::EventRuntimeResult logout =
        runtime.Logout(0x100, 0x300);
    bahamut::map::EventRuntimeResult quit =
        runtime.Quit(0x100, 0x300);

    BAHAMUT_REQUIRE(message.Succeeded(), "runtime send message should succeed");
    BAHAMUT_REQUIRE(message.clientSends.size() == 1, "runtime send message should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(message.clientSends[0], bahamut::protocol::MapServerOpcode::SendMessage), "runtime send message should send SendMessage");
    BAHAMUT_REQUIRE(message.clientSends[0].header.sourceId == 0x300, "runtime send message should write source actor");
    BAHAMUT_REQUIRE(message.clientSends[0].payload.size() == bahamut::protocol::map::kSendMessagePayloadSize, "runtime send message should use payload size");
    BAHAMUT_REQUIRE(PayloadMatchesString(message.clientSends[0], 0x00, "Aldric"), "runtime send message should write sender");
    BAHAMUT_REQUIRE(ReadUInt32At(message.clientSends[0].payload, 0x20) == bahamut::protocol::map::kMessageTypeGeneralInfo, "runtime send message should write message type");
    BAHAMUT_REQUIRE(PayloadMatchesString(message.clientSends[0], 0x24, "hello"), "runtime send message should write text");
    BAHAMUT_REQUIRE(gameMessage.Succeeded(), "runtime send game message should succeed");
    BAHAMUT_REQUIRE(gameMessage.clientSends.size() == 1, "runtime send game message should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(gameMessage.clientSends[0], bahamut::protocol::MapServerOpcode::GameMessageWithoutActor3), "runtime send game message should choose param opcode");
    BAHAMUT_REQUIRE(gameMessage.clientSends[0].header.sourceId == 0x300, "runtime send game message should write source actor");
    BAHAMUT_REQUIRE(gameMessage.clientSends[0].payload.size() == bahamut::protocol::map::kGameMessageWithoutActor3PayloadSize, "runtime send game message should use payload size");
    BAHAMUT_REQUIRE(ReadUInt32At(gameMessage.clientSends[0].payload, bahamut::protocol::map::kGameMessageWithoutActorTextOwnerOffset) == 0x400, "runtime send game message should write text owner");
    BAHAMUT_REQUIRE(ReadUInt16At(gameMessage.clientSends[0].payload, bahamut::protocol::map::kGameMessageWithoutActorTextIdOffset) == 25061, "runtime send game message should write text id");
    BAHAMUT_REQUIRE(ReadUInt16At(gameMessage.clientSends[0].payload, bahamut::protocol::map::kGameMessageWithoutActorLogOffset) == bahamut::protocol::map::kMessageTypeSystem, "runtime send game message should write log id");
    BAHAMUT_REQUIRE(gameMessage.clientSends[0].payload[bahamut::protocol::map::kGameMessageWithoutActorLuaParamsOffset] == 0x00, "runtime send game message should write first Lua param type");
    BAHAMUT_REQUIRE(ReadUInt32At(gameMessage.clientSends[0].payload, bahamut::protocol::map::kGameMessageWithoutActorLuaParamsOffset + 1) == 2789, "runtime send game message should write first Lua param");
    BAHAMUT_REQUIRE(gameMessageWithActor.Succeeded(), "runtime send game message with actor should succeed");
    BAHAMUT_REQUIRE(gameMessageWithActor.clientSends.size() == 1, "runtime send game message with actor should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(gameMessageWithActor.clientSends[0], bahamut::protocol::MapServerOpcode::GameMessageWithActor3), "runtime send game message with actor should choose param opcode");
    BAHAMUT_REQUIRE(gameMessageWithActor.clientSends[0].header.sourceId == 0x300, "runtime send game message with actor should write packet source actor");
    BAHAMUT_REQUIRE(gameMessageWithActor.clientSends[0].payload.size() == bahamut::protocol::map::kGameMessageWithActor3PayloadSize, "runtime send game message with actor should use payload size");
    BAHAMUT_REQUIRE(ReadUInt32At(gameMessageWithActor.clientSends[0].payload, bahamut::protocol::map::kGameMessageWithActorActorOffset) == 0x100, "runtime send game message with actor should write message actor");
    BAHAMUT_REQUIRE(ReadUInt32At(gameMessageWithActor.clientSends[0].payload, bahamut::protocol::map::kGameMessageWithActorTextOwnerOffset) == 0x400, "runtime send game message with actor should write text owner");
    BAHAMUT_REQUIRE(ReadUInt16At(gameMessageWithActor.clientSends[0].payload, bahamut::protocol::map::kGameMessageWithActorTextIdOffset) == 25061, "runtime send game message with actor should write text id");
    BAHAMUT_REQUIRE(ReadUInt16At(gameMessageWithActor.clientSends[0].payload, bahamut::protocol::map::kGameMessageWithActorLogOffset) == bahamut::protocol::map::kMessageTypeSystem, "runtime send game message with actor should write log id");
    BAHAMUT_REQUIRE(gameMessageWithActor.clientSends[0].payload[bahamut::protocol::map::kGameMessageWithActorLuaParamsOffset] == 0x00, "runtime send game message with actor should write first Lua param type");
    BAHAMUT_REQUIRE(ReadUInt32At(gameMessageWithActor.clientSends[0].payload, bahamut::protocol::map::kGameMessageWithActorLuaParamsOffset + 1) == 2789, "runtime send game message with actor should write first Lua param");
    BAHAMUT_REQUIRE(gameMessageCustomSender.Succeeded(), "runtime send custom-sender game message should succeed");
    BAHAMUT_REQUIRE(gameMessageCustomSender.clientSends.size() == 1, "runtime send custom-sender game message should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(gameMessageCustomSender.clientSends[0], bahamut::protocol::MapServerOpcode::GameMessageCustomSender3), "runtime send custom-sender game message should choose param opcode");
    BAHAMUT_REQUIRE(gameMessageCustomSender.clientSends[0].header.sourceId == 0x300, "runtime send custom-sender game message should write packet source actor");
    BAHAMUT_REQUIRE(gameMessageCustomSender.clientSends[0].payload.size() == bahamut::protocol::map::kGameMessageCustomSender3PayloadSize, "runtime send custom-sender game message should use payload size");
    BAHAMUT_REQUIRE(ReadUInt32At(gameMessageCustomSender.clientSends[0].payload, bahamut::protocol::map::kGameMessageCustomSenderTextOwnerOffset) == 0x400, "runtime send custom-sender game message should write text owner");
    BAHAMUT_REQUIRE(ReadUInt16At(gameMessageCustomSender.clientSends[0].payload, bahamut::protocol::map::kGameMessageCustomSenderTextIdOffset) == 25075, "runtime send custom-sender game message should write text id");
    BAHAMUT_REQUIRE(ReadUInt16At(gameMessageCustomSender.clientSends[0].payload, bahamut::protocol::map::kGameMessageCustomSenderLogOffset) == bahamut::protocol::map::kMessageTypeSystem, "runtime send custom-sender game message should write log id");
    BAHAMUT_REQUIRE(PayloadMatchesString(gameMessageCustomSender.clientSends[0], bahamut::protocol::map::kGameMessageCustomSenderSenderOffset, "custom"), "runtime send custom-sender game message should write custom sender");
    BAHAMUT_REQUIRE(gameMessageCustomSender.clientSends[0].payload[bahamut::protocol::map::kGameMessageCustomSenderSenderOffset + bahamut::protocol::map::kGameMessageCustomSenderSize] == 0x00, "runtime send custom-sender game message should write first Lua param type");
    BAHAMUT_REQUIRE(ReadUInt32At(gameMessageCustomSender.clientSends[0].payload, bahamut::protocol::map::kGameMessageCustomSenderSenderOffset + bahamut::protocol::map::kGameMessageCustomSenderSize + 1) == 2789, "runtime send custom-sender game message should write first Lua param");
    BAHAMUT_REQUIRE(gameMessageDisplayIdSender.Succeeded(), "runtime send display-id-sender game message should succeed");
    BAHAMUT_REQUIRE(gameMessageDisplayIdSender.clientSends.size() == 1, "runtime send display-id-sender game message should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(gameMessageDisplayIdSender.clientSends[0], bahamut::protocol::MapServerOpcode::GameMessageDisplayIdSender3), "runtime send display-id-sender game message should choose param opcode");
    BAHAMUT_REQUIRE(gameMessageDisplayIdSender.clientSends[0].header.sourceId == 0x300, "runtime send display-id-sender game message should write packet source actor");
    BAHAMUT_REQUIRE(gameMessageDisplayIdSender.clientSends[0].payload.size() == bahamut::protocol::map::kGameMessageDisplayIdSender3PayloadSize, "runtime send display-id-sender game message should use payload size");
    BAHAMUT_REQUIRE(ReadUInt32At(gameMessageDisplayIdSender.clientSends[0].payload, bahamut::protocol::map::kGameMessageDisplayIdSenderDisplayIdOffset) == 12345, "runtime send display-id-sender game message should write display id");
    BAHAMUT_REQUIRE(ReadUInt32At(gameMessageDisplayIdSender.clientSends[0].payload, bahamut::protocol::map::kGameMessageDisplayIdSenderTextOwnerOffset) == 0x400, "runtime send display-id-sender game message should write text owner");
    BAHAMUT_REQUIRE(ReadUInt16At(gameMessageDisplayIdSender.clientSends[0].payload, bahamut::protocol::map::kGameMessageDisplayIdSenderTextIdOffset) == 25071, "runtime send display-id-sender game message should write text id");
    BAHAMUT_REQUIRE(ReadUInt16At(gameMessageDisplayIdSender.clientSends[0].payload, bahamut::protocol::map::kGameMessageDisplayIdSenderLogOffset) == bahamut::protocol::map::kMessageTypeSystem, "runtime send display-id-sender game message should write log id");
    BAHAMUT_REQUIRE(gameMessageDisplayIdSender.clientSends[0].payload[bahamut::protocol::map::kGameMessageDisplayIdSenderLuaParamsOffset] == 0x00, "runtime send display-id-sender game message should write first Lua param type");
    BAHAMUT_REQUIRE(ReadUInt32At(gameMessageDisplayIdSender.clientSends[0].payload, bahamut::protocol::map::kGameMessageDisplayIdSenderLuaParamsOffset + 1) == 2789, "runtime send display-id-sender game message should write first Lua param");
    BAHAMUT_REQUIRE(pong.Succeeded(), "runtime pong should succeed");
    BAHAMUT_REQUIRE(pong.clientSends.size() == 1, "runtime pong should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(pong.clientSends[0], bahamut::protocol::MapServerOpcode::Pong), "runtime pong should send Pong");
    BAHAMUT_REQUIRE(pong.clientSends[0].header.sourceId == 0x300, "runtime pong should write source actor");
    BAHAMUT_REQUIRE(pong.clientSends[0].payload.size() == bahamut::protocol::map::kPongPacketPayloadSize, "runtime pong should use payload size");
    BAHAMUT_REQUIRE(ReadUInt32At(pong.clientSends[0].payload, 0x00) == 0x11223344, "runtime pong should echo ping time");
    BAHAMUT_REQUIRE(ReadUInt32At(pong.clientSends[0].payload, 0x04) == bahamut::protocol::map::kPongPacketFixedValue, "runtime pong should write fixed value");
    BAHAMUT_REQUIRE(unknown0x02.Succeeded(), "runtime unknown 0x02 should succeed");
    BAHAMUT_REQUIRE(unknown0x02.clientSends.size() == 1, "runtime unknown 0x02 should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(unknown0x02.clientSends[0], bahamut::protocol::MapServerOpcode::Unknown0x02), "runtime unknown 0x02 should send Unknown0x02");
    BAHAMUT_REQUIRE(unknown0x02.clientSends[0].header.sourceId == 0x300, "runtime unknown 0x02 should write source actor");
    BAHAMUT_REQUIRE(unknown0x02.clientSends[0].payload.size() == bahamut::protocol::map::kUnknown0x02PacketPayloadSize, "runtime unknown 0x02 should use payload size");
    BAHAMUT_REQUIRE(ReadUInt32At(unknown0x02.clientSends[0].payload, bahamut::protocol::map::kUnknown0x02PlayerActorIdOffset) == 0x300, "runtime unknown 0x02 should write player actor id");
    BAHAMUT_REQUIRE(logout.Succeeded(), "runtime logout should succeed");
    BAHAMUT_REQUIRE(logout.clientSends.size() == 1, "runtime logout should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(logout.clientSends[0], bahamut::protocol::MapServerOpcode::Logout), "runtime logout should send Logout");
    BAHAMUT_REQUIRE(logout.clientSends[0].header.sourceId == 0x300, "runtime logout should write source actor");
    BAHAMUT_REQUIRE(logout.clientSends[0].payload.size() == bahamut::protocol::map::kLogoutPacketPayloadSize, "runtime logout should use payload size");
    BAHAMUT_REQUIRE((logout.clientSends[0].payload[0] == 0 && logout.clientSends[0].payload[7] == 0), "runtime logout should zero payload");
    BAHAMUT_REQUIRE(quit.Succeeded(), "runtime quit should succeed");
    BAHAMUT_REQUIRE(quit.clientSends.size() == 1, "runtime quit should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(quit.clientSends[0], bahamut::protocol::MapServerOpcode::Quit), "runtime quit should send Quit");
    BAHAMUT_REQUIRE(quit.clientSends[0].header.sourceId == 0x300, "runtime quit should write source actor");
    BAHAMUT_REQUIRE(quit.clientSends[0].payload.size() == bahamut::protocol::map::kQuitPacketPayloadSize, "runtime quit should use payload size");
    BAHAMUT_REQUIRE((quit.clientSends[0].payload[0] == 0 && quit.clientSends[0].payload[7] == 0), "runtime quit should zero payload");
}

TEST_CASE("Map runtime rejects a root helper without an actor", "[map][map-runtime-actor-presentation]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.SendMessage(
            0x100,
            0,
            bahamut::protocol::map::kMessageTypeGeneralInfo,
            "Aldric",
            "hello");
    bahamut::map::EventRuntimeResult gameMessage =
        runtime.SendGameMessage(
            0x100,
            0,
            0x400,
            25061,
            bahamut::protocol::map::kMessageTypeSystem);
    bahamut::map::EventRuntimeResult gameMessageWithActor =
        runtime.SendGameMessageWithActor(
            0x100,
            0x300,
            0,
            0x400,
            25061,
            bahamut::protocol::map::kMessageTypeSystem);
    bahamut::map::EventRuntimeResult gameMessageCustomSender =
        runtime.SendGameMessageCustomSender(
            0x100,
            0,
            0x400,
            25075,
            "custom",
            bahamut::protocol::map::kMessageTypeSystem);
    bahamut::map::EventRuntimeResult gameMessageDisplayIdSender =
        runtime.SendGameMessageDisplayIdSender(
            0x100,
            0x300,
            0,
            25071,
            12345,
            bahamut::protocol::map::kMessageTypeSystem);

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime root helper should reject missing actor");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::MissingEventTarget, "runtime root helper should report missing target");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime root helper should not send without actor");
    BAHAMUT_REQUIRE(!gameMessage.Succeeded(), "runtime game message should reject missing actor");
    BAHAMUT_REQUIRE(gameMessage.error == bahamut::map::EventRuntimeError::MissingEventTarget, "runtime game message should report missing target");
    BAHAMUT_REQUIRE(gameMessage.clientSends.empty(), "runtime game message should not send without actor");
    BAHAMUT_REQUIRE(!gameMessageWithActor.Succeeded(), "runtime game message with actor should reject missing actor");
    BAHAMUT_REQUIRE(gameMessageWithActor.error == bahamut::map::EventRuntimeError::MissingEventTarget, "runtime game message with actor should report missing target");
    BAHAMUT_REQUIRE(gameMessageWithActor.clientSends.empty(), "runtime game message with actor should not send without actor");
    BAHAMUT_REQUIRE(!gameMessageCustomSender.Succeeded(), "runtime custom-sender game message should reject missing actor");
    BAHAMUT_REQUIRE(gameMessageCustomSender.error == bahamut::map::EventRuntimeError::MissingEventTarget, "runtime custom-sender game message should report missing target");
    BAHAMUT_REQUIRE(gameMessageCustomSender.clientSends.empty(), "runtime custom-sender game message should not send without actor");
    BAHAMUT_REQUIRE(!gameMessageDisplayIdSender.Succeeded(), "runtime display-id-sender game message should reject missing actor");
    BAHAMUT_REQUIRE(gameMessageDisplayIdSender.error == bahamut::map::EventRuntimeError::MissingEventTarget, "runtime display-id-sender game message should report missing target");
    BAHAMUT_REQUIRE(gameMessageDisplayIdSender.clientSends.empty(), "runtime display-id-sender game message should not send without actor");
}

TEST_CASE("Map runtime sets environment packets", "[map][map-runtime-actor-presentation]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult deleteAll =
        runtime.DeleteAllActors(0x100, 0x300);
    bahamut::map::EventRuntimeResult unknown0xE2 =
        runtime.Unknown0xE2(0x100, 0x300, 0x10);
    bahamut::map::EventRuntimeResult dalamud =
        runtime.SetDalamud(0x100, 0x300, 200);
    bahamut::map::EventRuntimeResult music =
        runtime.SetMusic(0x100, 0x300, 64);
    bahamut::map::EventRuntimeResult weather =
        runtime.SetWeather(0x100, 0x300);
    bahamut::map::EventRuntimeResult customWeather =
        runtime.SetWeather(
            0x100,
            0x300,
            bahamut::protocol::map::kSetWeatherDalamudThunder,
            25);
    bahamut::map::EventRuntimeResult map =
        runtime.SetMap(0x100, 0x300, 101, 23001);

    const std::uint64_t expectedMusic =
        64 | (static_cast<std::uint64_t>(bahamut::protocol::map::kSetMusicEffectImmediate) << 16);
    const std::uint64_t expectedWeather =
        static_cast<std::uint64_t>(bahamut::protocol::map::kSetWeatherClear) | (static_cast<std::uint64_t>(bahamut::protocol::map::kSetWeatherTransitionImmediate) << 16);
    const std::uint64_t expectedCustomWeather =
        static_cast<std::uint64_t>(bahamut::protocol::map::kSetWeatherDalamudThunder) | (static_cast<std::uint64_t>(25) << 16);

    BAHAMUT_REQUIRE(deleteAll.Succeeded(), "runtime delete all actors should succeed");
    BAHAMUT_REQUIRE(deleteAll.clientSends.size() == 1, "runtime delete all actors should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(deleteAll.clientSends[0], bahamut::protocol::MapServerOpcode::DeleteAllActors), "runtime delete all actors should send DeleteAllActors");
    BAHAMUT_REQUIRE(deleteAll.clientSends[0].header.sourceId == 0x300, "runtime delete all actors should write source actor");
    BAHAMUT_REQUIRE(deleteAll.clientSends[0].payload.size() == 0x08, "runtime delete all actors should use payload size");
    BAHAMUT_REQUIRE(deleteAll.clientSends[0].payload[0] == 0, "runtime delete all actors should zero payload");
    BAHAMUT_REQUIRE(unknown0xE2.Succeeded(), "runtime unknown 0xE2 should succeed");
    BAHAMUT_REQUIRE(unknown0xE2.clientSends.size() == 1, "runtime unknown 0xE2 should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(unknown0xE2.clientSends[0], bahamut::protocol::MapServerOpcode::Unknown0xE2), "runtime unknown 0xE2 should send Unknown0xE2");
    BAHAMUT_REQUIRE(unknown0xE2.clientSends[0].header.sourceId == 0x300, "runtime unknown 0xE2 should write source actor");
    BAHAMUT_REQUIRE(unknown0xE2.clientSends[0].payload.size() == 0x08, "runtime unknown 0xE2 should use payload size");
    BAHAMUT_REQUIRE(ReadUInt8At(unknown0xE2.clientSends[0].payload, 0x00) == 0x10, "runtime unknown 0xE2 should write low byte value");
    BAHAMUT_REQUIRE(dalamud.Succeeded(), "runtime dalamud should succeed");
    BAHAMUT_REQUIRE(dalamud.clientSends.size() == 1, "runtime dalamud should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(dalamud.clientSends[0], bahamut::protocol::MapServerOpcode::SetDalamud), "runtime dalamud should send setDalamud");
    BAHAMUT_REQUIRE(dalamud.clientSends[0].header.sourceId == 0x300, "runtime dalamud should write source actor");
    BAHAMUT_REQUIRE(dalamud.clientSends[0].payload.size() == 0x08, "runtime dalamud should use payload size");
    BAHAMUT_REQUIRE(ReadUInt32At(dalamud.clientSends[0].payload, 0x00) == 200, "runtime dalamud should write the unsigned level zero-extended");
    BAHAMUT_REQUIRE(music.Succeeded(), "runtime music should succeed");
    BAHAMUT_REQUIRE(music.clientSends.size() == 1, "runtime music should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(music.clientSends[0], bahamut::protocol::MapServerOpcode::SetMusic), "runtime music should send SetMusic");
    BAHAMUT_REQUIRE(music.clientSends[0].header.sourceId == 0, "runtime music should preserve zero source actor");
    BAHAMUT_REQUIRE(music.clientSends[0].payload.size() == 0x08, "runtime music should use payload size");
    BAHAMUT_REQUIRE(ReadUInt64At(music.clientSends[0].payload, 0x00) == expectedMusic, "runtime music should pack music id and mode");
    BAHAMUT_REQUIRE(weather.Succeeded(), "runtime weather should succeed");
    BAHAMUT_REQUIRE(weather.clientSends.size() == 1, "runtime weather should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(weather.clientSends[0], bahamut::protocol::MapServerOpcode::SetWeather), "runtime weather should send SetWeather");
    BAHAMUT_REQUIRE(weather.clientSends[0].header.sourceId == 0, "runtime weather should preserve zero source actor");
    BAHAMUT_REQUIRE(weather.clientSends[0].payload.size() == 0x08, "runtime weather should use payload size");
    BAHAMUT_REQUIRE(ReadUInt64At(weather.clientSends[0].payload, 0x00) == expectedWeather, "runtime weather should pack weather id and transition");
    BAHAMUT_REQUIRE(customWeather.Succeeded(), "runtime custom weather should succeed");
    BAHAMUT_REQUIRE(customWeather.clientSends.size() == 1, "runtime custom weather should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(customWeather.clientSends[0], bahamut::protocol::MapServerOpcode::SetWeather), "runtime custom weather should send SetWeather");
    BAHAMUT_REQUIRE(customWeather.clientSends[0].header.sourceId == 0, "runtime custom weather should preserve zero source actor");
    BAHAMUT_REQUIRE(ReadUInt64At(customWeather.clientSends[0].payload, 0x00) == expectedCustomWeather, "runtime custom weather should pack sourced weather id and transition");
    BAHAMUT_REQUIRE(map.Succeeded(), "runtime map should succeed");
    BAHAMUT_REQUIRE(map.clientSends.size() == 1, "runtime map should send one packet");
    BAHAMUT_REQUIRE(HasOpcode(map.clientSends[0], bahamut::protocol::MapServerOpcode::SetMap), "runtime map should send SetMap");
    BAHAMUT_REQUIRE(map.clientSends[0].header.sourceId == 0x300, "runtime map should write source actor");
    BAHAMUT_REQUIRE(map.clientSends[0].payload.size() == 0x10, "runtime map should use payload size");
    BAHAMUT_REQUIRE(ReadUInt32At(map.clientSends[0].payload, 0x00) == 101, "runtime map should write region id");
    BAHAMUT_REQUIRE(ReadUInt32At(map.clientSends[0].payload, 0x04) == 23001, "runtime map should write zone id");
    BAHAMUT_REQUIRE(ReadUInt32At(map.clientSends[0].payload, 0x08) == bahamut::protocol::map::kSetMapFixedValue, "runtime map should write fixed value");
}

TEST_CASE("Map runtime rejects an environment change without an actor", "[map][map-runtime-actor-presentation]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult result =
        runtime.SetMusic(0x100, 0, 64);

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime environment should reject missing actor");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::MissingEventTarget, "runtime environment should report missing target");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "runtime environment should not send without actor");
}
