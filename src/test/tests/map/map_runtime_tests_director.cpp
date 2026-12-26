#include "harness/require.h"
#include "harness/starter_actions.h"
#include "harness/test_game_messages.h"
#include "map_runtime_tests_common.h"

#include "data/datasets/guildleves/dataset.h"
#include "inventory/guildleve_items.h"
#include "lua/lua_handle_resolver.h"
#include "lua/lua_host_runtime.h"
#include "map/map_runtime_social.h"
#include "map_runtime_internal.h"
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>

// The helpers defined in this file are used by this domain only, so they
// carry internal linkage; anything a second domain needs lives in
// map_runtime_tests_common.h instead of being copied here.

static std::optional<bahamut::protocol::SubPacket> BuildUnknown0x02ReceivePacket(
    std::uint32_t sessionId,
    std::uint32_t unknown)
{
    std::vector<std::uint8_t> payload(
        bahamut::protocol::map::kUnknown0x02ReceivePayloadSize,
        0);
    payload[bahamut::protocol::map::kUnknown0x02ReceiveUnknownOffset] =
        static_cast<std::uint8_t>(unknown & 0xFF);
    payload[bahamut::protocol::map::kUnknown0x02ReceiveUnknownOffset + 1] =
        static_cast<std::uint8_t>((unknown >> 8) & 0xFF);
    payload[bahamut::protocol::map::kUnknown0x02ReceiveUnknownOffset + 2] =
        static_cast<std::uint8_t>((unknown >> 16) & 0xFF);
    payload[bahamut::protocol::map::kUnknown0x02ReceiveUnknownOffset + 3] =
        static_cast<std::uint8_t>((unknown >> 24) & 0xFF);

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Unknown0x02),
        sessionId,
        payload);
}

static bool PayloadMatchesBytes(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset,
    std::span<const std::uint8_t>       value)
{
    if (packet.payload.size() < offset + value.size())
    {
        return false;
    }

    for (std::size_t index = 0; index < value.size(); ++index)
    {
        if (packet.payload[offset + index] != value[index])
        {
            return false;
        }
    }

    return true;
}

static void ExpectAttentionDataPacket(
    const bahamut::protocol::SubPacket& packet,
    std::uint32_t                       actorId,
    std::uint32_t                       textId,
    std::uint32_t                       attentionIndex,
    std::string_view                    messagePrefix)
{
    std::string message(messagePrefix);

    BAHAMUT_REQUIRE(packet.header.sourceId == actorId, message + " should use player actor source");
    BAHAMUT_REQUIRE(HasOpcode(packet, bahamut::protocol::MapServerOpcode::UserData), message + " should use UserData");
    BAHAMUT_REQUIRE(packet.payload.size() == bahamut::protocol::map::kUserDataPayloadSize, message + " should use UserData payload size");
    BAHAMUT_REQUIRE((packet.payload[0] == 0x02 && PayloadMatchesString(packet, 1, "attention")), message + " should write attention channel");
    BAHAMUT_REQUIRE(packet.payload[11] == 0x06, message + " should encode world master as actor");
    BAHAMUT_REQUIRE(ReadBigEndianUInt32At(packet.payload, 12) == bahamut::map::kWorldMasterActorId, message + " should write world master actor");
    BAHAMUT_REQUIRE((packet.payload[16] == 0x02 && packet.payload[17] == 0), message + " should write empty sender string");
    BAHAMUT_REQUIRE((packet.payload[18] == 0x00 && ReadBigEndianUInt32At(packet.payload, 19) == textId), message + " should write attention text id");
    BAHAMUT_REQUIRE((packet.payload[23] == 0x00 && ReadBigEndianUInt32At(packet.payload, 24) == attentionIndex), message + " should write attention argument");
    BAHAMUT_REQUIRE(packet.payload[28] == 0x0F, message + " should terminate Lua params");
}

static std::size_t CountGuildleveProperty(
    std::span<const bahamut::protocol::SubPacket> packets,
    std::uint32_t                                 property)
{
    return static_cast<std::size_t>(std::count_if(
        packets.begin(),
        packets.end(),
        [property](const bahamut::protocol::SubPacket& packet)
        {
            return HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorProperty) &&
                   packet.payload.size() >= 6 && ReadUInt32At(packet.payload, 2) == property;
        }));
}

// True for a work packet whose first record is the property, sent under the target.
static bool IsWorkPacket(
    const bahamut::protocol::SubPacket& packet,
    std::uint32_t                       property,
    std::string_view                    target)
{
    return HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorProperty) &&
           packet.payload.size() >= 6 && ReadUInt32At(packet.payload, 2) == property &&
           packet.payload[0] >= target.size() &&
           PayloadMatchesString(packet, packet.payload[0] + 1 - target.size(), target);
}

TEST_CASE("Login routes Lua director actions", "[map][map-runtime-director]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);

    bahamut::map::MapLuaRuntimeAction createDirector;
    createDirector.kind                    = bahamut::map::MapLuaRuntimeActionKind::ZoneCreateDirector;
    createDirector.actorId                 = directorActorId;
    createDirector.directorPath            = "OpeningDirector";
    createDirector.directorHasContentGroup = false;
    createDirector.luaParams               = { LuaNumber(17), LuaString("seed") };

    bahamut::map::MapLuaRuntimeAction addDirector;
    addDirector.kind    = bahamut::map::MapLuaRuntimeActionKind::AddDirector;
    addDirector.actorId = directorActorId;

    bahamut::map::MapLuaRuntimeAction startDirector;
    startDirector.kind                   = bahamut::map::MapLuaRuntimeActionKind::DirectorStartDirector;
    startDirector.actorId                = directorActorId;
    startDirector.directorSpawnImmediate = true;
    startDirector.luaParams              = { LuaString("start") };

    bahamut::map::MapLuaRuntimeAction setLoginDirector;
    setLoginDirector.kind    = bahamut::map::MapLuaRuntimeActionKind::SetLoginDirector;
    setLoginDirector.actorId = directorActorId;

    luaRuntime.runtimeActions = {
        createDirector,
        addDirector,
        startDirector,
        setLoginDirector
    };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua director setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua director stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua director stream should process");
    BAHAMUT_REQUIRE(result.clientSends.size() == 11, "login Lua director actions should emit immediate director spawn and init packets without event-status enables");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::AddActor), "login Lua director actions should send director AddActor first");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[1], bahamut::protocol::MapServerOpcode::SetNoticeEventCondition), "login Lua director actions should send noticeEvent condition");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[4], bahamut::protocol::MapServerOpcode::SetActorSpeed), "login Lua director actions should send director speed after conditions");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[9], bahamut::protocol::MapServerOpcode::ActorInstantiate), "login Lua director actions should send director ActorInstantiate");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[10], bahamut::protocol::MapServerOpcode::SetActorProperty), "login Lua director actions should send director init packet");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.clientSends[9], 0x24, "OpeningDirector"), "login Lua director actions should bind OpeningDirector class");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.clientSends[9], 0x45, "/Director/OpeningDirector"), "login Lua director actions should bind OpeningDirector class path");
    BAHAMUT_REQUIRE((session != nullptr && session->directors.size() == 1), "login Lua director actions should create one modeled director");
    BAHAMUT_REQUIRE((session != nullptr && session->nextDirectorId == 1), "login Lua director actions should advance director id");
    BAHAMUT_REQUIRE((session != nullptr && session->loginDirectorActorId == directorActorId), "login Lua director actions should set login director");
    BAHAMUT_REQUIRE((session != nullptr && session->directors[0].directorId == 0), "login Lua director actions should preserve local director id");
    BAHAMUT_REQUIRE((session != nullptr && session->directors[0].actorId == directorActorId), "login Lua director actions should preserve actor id");
    BAHAMUT_REQUIRE((session != nullptr && session->directors[0].zoneId == 23001), "login Lua director actions should preserve zone id");
    BAHAMUT_REQUIRE((session != nullptr && session->directors[0].scriptPath == "OpeningDirector"), "login Lua director actions should preserve script path");
    BAHAMUT_REQUIRE((session != nullptr && !session->directors[0].hasContentGroup), "login Lua director actions should preserve content group flag");
    BAHAMUT_REQUIRE((session != nullptr && session->nextContentGroupId == bahamut::map::kFirstContentGroupId), "login Lua director actions without content groups should not allocate group ids");
    BAHAMUT_REQUIRE((session != nullptr && session->contentGroups.empty()), "login Lua director actions without content groups should not create groups");
    BAHAMUT_REQUIRE((session != nullptr && session->directors[0].isOwned), "login Lua director actions should mark director owned");
    BAHAMUT_REQUIRE((session != nullptr && session->directors[0].memberActorIds == std::vector<std::uint32_t>({ 0x100 })), "login Lua addDirector should add the player member");
    BAHAMUT_REQUIRE((session != nullptr && session->directors[0].isStarted), "login Lua director actions should mark director started");
    BAHAMUT_REQUIRE((session != nullptr && session->directors[0].spawnImmediate), "login Lua director actions should preserve startDirector spawn flag");
    BAHAMUT_REQUIRE((session != nullptr && session->directors[0].isLoginDirector), "login Lua director actions should mark login director");
    BAHAMUT_REQUIRE((session != nullptr && session->directors[0].encodedCreateParams == std::vector<std::uint8_t>({ 0x00, 0x00, 0x00, 0x00, 0x11, 0x02, 's', 'e', 'e', 'd', 0x00, 0x0F })), "login Lua director actions should encode createDirector params");
    BAHAMUT_REQUIRE((session != nullptr && session->directors[0].encodedStartParams == std::vector<std::uint8_t>({ 0x02, 's', 't', 'a', 'r', 't', 0x00, 0x0F })), "login Lua director actions should encode startDirector params");
}

TEST_CASE("Login routes the Guildleve lifecycle", "[map][map-runtime-director]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.regionalGuildleves.push_back({ 0, 120, false, false });
    character.regionalGuildleves.back().aimTargets[2] = 7;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(
        std::move(character));
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);

    bahamut::map::MapLuaRuntimeAction create;
    create.kind =
        bahamut::map::MapLuaRuntimeActionKind::ZoneCreateGuildleveDirector;
    create.actorId             = directorActorId;
    create.memberActorId       = 0x100;
    create.guildleveId         = 120;
    create.guildleveDifficulty = 3;
    create.directorPath        = "Guildleve/PrivateGLBattleOrbNormal";

    bahamut::map::MapLuaGuildleveDefinition definition;
    definition.catalog.guildleveId = create.guildleveId;
    definition.catalog.aim3        = 7;
    definition.directorPath        = create.directorPath;
    luaRuntime.guildleveDefinitions.emplace(create.guildleveId, std::move(definition));

    bahamut::map::MapLuaRuntimeAction add;
    add.kind    = bahamut::map::MapLuaRuntimeActionKind::AddDirector;
    add.actorId = directorActorId;

    bahamut::map::MapLuaRuntimeAction startDirector;
    startDirector.kind =
        bahamut::map::MapLuaRuntimeActionKind::DirectorStartDirector;
    startDirector.actorId                = directorActorId;
    startDirector.directorSpawnImmediate = true;

    bahamut::map::MapLuaRuntimeAction startGuildleve;
    startGuildleve.kind =
        bahamut::map::MapLuaRuntimeActionKind::DirectorStartGuildleve;
    startGuildleve.actorId = directorActorId;

    bahamut::map::MapLuaRuntimeAction sync;
    sync.kind =
        bahamut::map::MapLuaRuntimeActionKind::DirectorSyncGuildleve;
    sync.actorId = directorActorId;

    bahamut::map::MapLuaRuntimeAction aim;
    aim.kind =
        bahamut::map::MapLuaRuntimeActionKind::DirectorUpdateGuildleveAim;
    aim.actorId           = directorActorId;
    aim.guildleveIndex    = 2;
    aim.guildleveAimValue = 7;

    bahamut::map::MapLuaRuntimeAction marker;
    marker.kind =
        bahamut::map::MapLuaRuntimeActionKind::DirectorUpdateGuildleveMarkers;
    marker.actorId                 = directorActorId;
    marker.guildleveIndex          = 2;
    marker.guildleveMarkerPosition = { 1.500, 2.250, -3.500, 0.000 };

    bahamut::map::MapLuaRuntimeAction end;
    end.kind =
        bahamut::map::MapLuaRuntimeActionKind::DirectorEndGuildleve;
    end.actorId            = directorActorId;
    end.guildleveSucceeded = true;

    luaRuntime.runtimeActions = {
        create,
        add,
        startDirector,
        startGuildleve,
        sync,
        aim,
        marker,
        end
    };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    const std::optional<bahamut::protocol::SubPacket> login =
        BuildLanguageCodePacket(0x100, 1);
    const std::optional<std::vector<std::uint8_t>> bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "guildleve lifecycle setup stream should build");

    const bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session =
        runtime.Sessions().GetSession(0x100);
    const bahamut::map::CharacterLoadResult reloaded =
        bahamut::map::LoadCharacterCore(0x100);
    const auto saves = characterInterface.db.callsMatching(
        bahamut::map::kSaveCharacterRegionalGuildleveSql);
    BAHAMUT_REQUIRE(result.Succeeded(), "guildleve lifecycle should process");
    BAHAMUT_REQUIRE((session != nullptr && session->directors.size() == 1 && session->directors[0].guildleve.has_value() && session->directors[0].scriptPath == "Guildleve/PrivateGLBattleOrbNormal"), "guildleve lifecycle should retain its active director");
    BAHAMUT_REQUIRE(saves.size() == 3, "guildleve start, progress, and completion should each persist the journal");
    BAHAMUT_REQUIRE((!ParamAs<bool>(saves[0].params[0]) && ParamAs<bool>(saves[0].params[1]) && ParamAs<bool>(saves[2].params[0]) && ParamAs<bool>(saves[2].params[1])), "guildleve lifecycle should persist active then completed flags");
    BAHAMUT_REQUIRE((reloaded.Succeeded() && reloaded.character->regionalGuildleves.size() == 1 && reloaded.character->regionalGuildleves[0].abandoned && reloaded.character->regionalGuildleves[0].completed), "guildleve completion should survive a character reload");
    BAHAMUT_REQUIRE(result.clientSends.size() >= 11, "guildleve lifecycle should emit its property projections");

    const auto& guildleve    = *session->directors[0].guildleve;
    const auto& sends        = result.clientSends;
    const auto& startPacket  = sends[sends.size() - 11];
    const auto& syncClock    = sends[sends.size() - 8];
    const auto& syncSignal   = sends[sends.size() - 7];
    const auto& aimPacket    = sends[sends.size() - 6];
    const auto& markerPacket = sends[sends.size() - 5];
    const auto& banner       = sends[sends.size() - 4];
    const auto& notice       = sends[sends.size() - 3];
    const auto& finishPacket = sends[sends.size() - 2];
    const auto& clockOff     = sends[sends.size() - 1];

    BAHAMUT_REQUIRE(banner.GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::UserData), "completion should raise the attention banner before the finish signal");
    BAHAMUT_REQUIRE(bahamut::test::CountGameMessages(std::array{ notice }, 50023) == 1, "completion should log the notice before the finish signal");
    BAHAMUT_REQUIRE((guildleve.phase == bahamut::map::MapDirectorState::Guildleve::Phase::Completed && guildleve.startTime == 0 && guildleve.signal == 0xFF && guildleve.completionTime > 0), "guildleve lifecycle should retain the completion state");
    BAHAMUT_REQUIRE(guildleve.aimNumNow[2] == 7, "guildleve lifecycle should map Lua aim index 2 to slot 2");
    BAHAMUT_REQUIRE((guildleve.markers[2].x == 1.5 && guildleve.markers[2].y == 2.25 && guildleve.markers[2].z == -3.5), "guildleve lifecycle should map Lua marker index 2 to slot 2");
    BAHAMUT_REQUIRE((session->character->regionalGuildleves[0].abandoned && session->character->regionalGuildleves[0].completed), "guildleve completion should update established journal flags");
    BAHAMUT_REQUIRE(CountOpcode(sends, bahamut::protocol::MapServerOpcode::SynchGroupWorkValues) == 0, "guildleve lifecycle should not use SharedWork projection");
    BAHAMUT_REQUIRE((IsWorkPacket(startPacket, bahamut::protocol::map::kGuildleveStartTimeProperty, bahamut::protocol::map::kGuildleveStartTarget) && ReadUInt32At(startPacket.payload, 6) > 0), "startGuildleve should project nonzero startTime under the start target");
    BAHAMUT_REQUIRE((IsWorkPacket(syncClock, bahamut::protocol::map::kGuildleveStartTimeProperty, bahamut::protocol::map::kGuildleveStartTarget) && ReadUInt32At(syncClock.payload, 6) > 0), "a live resync should send the running clock before the signal");
    BAHAMUT_REQUIRE((IsWorkPacket(syncSignal, bahamut::protocol::map::kGuildleveSignalProperty, bahamut::protocol::map::kGuildleveSignalTarget)), "a live resync should send the signal under the signal target");
    BAHAMUT_REQUIRE((ReadUInt32At(aimPacket.payload, 2) == bahamut::protocol::map::kGuildleveAimNumNowProperties[2] && ReadUInt8At(aimPacket.payload, 6) == 7 && PayloadMatchesString(aimPacket, 8, bahamut::protocol::map::kGuildleveInfoTarget)), "updateAimNumNow should preserve Lua index 2 on the wire");
    BAHAMUT_REQUIRE((ReadUInt32At(markerPacket.payload, 2) == bahamut::protocol::map::kGuildleveMarkerProperties[2][0] && ReadFloat32At(markerPacket.payload, 6) == 1.5F && ReadUInt32At(markerPacket.payload, 11) == bahamut::protocol::map::kGuildleveMarkerProperties[2][1] && ReadFloat32At(markerPacket.payload, 15) == 2.25F && ReadUInt32At(markerPacket.payload, 20) == bahamut::protocol::map::kGuildleveMarkerProperties[2][2] && ReadFloat32At(markerPacket.payload, 24) == -3.5F && PayloadMatchesString(markerPacket, 29, bahamut::protocol::map::kGuildleveMarkerTarget)), "updateMarkers should preserve Lua index 2 on the wire");
    BAHAMUT_REQUIRE((IsWorkPacket(finishPacket, bahamut::protocol::map::kGuildleveSignalProperty, bahamut::protocol::map::kGuildleveSignalTarget) && ReadUInt8At(finishPacket.payload, 6) == 0xFF), "endGuildleve should project the finish signal first");
    BAHAMUT_REQUIRE((IsWorkPacket(clockOff, bahamut::protocol::map::kGuildleveStartTimeProperty, bahamut::protocol::map::kGuildleveStartTarget) && ReadUInt32At(clockOff.payload, 6) == 0), "endGuildleve should then clear startTime under the start target");
}

TEST_CASE("Login fails closed when Guildleve end returns false", "[map][map-runtime-director]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.regionalGuildleves.push_back({ 0, 120, false, false });
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(std::move(character));
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;
    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);

    bahamut::map::MapLuaRuntimeAction create;
    create.kind =
        bahamut::map::MapLuaRuntimeActionKind::ZoneCreateGuildleveDirector;
    create.actorId       = directorActorId;
    create.memberActorId = 0x100;
    create.guildleveId   = 120;
    create.directorPath  = "Guildleve/GuildleveCommon";

    bahamut::map::MapLuaGuildleveDefinition definition;
    definition.catalog.guildleveId = create.guildleveId;
    definition.directorPath        = create.directorPath;
    luaRuntime.guildleveDefinitions.emplace(create.guildleveId, std::move(definition));

    bahamut::map::MapLuaRuntimeAction add;
    add.kind    = bahamut::map::MapLuaRuntimeActionKind::AddDirector;
    add.actorId = directorActorId;

    bahamut::map::MapLuaRuntimeAction startDirector;
    startDirector.kind =
        bahamut::map::MapLuaRuntimeActionKind::DirectorStartDirector;
    startDirector.actorId = directorActorId;

    bahamut::map::MapLuaRuntimeAction startGuildleve;
    startGuildleve.kind =
        bahamut::map::MapLuaRuntimeActionKind::DirectorStartGuildleve;
    startGuildleve.actorId = directorActorId;

    bahamut::map::MapLuaRuntimeAction end;
    end.kind =
        bahamut::map::MapLuaRuntimeActionKind::DirectorEndGuildleve;
    end.actorId            = directorActorId;
    end.guildleveSucceeded = false;

    luaRuntime.runtimeActions = {
        create, add, startDirector, startGuildleve, end
    };
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    const auto login = BuildLanguageCodePacket(0x100, 1);
    const auto bytes = login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "guildleve false-end setup stream should build");

    const bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session =
        runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(!result.Succeeded(), "endGuildleve(false) should fail closed");
    BAHAMUT_REQUIRE(result.luaRuntimeStatus.error == bahamut::map::MapLuaRuntimeError::ActionFailed, "endGuildleve(false) should use the runtime action failure contract");
    BAHAMUT_REQUIRE((session != nullptr && session->directors.size() == 1 && session->directors[0].guildleve->phase == bahamut::map::MapDirectorState::Guildleve::Phase::Started && session->directors[0].guildleve->signal == 0), "endGuildleve(false) should leave started state unchanged");
    BAHAMUT_REQUIRE(CountOpcode(result.clientSends, bahamut::protocol::MapServerOpcode::SetActorProperty) == 1, "endGuildleve(false) should emit no failure projection");
}

// The camp gate belongs to a player's hook; the GM command skips only it, as the GM flow test shows.
TEST_CASE("Guildleve director creation still needs the camp for a player hook", "[map][guildleve][map-runtime-director]")
{
    // The marker zone is the character's zone, then another zone.
    const std::uint32_t markerZone = GENERATE(std::uint32_t{ 23001 }, std::uint32_t{ 99 });
    INFO(markerZone);
    bahamut::map::CharacterCore character = MakeCharacter();
    character.regionalGuildleves.push_back({ 0, 120, false, false });
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction create;
    create.kind               = bahamut::map::MapLuaRuntimeActionKind::ZoneCreateGuildleveDirector;
    create.actorId            = bahamut::map::MakeDirectorActorId(23001, 0);
    create.memberActorId      = 0x100;
    create.guildleveId        = 120;
    create.directorPath       = "Guildleve/GuildleveCommon";
    luaRuntime.runtimeActions = { create };

    bahamut::map::MapLuaGuildleveDefinition definition;
    definition.catalog.guildleveId = create.guildleveId;
    definition.catalog.classType   = 1;
    definition.catalog.level       = 1;
    definition.directorPath        = create.directorPath;
    auto placement                 = std::make_shared<bahamut::map::data::guildleves::Placement>();
    placement->markers[0].zoneId   = markerZone;
    definition.catalog.placement   = placement;
    luaRuntime.guildleveDefinitions.emplace(create.guildleveId, std::move(definition));

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    const auto                     login = BuildLanguageCodePacket(0x100, 1);
    const auto                     bytes = login.has_value() ? MakeStream({ *login }) : std::nullopt;
    REQUIRE(bytes.has_value());
    const auto result  = RunControlThenClientStream(runtime, runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }), *bytes);
    const auto session = runtime.Sessions().GetSession(0x100);
    // No camp is the event owner, so the player gate refuses even in the marker zone.
    CHECK_FALSE(result.Succeeded());
    REQUIRE(session != nullptr);
    CHECK(session->directors.empty());
}

enum class GuildlevePersistenceFailurePoint
{
    Start,
    End,
    Abandon
};

static void TestLoginRuntimeFailsClosedGuildlevePersistence(
    GuildlevePersistenceFailurePoint failurePoint)
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.regionalGuildleves.push_back({ 0, 120, false, false });
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(
        std::move(character));
    const auto failWrite = [&]()
    {
        characterInterface.db.onFailureOnce(std::string(bahamut::map::kSaveCharacterRegionalGuildleveSql), 0);
    };
    std::function<void()> failAfterStart;
    if (failurePoint == GuildlevePersistenceFailurePoint::Start)
    {
        failWrite();
    }
    else
    {
        // Admission also saves; install the failure after the actual start write.
        failAfterStart = [&]()
        {
            if (characterInterface.db.callsMatching(bahamut::map::kSaveCharacterRegionalGuildleveSql).empty())
            {
                characterInterface.db.onNextCommit(failAfterStart);
            }
            else
            {
                failWrite();
            }
        };
        characterInterface.db.onNextCommit(failAfterStart);
    }

    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;
    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);

    bahamut::map::MapLuaRuntimeAction create;
    create.kind =
        bahamut::map::MapLuaRuntimeActionKind::ZoneCreateGuildleveDirector;
    create.actorId       = directorActorId;
    create.memberActorId = 0x100;
    create.guildleveId   = 120;
    create.directorPath  = "Guildleve/GuildleveCommon";

    bahamut::map::MapLuaGuildleveDefinition definition;
    definition.catalog.guildleveId = create.guildleveId;
    definition.directorPath        = create.directorPath;
    luaRuntime.guildleveDefinitions.emplace(create.guildleveId, std::move(definition));

    bahamut::map::MapLuaRuntimeAction add;
    add.kind    = bahamut::map::MapLuaRuntimeActionKind::AddDirector;
    add.actorId = directorActorId;

    bahamut::map::MapLuaRuntimeAction startDirector;
    startDirector.kind =
        bahamut::map::MapLuaRuntimeActionKind::DirectorStartDirector;
    startDirector.actorId = directorActorId;

    bahamut::map::MapLuaRuntimeAction startGuildleve;
    startGuildleve.kind =
        bahamut::map::MapLuaRuntimeActionKind::DirectorStartGuildleve;
    startGuildleve.actorId = directorActorId;

    luaRuntime.runtimeActions = { create, add, startDirector, startGuildleve };
    if (failurePoint == GuildlevePersistenceFailurePoint::End)
    {
        bahamut::map::MapLuaRuntimeAction end;
        end.kind               = bahamut::map::MapLuaRuntimeActionKind::DirectorEndGuildleve;
        end.actorId            = directorActorId;
        end.guildleveSucceeded = true;
        luaRuntime.runtimeActions.push_back(end);
    }
    else if (failurePoint == GuildlevePersistenceFailurePoint::Abandon)
    {
        bahamut::map::MapLuaRuntimeAction abandon;
        abandon.kind =
            bahamut::map::MapLuaRuntimeActionKind::DirectorAbandonGuildleve;
        abandon.actorId = directorActorId;
        luaRuntime.runtimeActions.push_back(abandon);
        bahamut::map::MapLuaRuntimeAction directorEnd;
        directorEnd.kind    = bahamut::map::MapLuaRuntimeActionKind::DirectorEnd;
        directorEnd.actorId = directorActorId;
        luaRuntime.runtimeActions.push_back(directorEnd);
    }

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    const auto login = BuildLanguageCodePacket(0x100, 1);
    const auto bytes = login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "guildleve persistence failure setup stream should build");

    const bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session =
        runtime.Sessions().GetSession(0x100);
    const auto saves = characterInterface.db.callsMatching(
        bahamut::map::kSaveCharacterRegionalGuildleveSql);
    const bool failedAtStart =
        failurePoint == GuildlevePersistenceFailurePoint::Start;

    BAHAMUT_REQUIRE(!result.Succeeded(), "guildleve persistence failure should fail the Lua batch");
    BAHAMUT_REQUIRE(result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed, "guildleve persistence failure should report Lua runtime failure");
    BAHAMUT_REQUIRE(result.characterRepositoryError == bahamut::map::CharacterRepositoryError::QueryFailed, "guildleve persistence failure should preserve repository failure");
    BAHAMUT_REQUIRE(saves.size() == (failedAtStart ? 1U : 2U), "guildleve persistence failure should stop at the rejected write");
    BAHAMUT_REQUIRE((session != nullptr && session->directors.size() == 1 && session->directors[0].guildleve.has_value() && session->directors[0].guildleve->phase == (failedAtStart ? bahamut::map::MapDirectorState::Guildleve::Phase::Created : bahamut::map::MapDirectorState::Guildleve::Phase::Started) && session->directors[0].guildleve->signal == 0 && (failedAtStart ? session->directors[0].guildleve->startTime == 0 : session->directors[0].guildleve->startTime > 0)), "guildleve persistence failure should leave the director before the rejected transition");
    BAHAMUT_REQUIRE((session->character->regionalGuildleves.size() == 1 && session->character->regionalGuildleves[0].state == (failedAtStart ? bahamut::map::CharacterRegionalGuildleve::AttemptState::Accepted : bahamut::map::CharacterRegionalGuildleve::AttemptState::Active)), "failed write should preserve the prior in-memory attempt state");
    BAHAMUT_REQUIRE(CountGuildleveProperty(result.clientSends, bahamut::protocol::map::kGuildleveStartTimeProperty) == (failedAtStart ? 0U : 1U), "guildleve persistence failure should emit only saved start projection");
    BAHAMUT_REQUIRE(CountGuildleveProperty(result.clientSends, bahamut::protocol::map::kGuildleveSignalProperty) == 0, "guildleve persistence failure should emit no completion projection");
    if (failedAtStart)
    {
        return;
    }
    const auto& pending = session->directors[0].guildleve->pendingTerminalJournal;
    BAHAMUT_REQUIRE(pending.has_value(), "terminal failure should retain the native frozen attempt");
    const auto completionTime = pending->completionTime;
    runtime.TickEventCoroutines(session->directors[0].guildleve->terminalRetryAtMillis);
    const auto retried       = runtime.ProcessDrainPendingSends(0x100);
    const auto reloaded      = bahamut::map::LoadCharacterCore(0x100);
    const auto expectedState = failurePoint == GuildlevePersistenceFailurePoint::End
                                   ? bahamut::map::CharacterRegionalGuildleve::AttemptState::Completed
                                   : bahamut::map::CharacterRegionalGuildleve::AttemptState::Failed;
    const bool directorEnded = failurePoint == GuildlevePersistenceFailurePoint::Abandon;
    BAHAMUT_REQUIRE(((directorEnded ? session->directors.empty() : !session->directors[0].guildleve->pendingTerminalJournal) && reloaded.Succeeded() && reloaded.character->regionalGuildleves[0].state == expectedState && reloaded.character->regionalGuildleves[0].completionTime == completionTime), "native retry should save the original outcome and completion time");
    BAHAMUT_REQUIRE(CountGuildleveProperty(retried.clientSends, bahamut::protocol::map::kGuildleveSignalProperty) == (failurePoint == GuildlevePersistenceFailurePoint::End ? 1U : 0U), "only saved success should publish the completion signal");
    BAHAMUT_REQUIRE(CountOpcode(retried.clientSends, bahamut::protocol::MapServerOpcode::RemoveActor) == (directorEnded ? 1U : 0U), "abandon cleanup should run only after the retained terminal attempt saves");
}

TEST_CASE("Lowering Guildleve difficulty fails closed without a difficulty curve", "[map][map-runtime-director]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.regionalGuildleves.push_back({ 0, 120, false, false });
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(
        std::move(character));
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook        = bahamut::map::MapLuaHookKind::OnLogin;
    const std::uint32_t directorActorId = bahamut::map::MakeDirectorActorId(23001, 0);

    bahamut::map::MapLuaRuntimeAction create;
    create.kind                = bahamut::map::MapLuaRuntimeActionKind::ZoneCreateGuildleveDirector;
    create.actorId             = directorActorId;
    create.memberActorId       = 0x100;
    create.guildleveId         = 120;
    create.guildleveDifficulty = 3;
    create.directorPath        = "Guildleve/GuildleveCommon";

    bahamut::map::MapLuaGuildleveDefinition definition;
    definition.catalog.guildleveId = create.guildleveId;
    definition.directorPath        = create.directorPath;
    luaRuntime.guildleveDefinitions.emplace(create.guildleveId, std::move(definition));

    bahamut::map::MapLuaRuntimeAction add;
    add.kind    = bahamut::map::MapLuaRuntimeActionKind::AddDirector;
    add.actorId = directorActorId;
    bahamut::map::MapLuaRuntimeAction startDirector;
    startDirector.kind    = bahamut::map::MapLuaRuntimeActionKind::DirectorStartDirector;
    startDirector.actorId = directorActorId;
    bahamut::map::MapLuaRuntimeAction startGuildleve;
    startGuildleve.kind    = bahamut::map::MapLuaRuntimeActionKind::DirectorStartGuildleve;
    startGuildleve.actorId = directorActorId;
    bahamut::map::MapLuaRuntimeAction lower;
    lower.kind                = bahamut::map::MapLuaRuntimeActionKind::DirectorLowerGuildleveDifficulty;
    lower.actorId             = directorActorId;
    lower.guildleveIndex      = 1;
    luaRuntime.runtimeActions = { create, add, startDirector, startGuildleve, lower };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    const auto                     login = BuildLanguageCodePacket(0x100, 1);
    const auto                     bytes = login.has_value() ? MakeStream({ *login }) : std::nullopt;
    REQUIRE(bytes.has_value());
    const auto result  = RunControlThenClientStream(runtime, runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }), *bytes);
    const auto session = runtime.Sessions().GetSession(0x100);
    // A definition with no placement has no stat curve to step down.
    CHECK_FALSE(result.Succeeded());
    REQUIRE((session != nullptr && session->directors.size() == 1 && session->directors[0].guildleve.has_value()));
    CHECK(session->directors[0].guildleve->selectedDifficulty == 3);
}

TEST_CASE("Login fails closed on Guildleve start persistence failure", "[map][map-runtime-director]")
{
    TestLoginRuntimeFailsClosedGuildlevePersistence(
        GuildlevePersistenceFailurePoint::Start);
}

TEST_CASE("Login fails closed on Guildleve end persistence failure", "[map][map-runtime-director]")
{
    TestLoginRuntimeFailsClosedGuildlevePersistence(
        GuildlevePersistenceFailurePoint::End);
}

TEST_CASE("Login fails closed on Guildleve abandon persistence failure", "[map][map-runtime-director]")
{
    TestLoginRuntimeFailsClosedGuildlevePersistence(
        GuildlevePersistenceFailurePoint::Abandon);
}

TEST_CASE("Login abandons a Guildleve that has no projection", "[map][map-runtime-director]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.regionalGuildleves.push_back({ 0, 120, false, false });
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(
        std::move(character));
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;
    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);

    bahamut::map::MapLuaRuntimeAction create;
    create.kind =
        bahamut::map::MapLuaRuntimeActionKind::ZoneCreateGuildleveDirector;
    create.actorId       = directorActorId;
    create.memberActorId = 0x100;
    create.guildleveId   = 120;
    create.directorPath  = "Guildleve/GuildleveCommon";

    bahamut::map::MapLuaGuildleveDefinition definition;
    definition.catalog.guildleveId = create.guildleveId;
    definition.directorPath        = create.directorPath;
    luaRuntime.guildleveDefinitions.emplace(create.guildleveId, std::move(definition));

    bahamut::map::MapLuaRuntimeAction add;
    add.kind    = bahamut::map::MapLuaRuntimeActionKind::AddDirector;
    add.actorId = directorActorId;

    bahamut::map::MapLuaRuntimeAction startDirector;
    startDirector.kind =
        bahamut::map::MapLuaRuntimeActionKind::DirectorStartDirector;
    startDirector.actorId = directorActorId;

    bahamut::map::MapLuaRuntimeAction startGuildleve;
    startGuildleve.kind =
        bahamut::map::MapLuaRuntimeActionKind::DirectorStartGuildleve;
    startGuildleve.actorId = directorActorId;

    bahamut::map::MapLuaRuntimeAction abandon;
    abandon.kind =
        bahamut::map::MapLuaRuntimeActionKind::DirectorAbandonGuildleve;
    abandon.actorId = directorActorId;

    luaRuntime.runtimeActions = {
        create, add, startDirector, startGuildleve, abandon
    };
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    const auto login = BuildLanguageCodePacket(0x100, 1);
    const auto bytes = login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "guildleve abandon setup stream should build");

    const bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session =
        runtime.Sessions().GetSession(0x100);
    const bahamut::map::CharacterLoadResult reloaded =
        bahamut::map::LoadCharacterCore(0x100);
    const auto saves = characterInterface.db.callsMatching(
        bahamut::map::kSaveCharacterRegionalGuildleveSql);
    BAHAMUT_REQUIRE(result.Succeeded(), "abandonGuildleve should process");
    BAHAMUT_REQUIRE((saves.size() == 2 && !ParamAs<bool>(saves[0].params[0]) && ParamAs<bool>(saves[0].params[1]) && ParamAs<bool>(saves[1].params[0]) && !ParamAs<bool>(saves[1].params[1])), "abandonGuildleve should persist active then failed flags");
    BAHAMUT_REQUIRE((session != nullptr && session->directors.size() == 1 && session->directors[0].guildleve->phase == bahamut::map::MapDirectorState::Guildleve::Phase::Failed && session->directors[0].guildleve->startTime == 0), "abandonGuildleve should retain the failed director attempt");
    BAHAMUT_REQUIRE((session->character->regionalGuildleves[0].abandoned && !session->character->regionalGuildleves[0].completed), "abandonGuildleve should retain the accepted journal entry as failed");
    BAHAMUT_REQUIRE((reloaded.Succeeded() && reloaded.character->regionalGuildleves.size() == 1 && reloaded.character->regionalGuildleves[0].abandoned && !reloaded.character->regionalGuildleves[0].completed), "abandoned Guildleve should remain failed after character reload");
    BAHAMUT_REQUIRE(CountOpcode(result.clientSends, bahamut::protocol::MapServerOpcode::SetActorProperty) == 1, "abandonGuildleve should invent no additional projection");
    BAHAMUT_REQUIRE(CountOpcode(result.clientSends, bahamut::protocol::MapServerOpcode::EndEvent) == 0, "abandonGuildleve should not end event state");
    BAHAMUT_REQUIRE(CountOpcode(result.clientSends, bahamut::protocol::MapServerOpcode::RemoveActor) == 0, "abandonGuildleve should not destroy the director actor");
}

TEST_CASE("An abandoned Guildleve ends and requires reacceptance", "[map][map-runtime-director]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.regionalGuildleves.push_back({ 0, 120, false, false });
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(std::move(character));
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;
    const std::uint32_t oldDirectorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);
    const std::uint32_t retryDirectorActorId =
        bahamut::map::MakeDirectorActorId(23001, 1);

    bahamut::map::MapLuaRuntimeAction create;
    create.kind =
        bahamut::map::MapLuaRuntimeActionKind::ZoneCreateGuildleveDirector;
    create.actorId       = oldDirectorActorId;
    create.memberActorId = 0x100;
    create.guildleveId   = 120;
    create.directorPath  = "Guildleve/GuildleveCommon";
    luaRuntime.guildleveDefinitions.emplace(120, bahamut::map::MapLuaGuildleveDefinition{ {}, create.directorPath, {} });

    bahamut::map::MapLuaRuntimeAction add;
    add.kind    = bahamut::map::MapLuaRuntimeActionKind::AddDirector;
    add.actorId = oldDirectorActorId;

    bahamut::map::MapLuaRuntimeAction startDirector;
    startDirector.kind =
        bahamut::map::MapLuaRuntimeActionKind::DirectorStartDirector;
    startDirector.actorId                = oldDirectorActorId;
    startDirector.directorSpawnImmediate = true;

    bahamut::map::MapLuaRuntimeAction startGuildleve;
    startGuildleve.kind =
        bahamut::map::MapLuaRuntimeActionKind::DirectorStartGuildleve;
    startGuildleve.actorId = oldDirectorActorId;

    bahamut::map::MapLuaRuntimeAction abandon;
    abandon.kind =
        bahamut::map::MapLuaRuntimeActionKind::DirectorAbandonGuildleve;
    abandon.actorId = oldDirectorActorId;

    bahamut::map::MapLuaRuntimeAction directorEnd;
    directorEnd.kind    = bahamut::map::MapLuaRuntimeActionKind::DirectorEnd;
    directorEnd.actorId = oldDirectorActorId;

    luaRuntime.runtimeActions = {
        create,
        add,
        startDirector,
        startGuildleve,
        abandon,
        directorEnd,
    };
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    const auto login = BuildLanguageCodePacket(0x100, 1);
    const auto bytes = login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "guildleve abandon end setup stream should build");

    const bahamut::map::MapRuntimeResult abandoned = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* endedSession =
        runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(abandoned.Succeeded(), "aetheryte abandon and separate end should process");
    BAHAMUT_REQUIRE((endedSession != nullptr && endedSession->directors.empty() && endedSession->contentGroups.empty() && endedSession->currentContentGroupId == 0), "the abandoned active director should be fully ended");
    BAHAMUT_REQUIRE((endedSession->character->regionalGuildleves.size() == 1 && endedSession->character->regionalGuildleves[0].guildleveId == 120 && endedSession->character->regionalGuildleves[0].abandoned && !endedSession->character->regionalGuildleves[0].completed), "end should retain the accepted journal entry as failed");
    BAHAMUT_REQUIRE((CountOpcode(abandoned.clientSends, bahamut::protocol::MapServerOpcode::DeleteGroup) == 1 && CountOpcode(abandoned.clientSends, bahamut::protocol::MapServerOpcode::RemoveActor) == 1 && CountOpcode(abandoned.clientSends, bahamut::protocol::MapServerOpcode::EndEvent) == 0), "end should use only applicable group, actor, and event primitives");

    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaHandleResolver                resolver(
        bahamut::map::MapLuaDispatchContext{
            *endedSession,
            endedSession->zoneId,
            1,
            0,
            std::span<const bahamut::map::MapLuaStaticActorEntry>(actors),
            std::span<const bahamut::map::MapLuaStaticActorEntry>(actors),
            {},
            {},
            std::nullopt });
    const std::optional<bahamut::lua::LuaHandleValue> endedLookup =
        resolver.CallEntityMethod(
            bahamut::lua::LuaEntityKey{ endedSession->character->id },
            "getGuildleveDirector",
            {});
    BAHAMUT_REQUIRE((endedLookup.has_value() && endedLookup->IsNil()), "getGuildleveDirector should be nil after separate end");

    bahamut::map::MapLuaRuntimeAction retryCreate = create;
    retryCreate.actorId                           = retryDirectorActorId;
    bahamut::map::MapLuaRuntimeAction retryAdd    = add;
    retryAdd.actorId                              = retryDirectorActorId;
    luaRuntime.eventRuntimeActions                = { retryCreate, retryAdd };
    const auto eventStart                         = BuildEventStartPacket(
        0x100,
        0x200,
        kEventOwnerActorId,
        0x400,
        0x500,
        2,
        "retryGuildleve",
        { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "guildleve retry EventStart should build");

    const bahamut::map::MapRuntimeResult retried =
        ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapSession* retrySession =
        runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((!retried.Succeeded() && retried.luaRuntimeStatus.error == bahamut::map::MapLuaRuntimeError::ActionFailed), "a failed Guildleve attempt should require fresh publisher acceptance");
    BAHAMUT_REQUIRE((retrySession != nullptr && retrySession->directors.empty() && retrySession->nextDirectorId == 1), "rejected failed-attempt retry should allocate no new Director identity");
    BAHAMUT_REQUIRE((retrySession->character->regionalGuildleves.size() == 1 && retrySession->character->regionalGuildleves[0].abandoned && !retrySession->character->regionalGuildleves[0].completed), "retry creation should not erase the retained failed journal entry");
}

TEST_CASE("Login ends a Guildleve director idempotently", "[map][map-runtime-director]")
{
    auto character = MakeCharacter();
    character.regionalGuildleves.push_back({ 0, 120, false, false });
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(std::move(character));
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;
    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);

    bahamut::map::MapLuaRuntimeAction create;
    create.kind =
        bahamut::map::MapLuaRuntimeActionKind::ZoneCreateGuildleveDirector;
    create.actorId       = directorActorId;
    create.memberActorId = 0x100;
    create.guildleveId   = 120;
    create.directorPath  = "Guildleve/GuildleveCommon";
    luaRuntime.guildleveDefinitions.emplace(120, bahamut::map::MapLuaGuildleveDefinition{ {}, create.directorPath, {} });

    bahamut::map::MapLuaRuntimeAction add;
    add.kind    = bahamut::map::MapLuaRuntimeActionKind::AddDirector;
    add.actorId = directorActorId;

    bahamut::map::MapLuaRuntimeAction start;
    start.kind =
        bahamut::map::MapLuaRuntimeActionKind::DirectorStartDirector;
    start.actorId                = directorActorId;
    start.directorSpawnImmediate = true;

    bahamut::map::MapLuaRuntimeAction endDirector;
    endDirector.kind    = bahamut::map::MapLuaRuntimeActionKind::DirectorEnd;
    endDirector.actorId = directorActorId;

    luaRuntime.runtimeActions = {
        create, add, start, endDirector, endDirector
    };
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    const auto login = BuildLanguageCodePacket(0x100, 1);
    const auto bytes = login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "guildleve end setup stream should build");

    const bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session =
        runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(result.Succeeded(), "endDirector should be idempotent");
    BAHAMUT_REQUIRE((session != nullptr && session->directors.empty() && session->contentGroups.empty() && session->currentContentGroupId == 0), "endDirector should end director and real content group state");
    BAHAMUT_REQUIRE(CountOpcode(result.clientSends, bahamut::protocol::MapServerOpcode::DeleteGroup) == 1, "endDirector should delete a real content group once");
    BAHAMUT_REQUIRE(CountOpcode(result.clientSends, bahamut::protocol::MapServerOpcode::RemoveActor) == 1, "endDirector should remove a projected actor once");
    BAHAMUT_REQUIRE(CountOpcode(result.clientSends, bahamut::protocol::MapServerOpcode::EndEvent) == 0, "endDirector should not end unrelated event state");
}

TEST_CASE("Login routes Lua director content group actions", "[map][map-runtime-director]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);

    bahamut::map::MapLuaRuntimeAction createDirector;
    createDirector.kind                    = bahamut::map::MapLuaRuntimeActionKind::ZoneCreateDirector;
    createDirector.actorId                 = directorActorId;
    createDirector.directorPath            = "OpeningDirector";
    createDirector.directorHasContentGroup = true;
    createDirector.luaParams               = { LuaNumber(30002) };

    bahamut::map::MapLuaRuntimeAction addDirector;
    addDirector.kind    = bahamut::map::MapLuaRuntimeActionKind::AddDirector;
    addDirector.actorId = directorActorId;

    bahamut::map::MapLuaRuntimeAction addPlayerMember;
    addPlayerMember.kind          = bahamut::map::MapLuaRuntimeActionKind::DirectorAddMember;
    addPlayerMember.actorId       = directorActorId;
    addPlayerMember.memberActorId = 0x100;

    bahamut::map::MapLuaRuntimeAction addDirectorMember;
    addDirectorMember.kind          = bahamut::map::MapLuaRuntimeActionKind::DirectorAddMember;
    addDirectorMember.actorId       = directorActorId;
    addDirectorMember.memberActorId = directorActorId;

    bahamut::map::MapLuaRuntimeAction startContentGroup;
    startContentGroup.kind =
        bahamut::map::MapLuaRuntimeActionKind::DirectorStartContentGroup;
    startContentGroup.actorId = directorActorId;

    luaRuntime.runtimeActions = {
        createDirector,
        addDirector,
        addPlayerMember,
        addDirectorMember,
        startContentGroup
    };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua director content group setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua director content group stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua director content group stream should process");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "login Lua director content group actions should stay packet silent");
    BAHAMUT_REQUIRE((session != nullptr && session->directors.size() == 1), "login Lua director content group actions should create one director");
    BAHAMUT_REQUIRE((session != nullptr && session->contentGroups.size() == 1), "login Lua director content group actions should create one group");
    BAHAMUT_REQUIRE((session != nullptr && session->nextContentGroupId == bahamut::map::kFirstContentGroupId + 1), "login Lua director content group actions should advance group ids");
    BAHAMUT_REQUIRE((session != nullptr && session->currentContentGroupId == bahamut::map::MakeSessionContentGroupId(0x100, 1)), "login Lua director content group actions should set current group");
    BAHAMUT_REQUIRE((session != nullptr && session->directors[0].contentGroupId == bahamut::map::MakeSessionContentGroupId(0x100, 1)), "login Lua director content group actions should link director to group");
    BAHAMUT_REQUIRE((session != nullptr && session->directors[0].memberActorIds == std::vector<std::uint32_t>({ 0x100, directorActorId })), "login Lua director content group actions should preserve director members");
    BAHAMUT_REQUIRE((session != nullptr && session->contentGroups[0].groupId == bahamut::map::MakeSessionContentGroupId(0x100, 1)), "login Lua director content group actions should use group id prefix");
    BAHAMUT_REQUIRE((session != nullptr && session->contentGroups[0].ownerSessionId == 0x100), "login Lua director content group actions should preserve owner session");
    BAHAMUT_REQUIRE((session != nullptr && session->contentGroups[0].directorActorId == directorActorId), "login Lua director content group actions should preserve group director");
    BAHAMUT_REQUIRE((session != nullptr && session->contentGroups[0].memberActorIds == std::vector<std::uint32_t>({ 0x100, directorActorId })), "login Lua director content group actions should preserve group members");
    BAHAMUT_REQUIRE((session != nullptr && session->contentGroups[0].isStarted), "login Lua director content group actions should start the group");
}

TEST_CASE("Login projects the current content group during zone-in", "[map][map-runtime-director]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnBeginLogin;

    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);

    bahamut::map::MapLuaRuntimeAction createDirector;
    createDirector.kind                    = bahamut::map::MapLuaRuntimeActionKind::ZoneCreateDirector;
    createDirector.actorId                 = directorActorId;
    createDirector.directorPath            = "OpeningDirector";
    createDirector.directorHasContentGroup = true;

    bahamut::map::MapLuaRuntimeAction addPlayerMember;
    addPlayerMember.kind          = bahamut::map::MapLuaRuntimeActionKind::DirectorAddMember;
    addPlayerMember.actorId       = directorActorId;
    addPlayerMember.memberActorId = 0x100;

    bahamut::map::MapLuaRuntimeAction addDirectorMember;
    addDirectorMember.kind          = bahamut::map::MapLuaRuntimeActionKind::DirectorAddMember;
    addDirectorMember.actorId       = directorActorId;
    addDirectorMember.memberActorId = directorActorId;

    bahamut::map::MapLuaRuntimeAction startContentGroup;
    startContentGroup.kind =
        bahamut::map::MapLuaRuntimeActionKind::DirectorStartContentGroup;
    startContentGroup.actorId = directorActorId;

    luaRuntime.runtimeActions = {
        createDirector,
        addPlayerMember,
        addDirectorMember,
        startContentGroup
    };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login zone-in content group setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login zone-in content group stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "login zone-in content group stream should process");
    BAHAMUT_REQUIRE(result.zoneInClientSends.size() == 87, "login zone-in content group should append content group packets");

    BAHAMUT_REQUIRE(result.clientSends.empty(), "login zone-in content group should stay on zone-in sends");
    BAHAMUT_REQUIRE((session != nullptr && session->contentGroups.size() == 1), "login zone-in content group should keep modeled group");
    BAHAMUT_REQUIRE((session != nullptr && session->currentContentGroupId == bahamut::map::MakeSessionContentGroupId(0x100, 1)), "login zone-in content group should mark current group");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[82], bahamut::protocol::MapServerOpcode::SetActorProperty), "login zone-in content group should lead with the group property");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[83], bahamut::protocol::MapServerOpcode::GroupHeader), "login zone-in content group should send GroupHeader after world master spawn");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[84], bahamut::protocol::MapServerOpcode::GroupMembersBegin), "login zone-in content group should send GroupMembersBegin after header");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[85], bahamut::protocol::MapServerOpcode::ContentMembersX08), "login zone-in content group should send ContentMembersX08");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[86], bahamut::protocol::MapServerOpcode::GroupMembersEnd), "login zone-in content group should send GroupMembersEnd");
    BAHAMUT_REQUIRE(result.zoneInClientSends[83].header.sourceId == 0x100, "login zone-in content group should use session actor source");
    BAHAMUT_REQUIRE(ReadUInt64At(result.zoneInClientSends[83].payload, 0x00) == 23001, "login zone-in content group header should write zone");
    BAHAMUT_REQUIRE(ReadUInt64At(result.zoneInClientSends[83].payload, 0x18) == bahamut::map::MakeSessionContentGroupId(0x100, 1), "login zone-in content group header should write group id");
    BAHAMUT_REQUIRE(ReadUInt32At(result.zoneInClientSends[83].payload, 0x30) == bahamut::protocol::game::support::GROUP_TYPE_CONTENT_GROUP_SIMPLE_CONTENT_GROUP_24B, "login zone-in content group header should write content type");
    BAHAMUT_REQUIRE(ReadUInt32At(result.zoneInClientSends[83].payload, 0x74) == 2, "login zone-in content group header should write member count");
    BAHAMUT_REQUIRE(ReadUInt32At(result.zoneInClientSends[85].payload, 0x10) == 0x100, "login zone-in content group body should write player member");
    BAHAMUT_REQUIRE(ReadUInt32At(result.zoneInClientSends[85].payload, 0x1C) == directorActorId, "login zone-in content group body should write director member");
    BAHAMUT_REQUIRE(ReadUInt32At(result.zoneInClientSends[85].payload, 0x70) == 2, "login zone-in content group body should write row count");
}

TEST_CASE("Login projects the current party during zone-in", "[map][map-runtime-director]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.position                    = bahamut::map::CharacterPosition{ 1.500, 2.250, -3.500, 0.750 };

    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(
        bahamut::test::TestChar::Create(std::move(character)));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime              luaRuntime;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    const std::vector<std::uint32_t>            members = { 0x100, 0x200, 0x300 };
    std::optional<bahamut::protocol::SubPacket> login   = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login zone-in party setup packets should build");

    PrimeSecondSession(characterFixtures, runtime, 0x200);
    PrimeSecondSession(characterFixtures, runtime, 0x300);

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login zone-in party stream should build");

    bahamut::map::MapRuntimeResult beginResult =
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true });
    bahamut::map::MapRuntimeResult partySyncResult = runtime.Social().ProcessPartySync(
        bahamut::ipc::PartySync{ 0x100, 0xABCDEF0011223344ULL, 0x200, members });
    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        MergeRuntimeResults(std::move(beginResult), std::move(partySyncResult)),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "login zone-in party stream should process");
    BAHAMUT_REQUIRE(result.zoneInClientSends.size() == 90, "login zone-in party should append current party packets and layout projections");

    BAHAMUT_REQUIRE((session != nullptr && session->currentParty.has_value() && session->currentParty->memberActorIds == members), "login zone-in party should keep synced party state");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[82], bahamut::protocol::MapServerOpcode::GroupHeader), "login zone-in party should send GroupHeader after world master spawn");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[83], bahamut::protocol::MapServerOpcode::GroupMembersBegin), "login zone-in party should send GroupMembersBegin after header");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[84], bahamut::protocol::MapServerOpcode::GroupMembersX08), "login zone-in party should send GroupMembersX08");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[85], bahamut::protocol::MapServerOpcode::GroupMembersEnd), "login zone-in party should send GroupMembersEnd");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[86], bahamut::protocol::MapServerOpcode::PartyMapMarkerUpdate), "login zone-in party should send PartyMapMarkerUpdate");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[87], bahamut::protocol::MapServerOpcode::SetGroupLayoutId), "login zone-in party should send SetGroupLayoutId");
    BAHAMUT_REQUIRE(ReadUInt64At(result.zoneInClientSends[82].payload, 0x00) == 23001, "login zone-in party header should write zone");
    BAHAMUT_REQUIRE(ReadUInt64At(result.zoneInClientSends[82].payload, 0x28) == 0xABCDEF0011223344ULL, "login zone-in party header should write group id");
    BAHAMUT_REQUIRE((ReadUInt64At(result.zoneInClientSends[82].payload, 0x10) == 0 && ReadUInt64At(result.zoneInClientSends[82].payload, 0x18) == 0), "login zone-in multi-member party header should use the retail zeroed shape");
    BAHAMUT_REQUIRE(ReadUInt32At(result.zoneInClientSends[82].payload, 0x30) == bahamut::protocol::game::support::GROUP_TYPE_PARTY, "login zone-in party header should write party type");
    BAHAMUT_REQUIRE(ReadUInt32At(result.zoneInClientSends[82].payload, 0x74) == 3, "login zone-in party header should write the full resolved member count");
    BAHAMUT_REQUIRE(ReadUInt32At(result.zoneInClientSends[86].payload, 0x10) == 0x100, "login zone-in party body should write local player member");
    BAHAMUT_REQUIRE(ReadUInt32At(result.zoneInClientSends[84].payload, 0x190) == 3, "login zone-in party body should include every resolved member row");
    BAHAMUT_REQUIRE(ReadUInt64At(result.zoneInClientSends[86].payload, 0x00) == 0xABCDEF0011223344ULL, "login zone-in party marker should write group id");
    BAHAMUT_REQUIRE(ReadUInt32At(result.zoneInClientSends[86].payload, 0x08) == bahamut::protocol::game::support::GROUP_TYPE_PARTY, "login zone-in party marker should write party type");
    BAHAMUT_REQUIRE(ReadUInt32At(result.zoneInClientSends[86].payload, 0x10) == 0x100, "login zone-in party marker should write local actor");
    BAHAMUT_REQUIRE(ReadFloat32At(result.zoneInClientSends[86].payload, 0x24) == 1.5F, "login zone-in party marker should write local x");
    BAHAMUT_REQUIRE(ReadFloat32At(result.zoneInClientSends[86].payload, 0x28) == 2.25F, "login zone-in party marker should write local y");
    BAHAMUT_REQUIRE(ReadFloat32At(result.zoneInClientSends[86].payload, 0x2C) == -3.5F, "login zone-in party marker should write local z");
    BAHAMUT_REQUIRE(ReadFloat32At(result.zoneInClientSends[86].payload, 0x30) == 0.75F, "login zone-in party marker should write local orientation");
    BAHAMUT_REQUIRE(ReadUInt32At(result.zoneInClientSends[86].payload, 0x290) == 3, "login zone-in party marker should write one marker per resolved member");
    BAHAMUT_REQUIRE(ReadUInt64At(result.zoneInClientSends[87].payload, 0x00) == 0xABCDEF0011223344ULL, "login zone-in party layout should write group id");
    BAHAMUT_REQUIRE(ReadUInt32At(result.zoneInClientSends[87].payload, 0x08) == 0x100, "login zone-in party layout should write local member actor");
    BAHAMUT_REQUIRE(ReadUInt32At(result.zoneInClientSends[87].payload, 0x0C) == bahamut::protocol::game::support::kGroupLayoutPlayerDisplayNameId, "login zone-in party layout should write player display-name id");
    BAHAMUT_REQUIRE(ReadUInt32At(result.zoneInClientSends[87].payload, 0x10) == 0, "login zone-in party layout should write default layout");
    BAHAMUT_REQUIRE(ReadUInt8At(result.zoneInClientSends[87].payload, 0x14) == 1, "login zone-in party layout should write online state");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.zoneInClientSends[87], 0x16, "Aldric"), "login zone-in party layout should write local name");
    BAHAMUT_REQUIRE((HasOpcode(result.zoneInClientSends[88], bahamut::protocol::MapServerOpcode::SetGroupLayoutId) && ReadUInt32At(result.zoneInClientSends[88].payload, 0x08) == 0x200), "login zone-in party should send a second layout row for the other resolved member");
    BAHAMUT_REQUIRE((HasOpcode(result.zoneInClientSends[89], bahamut::protocol::MapServerOpcode::SetGroupLayoutId) && ReadUInt32At(result.zoneInClientSends[89].payload, 0x08) == 0x300), "login zone-in party should send a third layout row for the third resolved member");
}

TEST_CASE("Headless Uldah login party path keeps the world-owned party init", "[map][map-runtime-director]")
{
    constexpr std::uint32_t kCharacterId  = 999905;
    constexpr std::uint32_t kUldahZoneId  = 184;
    constexpr std::uint64_t kPartyGroupId = 0xC0000000000F41E1ULL;

    bahamut::map::CharacterCore character = MakeCharacter(kUldahZoneId);
    character.id                          = kCharacterId;
    character.name                        = "Test Test";
    character.position                    = bahamut::map::CharacterPosition{ 4.500, 5.250, -6.500, 1.250 };

    bahamut::test::TestChar        characterFixture = bahamut::test::TestChar::Create(std::move(character));
    bahamut::map::ZoneRegistry     zoneRegistry     = MakeZoneRegistry({ kUldahZoneId });
    FakeMapLuaRuntime              luaRuntime;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    const std::array<std::uint32_t, 1>          partyMembers = { kCharacterId };
    std::optional<bahamut::protocol::SubPacket> opaque =
        BuildUnknown0x02ReceivePacket(kCharacterId, 0x11223344);
    std::optional<bahamut::protocol::SubPacket> login =
        BuildLanguageCodePacket(kCharacterId, 1);
    std::optional<bahamut::protocol::SubPacket> groupCreated =
        BuildGroupWorkUpdatePacket(kCharacterId, kPartyGroupId, "partyGroupWork");

    BAHAMUT_REQUIRE((opaque.has_value() && login.has_value() && groupCreated.has_value()), "headless Uldah login setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login, *groupCreated });
    BAHAMUT_REQUIRE(bytes.has_value(), "headless Uldah login stream should build");

    bahamut::map::MapRuntimeResult beginResult =
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ kCharacterId, true });
    bahamut::map::MapRuntimeResult unknownResult   = ProcessClientPacket(runtime, *opaque);
    bahamut::map::MapRuntimeResult partySyncResult = runtime.Social().ProcessPartySync(
        bahamut::ipc::PartySync{
            kCharacterId,
            kPartyGroupId,
            kCharacterId,
            std::vector<std::uint32_t>(partyMembers.begin(), partyMembers.end()) });
    bahamut::map::MapRuntimeResult result = MergeRuntimeResults(
        MergeRuntimeResults(std::move(beginResult), std::move(unknownResult)),
        std::move(partySyncResult));
    result                                  = RunControlThenClientStream(runtime, std::move(result), *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(kCharacterId);

    std::optional<std::size_t> partyHeaderIndex;
    for (std::size_t index = 0; index < result.zoneInClientSends.size(); ++index)
    {
        const bahamut::protocol::SubPacket& packet = result.zoneInClientSends[index];
        if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::GroupHeader) && ReadUInt64At(packet.payload, 0x18) == kPartyGroupId)
        {
            partyHeaderIndex = index;
            break;
        }
    }

    BAHAMUT_REQUIRE(result.Succeeded(), "headless Uldah login stream should process");
    BAHAMUT_REQUIRE(result.events.size() == 5, "headless Uldah login should keep begin, opaque, sync, login, and group-created events");
    BAHAMUT_REQUIRE(partyHeaderIndex.has_value(), "headless Uldah login should emit one synced party group header during zone-in");

    const std::size_t index = *partyHeaderIndex;

    BAHAMUT_REQUIRE(result.events[0].action == bahamut::map::MapSessionAction::SessionStarted, "headless Uldah login should start the session first");
    BAHAMUT_REQUIRE(result.events[1].action == bahamut::map::MapSessionAction::Unknown0x02Received, "headless Uldah login should receive unknown 0x02 before party sync");
    BAHAMUT_REQUIRE(result.events[2].action == bahamut::map::MapSessionAction::PartySynced, "headless Uldah login should apply party sync before LoginReady");
    BAHAMUT_REQUIRE(result.events[3].action == bahamut::map::MapSessionAction::LoginReady, "headless Uldah login should reach LoginReady");
    BAHAMUT_REQUIRE(result.events[4].action == bahamut::map::MapSessionAction::GroupWorkUpdate, "headless Uldah login should preserve party group-created if it leaks to map");
    const std::vector<bahamut::protocol::map::GroupWorkValue> partyOwnerWork = {
        bahamut::protocol::map::MakeGroupWorkUInt64(bahamut::hash::MurmurHash2("partyGroupWork._globalTemp.owner"), (static_cast<std::uint64_t>(kCharacterId) << 32) | 0xB36F92ULL)
    };
    const auto partyOwnerInit = bahamut::protocol::map::BuildSynchGroupWorkValuesPacket(kCharacterId, kPartyGroupId, "/_init", partyOwnerWork);
    BAHAMUT_REQUIRE(partyOwnerInit.has_value(), "expected party owner reply should build");
    BAHAMUT_REQUIRE((result.clientSends.size() == 2 && HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::Unknown0x02) && HasOpcode(result.clientSends[1], bahamut::protocol::MapServerOpcode::SynchGroupWorkValues) && result.clientSends[1].payload == partyOwnerInit->payload), "headless Uldah leaked party group init should be answered with the party owner and nothing else");
    BAHAMUT_REQUIRE((session != nullptr && session->currentParty.has_value() && session->currentParty->groupId == kPartyGroupId && session->currentParty->ownerActorId == kCharacterId && session->currentParty->memberActorIds == std::vector<std::uint32_t>{ kCharacterId }), "headless Uldah login should keep synced singleton party state");
    BAHAMUT_REQUIRE((session != nullptr && session->lastUnknown0x02Unknown == 0x11223344), "headless Uldah login should preserve unknown 0x02 state");
    BAHAMUT_REQUIRE((session != nullptr && session->lastCreatedGroupWorkString == "partyGroupWork"), "headless Uldah login should mark party group init as world-owned");
    BAHAMUT_REQUIRE(index + 5 < result.zoneInClientSends.size(), "headless Uldah party roster should include roster, marker, and layout");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[index + 1], bahamut::protocol::MapServerOpcode::GroupMembersBegin), "headless Uldah party should send GroupMembersBegin after header");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[index + 2], bahamut::protocol::MapServerOpcode::GroupMembersX08), "headless Uldah party should send GroupMembersX08 after header");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[index + 3], bahamut::protocol::MapServerOpcode::GroupMembersEnd), "headless Uldah party should send GroupMembersEnd after body");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[index + 4], bahamut::protocol::MapServerOpcode::PartyMapMarkerUpdate), "headless Uldah party should send PartyMapMarkerUpdate after roster");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[index + 5], bahamut::protocol::MapServerOpcode::SetGroupLayoutId), "headless Uldah party should send SetGroupLayoutId after marker");
    BAHAMUT_REQUIRE(ReadUInt64At(result.zoneInClientSends[index].payload, 0x00) == kUldahZoneId, "headless Uldah party header should use character zone");
    BAHAMUT_REQUIRE(ReadUInt32At(result.zoneInClientSends[index].payload, 0x30) == bahamut::protocol::game::support::GROUP_TYPE_PARTY, "headless Uldah party header should use party group type");
    BAHAMUT_REQUIRE(ReadUInt32At(result.zoneInClientSends[index].payload, 0x74) == 1, "headless Uldah party header should report singleton roster");
    BAHAMUT_REQUIRE(ReadUInt32At(result.zoneInClientSends[index + 2].payload, 0x10) == kCharacterId, "headless Uldah party body should write local actor row");
    BAHAMUT_REQUIRE(ReadUInt64At(result.zoneInClientSends[index + 4].payload, 0x00) == kPartyGroupId, "headless Uldah party marker should write group id");
    BAHAMUT_REQUIRE(ReadUInt32At(result.zoneInClientSends[index + 4].payload, 0x08) == bahamut::protocol::game::support::GROUP_TYPE_PARTY, "headless Uldah party marker should write party type");
    BAHAMUT_REQUIRE(ReadUInt32At(result.zoneInClientSends[index + 4].payload, 0x10) == kCharacterId, "headless Uldah party marker should write local actor");
    BAHAMUT_REQUIRE(ReadFloat32At(result.zoneInClientSends[index + 4].payload, 0x24) == 4.5F, "headless Uldah party marker should write local x");
    BAHAMUT_REQUIRE(ReadFloat32At(result.zoneInClientSends[index + 4].payload, 0x28) == 5.25F, "headless Uldah party marker should write local y");
    BAHAMUT_REQUIRE(ReadFloat32At(result.zoneInClientSends[index + 4].payload, 0x2C) == -6.5F, "headless Uldah party marker should write local z");
    BAHAMUT_REQUIRE(ReadFloat32At(result.zoneInClientSends[index + 4].payload, 0x30) == 1.25F, "headless Uldah party marker should write local orientation");
    BAHAMUT_REQUIRE(ReadUInt32At(result.zoneInClientSends[index + 4].payload, 0x290) == 1, "headless Uldah party marker should write one marker");
    BAHAMUT_REQUIRE(ReadUInt64At(result.zoneInClientSends[index + 5].payload, 0x00) == kPartyGroupId, "headless Uldah party layout should write group id");
    BAHAMUT_REQUIRE(ReadUInt32At(result.zoneInClientSends[index + 5].payload, 0x08) == kCharacterId, "headless Uldah party layout should write member actor");
    BAHAMUT_REQUIRE(ReadUInt32At(result.zoneInClientSends[index + 5].payload, 0x0C) == bahamut::protocol::game::support::kGroupLayoutPlayerDisplayNameId, "headless Uldah party layout should write player display-name id");
    BAHAMUT_REQUIRE(ReadUInt32At(result.zoneInClientSends[index + 5].payload, 0x10) == 0, "headless Uldah party layout should write default layout");
    BAHAMUT_REQUIRE(ReadUInt8At(result.zoneInClientSends[index + 5].payload, 0x14) == 1, "headless Uldah party layout should write online state");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.zoneInClientSends[index + 5], 0x16, "Test Test"), "headless Uldah party layout should write local name");
}

TEST_CASE("Login projects an owned started director during zone-in", "[map][map-runtime-director]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnBeginLogin;

    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);

    bahamut::map::MapLuaRuntimeAction createDirector;
    createDirector.kind                    = bahamut::map::MapLuaRuntimeActionKind::ZoneCreateDirector;
    createDirector.actorId                 = directorActorId;
    createDirector.directorPath            = "OpeningDirector";
    createDirector.directorHasContentGroup = true;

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

    bahamut::map::MapLuaRuntimeAction setLoginDirector;
    setLoginDirector.kind    = bahamut::map::MapLuaRuntimeActionKind::SetLoginDirector;
    setLoginDirector.actorId = directorActorId;

    bahamut::map::MapLuaRuntimeAction startContentGroup;
    startContentGroup.kind =
        bahamut::map::MapLuaRuntimeActionKind::DirectorStartContentGroup;
    startContentGroup.actorId = directorActorId;

    luaRuntime.runtimeActions = {
        createDirector,
        addDirector,
        addDirectorMember,
        startDirector,
        setLoginDirector,
        startContentGroup
    };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login zone-in director setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login zone-in director stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "login zone-in director stream should process");
    BAHAMUT_REQUIRE(result.zoneInClientSends.size() == 98, "login zone-in director should append director and content group packets");

    const std::vector<std::uint8_t> expectedPlayerLoginDirectorFlags = {
        0x04,
        0x04,
        0x03,
        0x06,
        static_cast<std::uint8_t>((directorActorId >> 24) & 0xFF),
        static_cast<std::uint8_t>((directorActorId >> 16) & 0xFF),
        static_cast<std::uint8_t>((directorActorId >> 8) & 0xFF),
        static_cast<std::uint8_t>(directorActorId & 0xFF),
        0x03,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x04
    };
    constexpr std::size_t  kPlayerScriptPathOffset = 0x45;
    const std::string_view playerScriptPath        = "/Chara/Player/Player_work";
    const std::size_t      loginDirectorFlagOffset =
        kPlayerScriptPathOffset + playerScriptPath.size() + 1;

    BAHAMUT_REQUIRE(result.clientSends.empty(), "login zone-in director should keep spawn projection in zone-in sends");
    BAHAMUT_REQUIRE(result.zoneInPlans[0].loginDirectorActorId == directorActorId, "login zone-in director should preserve login director on the plan");
    BAHAMUT_REQUIRE(result.zoneInDispatchIntents[5].kind == bahamut::map::ZoneInDispatchIntentKind::PlayerSpawnPackets, "login zone-in director should keep player spawn dispatch slot");
    BAHAMUT_REQUIRE(result.zoneInDispatchIntents[5].loginDirectorActorId == directorActorId, "login zone-in director should carry director actor id into player spawn intent");
    BAHAMUT_REQUIRE((session != nullptr && session->directors.size() == 1), "login zone-in director should keep modeled director");
    BAHAMUT_REQUIRE((session != nullptr && session->loginDirectorActorId == directorActorId), "login zone-in director should keep session login director");
    BAHAMUT_REQUIRE((session != nullptr && session->directors[0].isLoginDirector), "login zone-in director should mark director as login director");
    BAHAMUT_REQUIRE((session != nullptr && session->directors[0].isStarted), "login zone-in director should mark director started");
    BAHAMUT_REQUIRE((session != nullptr && session->directors[0].memberActorIds == std::vector<std::uint32_t>({ 0x100, directorActorId })), "login zone-in director should preserve player and director members");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[83], bahamut::protocol::MapServerOpcode::GroupHeader), "login zone-in director should send current group before director spawn");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[87], bahamut::protocol::MapServerOpcode::AddActor), "login zone-in director should send owned director AddActor after group");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[88], bahamut::protocol::MapServerOpcode::SetNoticeEventCondition), "login zone-in director should send noticeEvent after AddActor");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[91], bahamut::protocol::MapServerOpcode::SetActorSpeed), "login zone-in director should send speed after director conditions");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[96], bahamut::protocol::MapServerOpcode::ActorInstantiate), "login zone-in director should send ActorInstantiate before init");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[97], bahamut::protocol::MapServerOpcode::SetActorProperty), "login zone-in director should send init after director instantiate");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[27], bahamut::protocol::MapServerOpcode::ActorInstantiate), "login zone-in director should send player ActorInstantiate before inventory");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.zoneInClientSends[27], kPlayerScriptPathOffset, playerScriptPath), "login zone-in director should bind Player_work on the self player");
    BAHAMUT_REQUIRE(PayloadMatchesBytes(result.zoneInClientSends[27], loginDirectorFlagOffset, expectedPlayerLoginDirectorFlags), "login zone-in director should include the login director actor in self-player params");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.zoneInClientSends[96], 0x24, "OpeningDirector"), "login zone-in director should bind OpeningDirector class");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.zoneInClientSends[96], 0x45, "/Director/OpeningDirector"), "login zone-in director should bind OpeningDirector class path");
}

TEST_CASE("Login projects an owned director during a content transfer zone-in", "[map][map-runtime-director]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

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

    luaRuntime.runtimeActions = {
        createContentArea,
        addDirector,
        addDirectorMember,
        startDirector,
        startContentGroup,
        contentZoneChange
    };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "content-transfer director setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "content-transfer director stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "content-transfer director stream should process");
    BAHAMUT_REQUIRE(result.zoneInPlans.size() == 2, "content-transfer director should include login and transfer plans");
    BAHAMUT_REQUIRE(result.zoneInClientSends.size() == 183, "content-transfer director should append transfer, director, and group packets");

    BAHAMUT_REQUIRE(result.clientSends.empty(), "content-transfer director should stay on zone-in sends");
    BAHAMUT_REQUIRE(result.zoneInPlans[1].kind == bahamut::map::ZoneInKind::ContentTransfer, "content-transfer director should add content transfer plan");
    BAHAMUT_REQUIRE((session != nullptr && session->contentAreas.size() == 1), "content-transfer director should keep modeled content area");
    BAHAMUT_REQUIRE((session != nullptr && session->directors.size() == 1), "content-transfer director should keep modeled director");
    BAHAMUT_REQUIRE((session != nullptr && session->currentContentGroupId == bahamut::map::MakeSessionContentGroupId(0x100, 1)), "content-transfer director should mark current group");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[82], bahamut::protocol::MapServerOpcode::GameMessageWithoutActor1), "content-transfer should lead the transfer block with the 34108 instance-entry text");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[83], bahamut::protocol::MapServerOpcode::DeleteAllActors), "content-transfer should start transfer packet block with cleanup");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[90], bahamut::protocol::MapServerOpcode::AddActor), "content-transfer should include player actor spawn before director");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[112], bahamut::protocol::MapServerOpcode::ActorInstantiate), "content-transfer should include player ActorInstantiate before inventory");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[167], bahamut::protocol::MapServerOpcode::SetActorProperty), "content-transfer should lead the group block with the group property");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[168], bahamut::protocol::MapServerOpcode::GroupHeader), "content-transfer should send current group before director spawn");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[169], bahamut::protocol::MapServerOpcode::GroupMembersBegin), "content-transfer should send GroupMembersBegin after group header");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[172], bahamut::protocol::MapServerOpcode::AddActor), "content-transfer should send owned director AddActor after group");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[181], bahamut::protocol::MapServerOpcode::ActorInstantiate), "content-transfer should send director ActorInstantiate before init");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[182], bahamut::protocol::MapServerOpcode::SetActorProperty), "content-transfer should send director init after instantiate");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.zoneInClientSends[181], 0x24, "QuestDirectorMan0l001"), "content-transfer should bind quest director class");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.zoneInClientSends[181], 0x45, "/Director/Quest/QuestDirectorMan0l001"), "content-transfer should bind quest director class path");
    BAHAMUT_REQUIRE(ReadUInt32At(result.zoneInClientSends[170].payload, 0x1C) == directorActorId, "content-transfer group body should include director member");
}

TEST_CASE("Login projects the Gridania starter content director transfer", "[map][map-runtime-director]")
{
    bahamut::map::CharacterCore character = MakeCharacter(166);
    character.initialTown                 = 2;
    character.scenarioQuests.push_back({ 0, 110005, "{}", 0, 0 });

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry;
    bahamut::map::ZoneDefinition                              gridania = MakeZone(166, "fst0Battle03");
    gridania.regionId                                                  = 106;
    gridania.classPath                                                 = "/Area/Zone/ZoneMasterBattleFstF0";
    (void)zoneRegistry.AddZone(std::move(gridania));

    FakeMapLuaRuntime luaRuntime;
    luaRuntime.runtimeActionHook      = bahamut::map::MapLuaHookKind::OnLogin;
    luaRuntime.contentHookExecuted    = true;
    luaRuntime.contentHookScriptPath  = "instances/quests/Central_Shroud/Sundered_Skies";
    luaRuntime.directorHookExecuted   = true;
    luaRuntime.directorHookScriptPath = "directors/Quest/QuestDirectorMan0g001";

    const std::uint32_t questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110005U;
    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(166, 0);
    const std::uint32_t ydaActorId      = bahamut::map::MakeContentBattleNpcActorId(166, 0, 166003);
    const std::uint32_t papalymoActorId = bahamut::map::MakeContentBattleNpcActorId(166, 0, 166004);
    const std::uint32_t mob1ActorId     = bahamut::map::MakeContentBattleNpcActorId(166, 0, 166000);
    const std::uint32_t mob2ActorId     = bahamut::map::MakeContentBattleNpcActorId(166, 0, 166001);
    const std::uint32_t mob3ActorId     = bahamut::map::MakeContentBattleNpcActorId(166, 0, 166002);
    const std::uint32_t openingStoperActorId =
        bahamut::map::MakeContentSpawnActorId(166, 0, 1);

    auto makeBattleSpawn =
        [](std::uint32_t                   battleNpcId,
           std::uint32_t                   poolId,
           std::uint32_t                   actorId,
           std::uint32_t                   actorClassId,
           std::string_view                uniqueId,
           bahamut::map::CharacterPosition position)
    {
        bahamut::map::MapLuaRuntimeAction action;
        action.kind                 = bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnBattleNpc;
        action.contentAreaId        = 0;
        action.hasContentAreaId     = true;
        action.battleNpcId          = battleNpcId;
        action.battleNpcPoolId      = poolId;
        action.actorId              = actorId;
        action.contentActorClassId  = actorClassId;
        action.contentActorUniqueId = std::string(uniqueId);
        action.contentActorPosition = position;
        return action;
    };
    auto makeSpawn =
        [](std::uint32_t                   actorId,
           std::uint32_t                   actorClassId,
           std::string_view                uniqueId,
           bahamut::map::CharacterPosition position)
    {
        bahamut::map::MapLuaRuntimeAction action;
        action.kind                 = bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnActor;
        action.contentAreaId        = 0;
        action.actorId              = actorId;
        action.contentActorClassId  = actorClassId;
        action.contentActorUniqueId = std::string(uniqueId);
        action.contentActorPosition = position;
        return action;
    };
    auto makeAddMember =
        [directorActorId](std::uint32_t memberActorId)
    {
        bahamut::map::MapLuaRuntimeAction action;
        action.kind          = bahamut::map::MapLuaRuntimeActionKind::DirectorAddMember;
        action.actorId       = directorActorId;
        action.memberActorId = memberActorId;
        return action;
    };
    auto makePartyAdd =
        [](std::uint32_t memberActorId)
    {
        bahamut::map::MapLuaRuntimeAction action;
        action.kind          = bahamut::map::MapLuaRuntimeActionKind::CurrentPartyAddMember;
        action.actorId       = 0x100;
        action.memberActorId = memberActorId;
        return action;
    };

    bahamut::map::MapLuaRuntimeAction nextPhase;
    nextPhase.kind           = bahamut::map::MapLuaRuntimeActionKind::QuestNextPhase;
    nextPhase.actorId        = questActorId;
    nextPhase.questPhase     = 5;
    nextPhase.questActorName = "Man0g0";

    bahamut::map::MapLuaRuntimeAction createContentArea;
    createContentArea.kind          = bahamut::map::MapLuaRuntimeActionKind::ZoneCreateContentArea;
    createContentArea.actorId       = directorActorId;
    createContentArea.memberActorId = 0x100;
    createContentArea.contentAreaClassPath =
        "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    createContentArea.contentAreaContentScript = "man0g01";
    createContentArea.contentAreaName          = "SimpleContent30010";
    createContentArea.directorPath             = "Quest/QuestDirectorMan0g001";

    bahamut::map::MapLuaRuntimeAction hpLock;
    hpLock.kind          = bahamut::map::MapLuaRuntimeActionKind::PlayerSetMod;
    hpLock.actorId       = 0x100;
    hpLock.modifierId    = 114;
    hpLock.modifierValue = 1;

    bahamut::map::MapLuaRuntimeAction addDirector;
    addDirector.kind    = bahamut::map::MapLuaRuntimeActionKind::AddDirector;
    addDirector.actorId = directorActorId;

    bahamut::map::MapLuaRuntimeAction startDirector;
    startDirector.kind                   = bahamut::map::MapLuaRuntimeActionKind::DirectorStartDirector;
    startDirector.actorId                = directorActorId;
    startDirector.directorSpawnImmediate = false;

    bahamut::map::MapLuaRuntimeAction kickEvent;
    kickEvent.kind      = bahamut::map::MapLuaRuntimeActionKind::KickEvent;
    kickEvent.actorId   = directorActorId;
    kickEvent.eventName = "noticeEvent";
    kickEvent.eventType = 5;
    kickEvent.luaParams = { LuaBoolean(true) };

    bahamut::map::MapLuaRuntimeAction setLoginDirector;
    setLoginDirector.kind    = bahamut::map::MapLuaRuntimeActionKind::SetLoginDirector;
    setLoginDirector.actorId = directorActorId;

    bahamut::map::MapLuaRuntimeAction contentZoneChange;
    contentZoneChange.kind =
        bahamut::map::MapLuaRuntimeActionKind::WorldManagerDoZoneChangeContent;
    contentZoneChange.actorId          = 0x100;
    contentZoneChange.contentAreaId    = 0;
    contentZoneChange.hasContentAreaId = true;
    contentZoneChange.spawnType        = 16;
    contentZoneChange.destinationPosition =
        bahamut::map::CharacterPosition{ 362.409, 4.000, -703.817, 1.542 };

    bahamut::map::MapLuaRuntimeAction startContentGroup;
    startContentGroup.kind =
        bahamut::map::MapLuaRuntimeActionKind::DirectorStartContentGroup;
    startContentGroup.actorId = directorActorId;

    luaRuntime.runtimeActions = {
        nextPhase,
        createContentArea,
        addDirector,
        startDirector,
        kickEvent,
        setLoginDirector,
        contentZoneChange
    };
    luaRuntime.contentRuntimeActions = {
        makeBattleSpawn(166003, 3, ydaActorId, 2290006, "Yda", { 365.266, 4.122, -700.730, 1.566 }),
        makeBattleSpawn(
            166004,
            4,
            papalymoActorId,
            2290005,
            "Papalymo",
            { 365.890, 4.094, -706.720, -0.718 }),
        makeBattleSpawn(
            166000,
            2,
            mob1ActorId,
            2201407,
            "Mob1",
            { 374.427, 4.400, -698.711, -1.942 }),
        makeBattleSpawn(
            166001,
            2,
            mob2ActorId,
            2201407,
            "Mob2",
            { 375.377, 4.400, -700.247, -1.992 }),
        makeBattleSpawn(
            166002,
            2,
            mob3ActorId,
            2201407,
            "Mob3",
            { 375.125, 4.400, -703.591, -1.540 }),
        makePartyAdd(papalymoActorId),
        makePartyAdd(ydaActorId),
        hpLock,
        makeSpawn(
            openingStoperActorId,
            1090384,
            "Opening_Stoper",
            { 356.090, 3.740, -701.620, -1.410 }),
        makeAddMember(0x100),
        makeAddMember(directorActorId),
        makeAddMember(papalymoActorId),
        makeAddMember(ydaActorId),
        makeAddMember(mob1ActorId),
        makeAddMember(mob2ActorId),
        makeAddMember(mob3ActorId)
    };
    luaRuntime.directorRuntimeActions = { startContentGroup };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    runtime.SetForcedInstanceActorSpawn(
        bahamut::test::ProductionActorSpawnDefinitions(166));
    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "Gridania starter content transfer setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "Gridania starter content transfer stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(result.Succeeded(), "Gridania starter content transfer should process");
    BAHAMUT_REQUIRE(session != nullptr, "Gridania starter content transfer should keep session");
    BAHAMUT_REQUIRE(result.zoneInPlans.size() == 2, "Gridania starter content transfer should include login and content transfer plans");
    BAHAMUT_REQUIRE(result.zoneInPlans[1].kind == bahamut::map::ZoneInKind::ContentTransfer, "Gridania starter content transfer should append content transfer plan");
    BAHAMUT_REQUIRE(!result.zoneInClientSends.empty(), "Gridania starter content transfer should project zone-in packets");

    const std::array<std::uint32_t, 7> expectedMembers = {
        0x100,
        directorActorId,
        papalymoActorId,
        ydaActorId,
        mob1ActorId,
        mob2ActorId,
        mob3ActorId
    };
    const std::vector<std::uint32_t> expectedPartyMembers = {
        0x100,
        papalymoActorId,
        ydaActorId
    };

    const std::optional<std::size_t> transferStart =
        FindOpcodeIndex(
            result.zoneInClientSends,
            bahamut::protocol::MapServerOpcode::DeleteAllActors);
    const std::optional<std::size_t> groupHeader =
        FindOpcodeIndex(
            result.zoneInClientSends,
            bahamut::protocol::MapServerOpcode::GroupHeader);
    std::optional<std::size_t> partyGroupHeader;

    std::optional<std::size_t> directorInstantiate;
    if (transferStart.has_value())
    {
        for (std::size_t index = *transferStart; index < result.zoneInClientSends.size();
             ++index)
        {
            if (HasOpcode(
                    result.zoneInClientSends[index],
                    bahamut::protocol::MapServerOpcode::GroupHeader) &&
                ReadUInt32At(result.zoneInClientSends[index].payload, 0x30) ==
                    bahamut::protocol::game::support::GROUP_TYPE_PARTY)
            {
                partyGroupHeader = index;
            }
            if (HasOpcode(
                    result.zoneInClientSends[index],
                    bahamut::protocol::MapServerOpcode::ActorInstantiate) &&
                PayloadMatchesString(
                    result.zoneInClientSends[index],
                    0x24,
                    "QuestDirectorMan0g001"))
            {
                directorInstantiate = index;
                break;
            }
        }
    }

    auto findActorInstantiateAfterTransfer =
        [&](std::uint32_t actorId, std::string_view className)
        -> std::optional<std::size_t>
    {
        if (!transferStart.has_value())
        {
            return std::nullopt;
        }

        for (std::size_t index = *transferStart; index < result.zoneInClientSends.size();
             ++index)
        {
            const bahamut::protocol::SubPacket& packet =
                result.zoneInClientSends[index];
            if (packet.header.sourceId == actorId && HasOpcode(packet, bahamut::protocol::MapServerOpcode::ActorInstantiate) && PayloadMatchesString(packet, 0x24, className))
            {
                return index;
            }
        }

        return std::nullopt;
    };

    const std::optional<std::size_t> ydaInstantiate =
        findActorInstantiateAfterTransfer(ydaActorId, "FighterAllyOpeningAttacker");
    const std::optional<std::size_t> papalymoInstantiate =
        findActorInstantiateAfterTransfer(papalymoActorId, "FighterAllyOpeningHealer");
    const std::optional<std::size_t> mob1Instantiate =
        findActorInstantiateAfterTransfer(mob1ActorId, "WolfStandard");
    const std::optional<std::size_t> mob2Instantiate =
        findActorInstantiateAfterTransfer(mob2ActorId, "WolfStandard");
    const std::optional<std::size_t> mob3Instantiate =
        findActorInstantiateAfterTransfer(mob3ActorId, "WolfStandard");
    const std::optional<std::size_t> openingStoperInstantiate =
        findActorInstantiateAfterTransfer(openingStoperActorId, "OpeningStoperF0B1");
    const std::string ydaObjectName = bahamut::map::BuildScriptActorName(
                                          "FighterAllyOpeningAttacker",
                                          "fst0Battle03",
                                          bahamut::map::kContentActorNumberOffset | 3,
                                          166,
                                          true,
                                          1)
                                          .substr(0, 32);
    const std::string openingStoperObjectName =
        bahamut::map::BuildScriptActorName(
            "OpeningStoperF0B1",
            "fst0Battle03",
            bahamut::map::kContentActorNumberOffset |
                bahamut::map::MakeContentInstanceActorNumber(
                    0, bahamut::map::kContentSpawnActorNumberBase + 1),
            166,
            true,
            1)
            .substr(0, 32);

    BAHAMUT_REQUIRE(transferStart.has_value(), "Gridania starter content transfer should start with actor cleanup");
    BAHAMUT_REQUIRE(directorInstantiate.has_value(), "Gridania starter content transfer should project started director");
    BAHAMUT_REQUIRE((ydaInstantiate.has_value() && papalymoInstantiate.has_value() && mob1Instantiate.has_value() && mob2Instantiate.has_value() && mob3Instantiate.has_value() && openingStoperInstantiate.has_value()), "Gridania starter content transfer should spawn content actors after cleanup");
    BAHAMUT_REQUIRE(groupHeader.has_value(), "Gridania starter content transfer should project current content group");
    BAHAMUT_REQUIRE(partyGroupHeader.has_value(), "Gridania starter content transfer should project the ally party");
    BAHAMUT_REQUIRE(*groupHeader < *transferStart, "Gridania starter content transfer should project content group before cleanup");
    BAHAMUT_REQUIRE((*ydaInstantiate < *papalymoInstantiate && *papalymoInstantiate < *mob1Instantiate && *mob1Instantiate < *mob2Instantiate && *mob2Instantiate < *mob3Instantiate && *mob3Instantiate < *openingStoperInstantiate), "Gridania starter content transfer should spawn content actors in onCreate order");
    BAHAMUT_REQUIRE(*groupHeader + 9 < *transferStart, "Gridania starter content transfer pre-warp packets should be complete");
    BAHAMUT_REQUIRE((*partyGroupHeader > *ydaInstantiate && *partyGroupHeader > *papalymoInstantiate), "the ally party roster must never name an actor before its ActorInstantiate "
                                                                                                       "(round-6 wire law)");

    const bahamut::protocol::SubPacket& groupHeaderPacket =
        result.zoneInClientSends[*groupHeader + 5];
    const bahamut::protocol::SubPacket& groupMembersPacket =
        result.zoneInClientSends[*groupHeader + 7];
    const bahamut::protocol::SubPacket& groupEndPacket =
        result.zoneInClientSends[*groupHeader + 8];
    const bahamut::protocol::SubPacket& preWarpKickPacket =
        result.zoneInClientSends[*groupHeader + 9];

    const bahamut::map::MapContentAreaState&    contentArea  = session->contentAreas[0];
    const bahamut::map::MapDirectorState&       director     = session->directors[0];
    const bahamut::map::MapContentGroupState&   contentGroup = session->contentGroups[0];
    const bahamut::map::CharacterScenarioQuest& quest =
        session->character->scenarioQuests[0];

    const std::uint32_t baseSpawnPapalymoActorId     = bahamut::map::MakeNpcActorId(166, 2);
    std::size_t         baseOpenerSpawnAfterTransfer = 0;
    if (transferStart.has_value())
    {
        for (std::size_t index = *transferStart;
             index < result.zoneInClientSends.size();
             ++index)
        {
            if (result.zoneInClientSends[index].header.sourceId == baseSpawnPapalymoActorId && HasOpcode(result.zoneInClientSends[index],
                                                                                                         bahamut::protocol::MapServerOpcode::AddActor))
            {
                ++baseOpenerSpawnAfterTransfer;
            }
        }
    }

    const std::uint32_t normalOpeningStoper = bahamut::map::MakeNpcActorId(166, 3);
    BAHAMUT_REQUIRE(normalOpeningStoper == 0x45300003U, "stale boundary probe should use the captured normal owner");
    const auto caution = BuildEventStartPacket(
        0x100, 0x100, normalOpeningStoper, 0, 0, 2, "caution", { 0x0F });
    const auto exit = BuildEventStartPacket(
        0x100, 0x100, normalOpeningStoper, 0, 0, 2, "exit", { 0x0F });
    BAHAMUT_REQUIRE((caution.has_value() && exit.has_value()), "stale normal boundary requests should build");
    const auto staleCaution = ProcessClientPacket(runtime, *caution);
    const auto staleExit    = ProcessClientPacket(runtime, *exit);
    BAHAMUT_REQUIRE((staleCaution.Succeeded() && staleExit.Succeeded()), "ended normal boundary requests should be handled");
    BAHAMUT_REQUIRE(luaRuntime.eventHookCalls.empty(), "ended normal boundary requests should not reach Lua");
    BAHAMUT_REQUIRE((session->currentEventOwner == 0U && session->character->position.rotation == 1.542), "ended boundary requests should preserve entry and event identity");
    const auto notice = BuildEventStartPacket(
        0x100, 0x100, directorActorId, 0, 0, 5, "noticeEvent", { 0x0F });
    BAHAMUT_REQUIRE(notice.has_value(), "content director notice should build");
    const auto noticeResult = ProcessClientPacket(runtime, *notice);
    BAHAMUT_REQUIRE((noticeResult.Succeeded() && luaRuntime.eventHookCalls.size() == 1U && luaRuntime.eventHookCalls[0].eventOwner == directorActorId && luaRuntime.eventHookCalls[0].eventName == "noticeEvent"), "content director notice should reach Lua after stale boundary requests");

    BAHAMUT_REQUIRE(baseOpenerSpawnAfterTransfer == 0, "content transfer should suppress the duplicate base-zone opener spawn");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "Gridania starter content transfer should keep only quest phase as direct send");
    ExpectQuestGameMessagePacket(result.clientSends[0], 25116, 110005, "Gridania starter content handoff quest phase");
    BAHAMUT_REQUIRE(CountOpcode(result.clientSends, bahamut::protocol::MapServerOpcode::KickEvent) == 0, "Gridania starter content handoff should move KickEvent into pre-warp segment");
    BAHAMUT_REQUIRE(HasOpcode(preWarpKickPacket, bahamut::protocol::MapServerOpcode::KickEvent), "Gridania starter content handoff should kick noticeEvent");
    BAHAMUT_REQUIRE(ReadUInt32At(preWarpKickPacket.payload, 0x04) == directorActorId, "Gridania starter content handoff KickEvent should target quest director");
    BAHAMUT_REQUIRE(ReadUInt8At(preWarpKickPacket.payload, 0x08) == 5, "Gridania starter content handoff KickEvent should preserve event type");
    BAHAMUT_REQUIRE(PayloadMatchesString(preWarpKickPacket, 0x10, "noticeEvent"), "Gridania starter content handoff KickEvent should preserve notice event name");
    BAHAMUT_REQUIRE((luaRuntime.contentHookCalls.size() == 1 && luaRuntime.contentHookCalls[0].zoneId == 166 && luaRuntime.contentHookCalls[0].functionName == "onCreate"), "Gridania starter content transfer should invoke SimpleContent30010 onCreate");
    BAHAMUT_REQUIRE((luaRuntime.directorHookCalls.size() == 1 && luaRuntime.directorHookCalls[0].directorActorId == directorActorId && luaRuntime.directorHookCalls[0].functionName == "main"), "Gridania starter content transfer should invoke QuestDirectorMan0g001 main");
    BAHAMUT_REQUIRE((SavedScenarioQuestCalls(characterInterface.db).size() == 1 && SavedScenarioQuestCalls(characterInterface.db)[0].quest.currentPhase == 5), "Gridania starter content transfer should persist SEQ_005");
    BAHAMUT_REQUIRE(quest.currentPhase == 5, "Gridania starter content transfer should update quest phase in session");
    BAHAMUT_REQUIRE((session->contentAreas.size() == 1 && contentArea.areaClassPath == "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent" && contentArea.contentScript == "man0g01" && contentArea.areaName == "SimpleContent30010" && contentArea.directorPath == "Quest/QuestDirectorMan0g001"), "Gridania starter content transfer should preserve sourced content area identity");
    BAHAMUT_REQUIRE(contentArea.spawnedActorIds.size() == 6, "Gridania starter content transfer should keep sourced content actor count");
    BAHAMUT_REQUIRE((director.actorId == directorActorId && director.scriptPath == "Quest/QuestDirectorMan0g001" && director.isOwned && director.isStarted && director.isLoginDirector && !director.spawnImmediate), "Gridania starter content transfer should preserve owned login director state");
    BAHAMUT_REQUIRE(session->loginDirectorActorId == directorActorId, "Gridania starter content transfer should store login director actor id");
    BAHAMUT_REQUIRE((contentGroup.groupId == bahamut::map::MakeSessionContentGroupId(0x100, 1) && contentGroup.isStarted && contentGroup.memberActorIds == std::vector<std::uint32_t>(expectedMembers.begin(), expectedMembers.end())), "Gridania starter content transfer should start director-owned content group");
    BAHAMUT_REQUIRE(session->currentContentGroupId == bahamut::map::MakeSessionContentGroupId(0x100, 1), "Gridania starter content transfer should mark content group current");
    BAHAMUT_REQUIRE((session->currentParty.has_value() && session->currentParty->isLocalContentBoundary && session->currentParty->memberActorIds == expectedPartyMembers), "Gridania starter content transfer should keep local Yda/Papalymo party boundary");
    BAHAMUT_REQUIRE((session->currentParty.has_value() && session->currentParty->groupId == (bahamut::protocol::game::support::kPlayerWorkGroupFlag | (1ULL << 32) | 0x100ULL)), "the initial two-ally opener composition should allocate the first non-solo ordinal");
    BAHAMUT_REQUIRE((session->currentParty.has_value() && session->currentParty->groupId != (bahamut::protocol::game::support::kPlayerWorkGroupFlag | 0x100ULL)), "the opener party group id must never collide with the solo login id (ordinal-0 collision regression)");
    BAHAMUT_REQUIRE((session->currentParty.has_value() && session->currentParty->hasBeenProjected), "the successfully emitted opener party should be marked projected");
    BAHAMUT_REQUIRE((ReadUInt32At(result.zoneInClientSends[*groupHeader].payload, 0x30) == bahamut::protocol::game::support::GROUP_TYPE_PARTY && ReadUInt32At(result.zoneInClientSends[*groupHeader].payload, 0x74) == expectedPartyMembers.size()), "the pre-warp announce must lead with the bare full-roster party header");
    BAHAMUT_REQUIRE(ReadUInt64At(result.zoneInClientSends[*groupHeader].payload, 0x28) == ReadUInt64At(result.zoneInClientSends[*partyGroupHeader].payload, 0x28), "pre-warp and bundle party headers must carry the same group id");
    BAHAMUT_REQUIRE(ReadUInt64At(result.zoneInClientSends[*partyGroupHeader].payload, 0x28) == (bahamut::protocol::game::support::kPlayerWorkGroupFlag | (1ULL << 32) | 0x100ULL), "the opener wire header should carry the allocated ordinal-1 id");
    BAHAMUT_REQUIRE((ReadUInt64At(result.zoneInClientSends[*groupHeader].payload, 0x10) == 0 && ReadUInt64At(result.zoneInClientSends[*groupHeader].payload, 0x18) == 0), "retail multi-member party headers zero the list-control and duplicate-id fields");
    BAHAMUT_REQUIRE((ReadUInt64At(result.zoneInClientSends[*partyGroupHeader].payload, 0x10) == 0 && ReadUInt64At(result.zoneInClientSends[*partyGroupHeader].payload, 0x18) == 0), "the opener wire header uses the retail multi-member shape");
    BAHAMUT_REQUIRE(ReadUInt32At(result.zoneInClientSends[*partyGroupHeader].payload, 0x74) == expectedPartyMembers.size(), "the opener party header should advertise all three rows, not the solo fallback");
    BAHAMUT_REQUIRE((session->actorModifiers.size() == 1 && session->actorModifiers[0].actorId == 0x100 && session->actorModifiers[0].modifierId == 114 && session->actorModifiers[0].value == 1), "Gridania starter content transfer should keep MinimumHpLock modifier");
    BAHAMUT_REQUIRE(CountOpcode(result.zoneInClientSends, bahamut::protocol::MapServerOpcode::GroupHeader) == 3, "Gridania starter content transfer should project content and party groups");
    BAHAMUT_REQUIRE(CountOpcode(result.zoneInClientSends, bahamut::protocol::MapServerOpcode::GroupMembersX08) == 2, "Gridania starter content transfer should project the party member rows");
    BAHAMUT_REQUIRE(CountOpcode(result.zoneInClientSends, bahamut::protocol::MapServerOpcode::KickEvent) == 1, "Gridania starter content transfer should project one pre-warp KickEvent");
    BAHAMUT_REQUIRE((HasOpcode(groupHeaderPacket, bahamut::protocol::MapServerOpcode::GroupHeader) && HasOpcode(groupMembersPacket, bahamut::protocol::MapServerOpcode::ContentMembersX08) && HasOpcode(groupEndPacket, bahamut::protocol::MapServerOpcode::GroupMembersEnd) && HasOpcode(preWarpKickPacket, bahamut::protocol::MapServerOpcode::KickEvent)), "Gridania starter content transfer should preserve pre-warp group/kick order");
    BAHAMUT_REQUIRE(ReadUInt64At(groupHeaderPacket.payload, 0x00) == 166, "Gridania starter content group header should write zone");
    BAHAMUT_REQUIRE(ReadUInt64At(groupHeaderPacket.payload, 0x18) == bahamut::map::MakeSessionContentGroupId(0x100, 1), "Gridania starter content group header should write group id");
    BAHAMUT_REQUIRE(ReadUInt32At(groupHeaderPacket.payload, 0x30) == bahamut::protocol::game::support::GROUP_TYPE_CONTENT_GROUP_SIMPLE_CONTENT_GROUP_24B, "Gridania starter content group header should write content group type");
    BAHAMUT_REQUIRE(ReadUInt32At(groupHeaderPacket.payload, 0x74) == expectedMembers.size(), "Gridania starter content group header should write member count");
    BAHAMUT_REQUIRE(ReadUInt32At(groupMembersPacket.payload, 0x10) == expectedMembers[0], "Gridania starter content group body should write player member");
    BAHAMUT_REQUIRE(ReadUInt32At(groupMembersPacket.payload, 0x1C) == expectedMembers[1], "Gridania starter content group body should write director member");
    BAHAMUT_REQUIRE(ReadUInt32At(groupMembersPacket.payload, 0x28) == expectedMembers[2], "Gridania starter content group body should write Papalymo member");
    BAHAMUT_REQUIRE(ReadUInt32At(groupMembersPacket.payload, 0x34) == expectedMembers[3], "Gridania starter content group body should write Yda member");
    BAHAMUT_REQUIRE(ReadUInt32At(groupMembersPacket.payload, 0x70) == expectedMembers.size(), "Gridania starter content group body should write row count");
    BAHAMUT_REQUIRE(ReadUInt64At(groupEndPacket.payload, 0x10) == bahamut::map::MakeSessionContentGroupId(0x100, 1), "Gridania starter content group end should write group id");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.zoneInClientSends[*directorInstantiate], 0x24, "QuestDirectorMan0g001"), "Gridania starter content transfer should bind quest director class");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.zoneInClientSends[*directorInstantiate], 0x45, "/Director/Quest/QuestDirectorMan0g001"), "Gridania starter content transfer should bind quest director class path");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.zoneInClientSends[*ydaInstantiate], 0x04, ydaObjectName), "Gridania starter content transfer should use private-area Yda object name");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.zoneInClientSends[*openingStoperInstantiate], 0x04, openingStoperObjectName), "Gridania starter content transfer should use private-area openingstoper object name");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.zoneInClientSends[*openingStoperInstantiate], 0x45, "/chara/npc/object/OpeningStoperF0B1"), "Gridania starter content transfer should bind openingstoper class path");
    BAHAMUT_REQUIRE(CountOpcode(result.zoneInClientSends, bahamut::protocol::MapServerOpcode::SetGroupLayoutId) == 3, "Gridania starter content transfer should ship one SetGroupLayoutId row per party member, allies included");
    BAHAMUT_REQUIRE((ReadUInt32At(result.zoneInClientSends[*partyGroupHeader + 2].payload, 0x10) == 0x100 && ReadUInt8At(result.zoneInClientSends[*partyGroupHeader + 2].payload, 0x1C) == 0 && PayloadMatchesString(result.zoneInClientSends[*partyGroupHeader + 2], 0x1E, session->character->name)), "the opener party X08 body should carry the self row first with the leader flag byte clear");
    BAHAMUT_REQUIRE((ReadUInt32At(result.zoneInClientSends[*partyGroupHeader + 2].payload, 0x40) == papalymoActorId && ReadUInt32At(result.zoneInClientSends[*partyGroupHeader + 2].payload, 0x44) == 1400004 && ReadUInt8At(result.zoneInClientSends[*partyGroupHeader + 2].payload, 0x4C) == 1 && ReadUInt8At(result.zoneInClientSends[*partyGroupHeader + 2].payload, 0x4E) == 0), "the opener party X08 body should carry Papalymo's ally row: empty name + real displayNameId");
    BAHAMUT_REQUIRE((ReadUInt32At(result.zoneInClientSends[*partyGroupHeader + 2].payload, 0x70) == ydaActorId && ReadUInt32At(result.zoneInClientSends[*partyGroupHeader + 2].payload, 0x74) == 2300120 && ReadUInt8At(result.zoneInClientSends[*partyGroupHeader + 2].payload, 0x7C) == 1 && ReadUInt8At(result.zoneInClientSends[*partyGroupHeader + 2].payload, 0x7E) == 0), "the opener party X08 body should carry Yda's ally row in the SAME projection as Papalymo (batching law)");
}

TEST_CASE("Login projects the Man0g1 escort content transfer", "[map][map-runtime-director]")
{
    bahamut::map::CharacterCore character = MakeCharacter(150);
    character.initialTown                 = 2;

    bahamut::test::TestChar      characterFixture = bahamut::test::TestChar::Create(std::move(character));
    bahamut::map::ZoneRegistry   zoneRegistry;
    bahamut::map::ZoneDefinition centralShroud = MakeZone(150, "fst0Field01");
    centralShroud.regionId                     = 103;
    centralShroud.classPath                    = "/Area/Zone/ZoneMasterFstF0";
    (void)zoneRegistry.AddZone(std::move(centralShroud));

    FakeMapLuaRuntime luaRuntime;
    luaRuntime.runtimeActionHook      = bahamut::map::MapLuaHookKind::OnLogin;
    luaRuntime.contentHookExecuted    = true;
    luaRuntime.contentHookScriptPath  = "instances/quests/Central_Shroud/Souls_Gone_Wild";
    luaRuntime.directorHookExecuted   = true;
    luaRuntime.directorHookScriptPath = "directors/Quest/QuestDirectorMan0g101";

    const std::uint32_t directorActorId    = bahamut::map::MakeDirectorActorId(150, 0);
    const std::uint32_t powleActorId       = bahamut::map::MakeContentBattleNpcActorId(150, 0, 150000);
    const std::uint32_t sansaActorId       = bahamut::map::MakeContentBattleNpcActorId(150, 0, 150001);
    const std::uint32_t ankleBiter1ActorId = bahamut::map::MakeContentBattleNpcActorId(150, 0, 150002);
    const std::uint32_t ankleBiter2ActorId = bahamut::map::MakeContentBattleNpcActorId(150, 0, 150003);
    const std::uint32_t ankleBiter3ActorId = bahamut::map::MakeContentBattleNpcActorId(150, 0, 150004);
    const std::uint32_t ankleBiter4ActorId = bahamut::map::MakeContentBattleNpcActorId(150, 0, 150005);
    const std::uint32_t ankleBiter5ActorId = bahamut::map::MakeContentBattleNpcActorId(150, 0, 150006);
    const std::uint32_t ankleBiter6ActorId = bahamut::map::MakeContentBattleNpcActorId(150, 0, 150007);
    const std::uint32_t ringActorId        = bahamut::map::MakeContentBattleNpcActorId(150, 0, 150008);

    auto makeBattleSpawn =
        [](std::uint32_t                   battleNpcId,
           std::uint32_t                   poolId,
           std::uint32_t                   actorId,
           std::uint32_t                   actorClassId,
           std::string_view                uniqueId,
           bahamut::map::CharacterPosition position)
    {
        bahamut::map::MapLuaRuntimeAction action;
        action.kind                 = bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnBattleNpc;
        action.contentAreaId        = 0;
        action.hasContentAreaId     = true;
        action.battleNpcId          = battleNpcId;
        action.battleNpcPoolId      = poolId;
        action.actorId              = actorId;
        action.contentActorClassId  = actorClassId;
        action.contentActorUniqueId = std::string(uniqueId);
        action.contentActorPosition = position;
        return action;
    };
    auto makeAddMember =
        [directorActorId](std::uint32_t memberActorId)
    {
        bahamut::map::MapLuaRuntimeAction action;
        action.kind          = bahamut::map::MapLuaRuntimeActionKind::DirectorAddMember;
        action.actorId       = directorActorId;
        action.memberActorId = memberActorId;
        return action;
    };
    auto makePartyAdd =
        [](std::uint32_t memberActorId)
    {
        bahamut::map::MapLuaRuntimeAction action;
        action.kind          = bahamut::map::MapLuaRuntimeActionKind::CurrentPartyAddMember;
        action.actorId       = 0x100;
        action.memberActorId = memberActorId;
        return action;
    };

    bahamut::map::MapLuaRuntimeAction createContentArea;
    createContentArea.kind          = bahamut::map::MapLuaRuntimeActionKind::ZoneCreateContentArea;
    createContentArea.actorId       = directorActorId;
    createContentArea.memberActorId = 0x100;
    createContentArea.contentAreaClassPath =
        "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    createContentArea.contentAreaContentScript = "Man0g101";
    createContentArea.contentAreaName          = "SimpleContentMan0g101";
    createContentArea.directorPath             = "Quest/QuestDirectorMan0g101";

    bahamut::map::MapLuaRuntimeAction hpLock;
    hpLock.kind          = bahamut::map::MapLuaRuntimeActionKind::PlayerSetMod;
    hpLock.actorId       = 0x100;
    hpLock.modifierId    = 114;
    hpLock.modifierValue = 1;

    bahamut::map::MapLuaRuntimeAction addDirector;
    addDirector.kind    = bahamut::map::MapLuaRuntimeActionKind::AddDirector;
    addDirector.actorId = directorActorId;

    bahamut::map::MapLuaRuntimeAction startDirector;
    startDirector.kind                   = bahamut::map::MapLuaRuntimeActionKind::DirectorStartDirector;
    startDirector.actorId                = directorActorId;
    startDirector.directorSpawnImmediate = false;

    bahamut::map::MapLuaRuntimeAction kickEvent;
    kickEvent.kind      = bahamut::map::MapLuaRuntimeActionKind::KickEvent;
    kickEvent.actorId   = directorActorId;
    kickEvent.eventName = "noticeEvent";
    kickEvent.eventType = 5;
    kickEvent.luaParams = { LuaBoolean(true) };

    bahamut::map::MapLuaRuntimeAction setLoginDirector;
    setLoginDirector.kind    = bahamut::map::MapLuaRuntimeActionKind::SetLoginDirector;
    setLoginDirector.actorId = directorActorId;

    bahamut::map::MapLuaRuntimeAction contentZoneChange;
    contentZoneChange.kind =
        bahamut::map::MapLuaRuntimeActionKind::WorldManagerDoZoneChangeContent;
    contentZoneChange.actorId          = 0x100;
    contentZoneChange.contentAreaId    = 0;
    contentZoneChange.hasContentAreaId = true;
    contentZoneChange.spawnType        = 16;
    contentZoneChange.destinationPosition =
        bahamut::map::CharacterPosition{ -194.730, 3.540, -1021.330, -1.642 };

    bahamut::map::MapLuaRuntimeAction startContentGroup;
    startContentGroup.kind =
        bahamut::map::MapLuaRuntimeActionKind::DirectorStartContentGroup;
    startContentGroup.actorId = directorActorId;

    luaRuntime.runtimeActions = {
        createContentArea,
        addDirector,
        startDirector,
        kickEvent,
        setLoginDirector,
        contentZoneChange
    };
    luaRuntime.contentRuntimeActions = {
        makeBattleSpawn(150000, 14, powleActorId, 2290009, "Escort_Powle", { -197.700, 3.540, -1023.300, -1.642 }),
        makeBattleSpawn(150001, 15, sansaActorId, 2290010, "Escort_Sansa", { -191.700, 3.540, -1023.300, -1.642 }),
        makeBattleSpawn(150002, 12, ankleBiter1ActorId, 2205603, "Ankle_Biter", { -183.060, 3.250, -884.720, 0.000 }),
        makeBattleSpawn(150003, 12, ankleBiter2ActorId, 2205603, "Ankle_Biter", { -255.570, 4.120, -832.770, 0.000 }),
        makeBattleSpawn(150004, 12, ankleBiter3ActorId, 2205603, "Ankle_Biter", { -376.150, 4.410, -886.160, 0.000 }),
        makeBattleSpawn(150005, 12, ankleBiter4ActorId, 2205603, "Ankle_Biter", { -507.360, 6.920, -902.530, 0.000 }),
        makeBattleSpawn(150006, 12, ankleBiter5ActorId, 2205603, "Ankle_Biter", { -619.960, 3.600, -954.600, 0.000 }),
        makeBattleSpawn(150007, 12, ankleBiter6ActorId, 2205603, "Ankle_Biter", { -634.940, 21.940, -1070.570, 0.000 }),
        makeBattleSpawn(150008, 13, ringActorId, 1290003, "Escort_Ring", { -194.730, 3.540, -1021.330, 0.000 }),
        makePartyAdd(powleActorId),
        makePartyAdd(sansaActorId),
        hpLock,
        makeAddMember(0x100),
        makeAddMember(directorActorId),
        makeAddMember(powleActorId),
        makeAddMember(sansaActorId),
        makeAddMember(ringActorId),
        makeAddMember(ankleBiter1ActorId),
        makeAddMember(ankleBiter2ActorId),
        makeAddMember(ankleBiter3ActorId),
        makeAddMember(ankleBiter4ActorId),
        makeAddMember(ankleBiter5ActorId),
        makeAddMember(ankleBiter6ActorId)
    };
    luaRuntime.directorRuntimeActions = { startContentGroup };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "Man0g1 escort content transfer setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "Man0g1 escort content transfer stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(result.Succeeded(), "Man0g1 escort content transfer should process");
    BAHAMUT_REQUIRE(session != nullptr, "Man0g1 escort content transfer should keep session");
    BAHAMUT_REQUIRE(result.zoneInPlans.size() == 2, "Man0g1 escort content transfer should include login and content transfer plans");
    BAHAMUT_REQUIRE(result.zoneInPlans[1].kind == bahamut::map::ZoneInKind::ContentTransfer, "Man0g1 escort content transfer should append content transfer plan");
    BAHAMUT_REQUIRE(!result.zoneInClientSends.empty(), "Man0g1 escort content transfer should project zone-in packets");

    const std::array<std::uint32_t, 11> expectedMembers = {
        0x100,
        directorActorId,
        powleActorId,
        sansaActorId,
        ringActorId,
        ankleBiter1ActorId,
        ankleBiter2ActorId,
        ankleBiter3ActorId,
        ankleBiter4ActorId,
        ankleBiter5ActorId,
        ankleBiter6ActorId
    };
    const std::vector<std::uint32_t> expectedPartyMembers = {
        0x100,
        powleActorId,
        sansaActorId
    };

    const std::optional<std::size_t> transferStart =
        FindOpcodeIndex(
            result.zoneInClientSends,
            bahamut::protocol::MapServerOpcode::DeleteAllActors);
    const std::optional<std::size_t> groupHeader =
        FindOpcodeIndex(
            result.zoneInClientSends,
            bahamut::protocol::MapServerOpcode::GroupHeader);
    const std::optional<std::size_t> kickIndex =
        FindOpcodeIndex(
            result.zoneInClientSends,
            bahamut::protocol::MapServerOpcode::KickEvent);
    std::optional<std::size_t> partyGroupHeader;

    std::optional<std::size_t> directorInstantiate;
    if (transferStart.has_value())
    {
        for (std::size_t index = *transferStart; index < result.zoneInClientSends.size();
             ++index)
        {
            if (HasOpcode(
                    result.zoneInClientSends[index],
                    bahamut::protocol::MapServerOpcode::GroupHeader) &&
                ReadUInt32At(result.zoneInClientSends[index].payload, 0x30) ==
                    bahamut::protocol::game::support::GROUP_TYPE_PARTY)
            {
                partyGroupHeader = index;
            }
            if (HasOpcode(
                    result.zoneInClientSends[index],
                    bahamut::protocol::MapServerOpcode::ActorInstantiate) &&
                PayloadMatchesString(
                    result.zoneInClientSends[index],
                    0x24,
                    "QuestDirectorMan0g101"))
            {
                directorInstantiate = index;
                break;
            }
        }
    }

    auto findActorInstantiateAfterTransfer =
        [&](std::uint32_t actorId, std::string_view className)
        -> std::optional<std::size_t>
    {
        if (!transferStart.has_value())
        {
            return std::nullopt;
        }

        for (std::size_t index = *transferStart; index < result.zoneInClientSends.size();
             ++index)
        {
            const bahamut::protocol::SubPacket& packet =
                result.zoneInClientSends[index];
            if (packet.header.sourceId == actorId && HasOpcode(packet, bahamut::protocol::MapServerOpcode::ActorInstantiate) && PayloadMatchesString(packet, 0x24, className))
            {
                return index;
            }
        }

        return std::nullopt;
    };

    auto findSetDisplayNameAfterTransfer =
        [&](std::uint32_t actorId) -> std::optional<std::size_t>
    {
        if (!transferStart.has_value())
        {
            return std::nullopt;
        }

        for (std::size_t index = *transferStart; index < result.zoneInClientSends.size();
             ++index)
        {
            const bahamut::protocol::SubPacket& packet =
                result.zoneInClientSends[index];
            if (packet.header.sourceId == actorId && HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetDisplayName))
            {
                return index;
            }
        }

        return std::nullopt;
    };

    auto findSetActorStateAfterTransfer =
        [&](std::uint32_t actorId) -> std::optional<std::size_t>
    {
        if (!transferStart.has_value())
        {
            return std::nullopt;
        }

        for (std::size_t index = *transferStart; index < result.zoneInClientSends.size();
             ++index)
        {
            const bahamut::protocol::SubPacket& packet =
                result.zoneInClientSends[index];
            if (packet.header.sourceId == actorId && HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorState))
            {
                return index;
            }
        }

        return std::nullopt;
    };

    const std::optional<std::size_t> powleInstantiate =
        findActorInstantiateAfterTransfer(powleActorId, "FighterAllyOpeningAttacker");
    const std::optional<std::size_t> sansaInstantiate =
        findActorInstantiateAfterTransfer(sansaActorId, "FighterAllyOpeningAttacker");
    const std::optional<std::size_t> ankleBiter1Instantiate =
        findActorInstantiateAfterTransfer(ankleBiter1ActorId, "ChigoeLesserStandard");
    const std::optional<std::size_t> ankleBiter2Instantiate =
        findActorInstantiateAfterTransfer(ankleBiter2ActorId, "ChigoeLesserStandard");
    const std::optional<std::size_t> ankleBiter3Instantiate =
        findActorInstantiateAfterTransfer(ankleBiter3ActorId, "ChigoeLesserStandard");
    const std::optional<std::size_t> ankleBiter4Instantiate =
        findActorInstantiateAfterTransfer(ankleBiter4ActorId, "ChigoeLesserStandard");
    const std::optional<std::size_t> ankleBiter5Instantiate =
        findActorInstantiateAfterTransfer(ankleBiter5ActorId, "ChigoeLesserStandard");
    const std::optional<std::size_t> ankleBiter6Instantiate =
        findActorInstantiateAfterTransfer(ankleBiter6ActorId, "ChigoeLesserStandard");
    const std::optional<std::size_t> ringInstantiate =
        findActorInstantiateAfterTransfer(ringActorId, "ContentPrivateAreaRange");
    const std::optional<std::size_t> powleNameIndex  = findSetDisplayNameAfterTransfer(powleActorId);
    const std::optional<std::size_t> sansaNameIndex  = findSetDisplayNameAfterTransfer(sansaActorId);
    const std::optional<std::size_t> powleStateIndex = findSetActorStateAfterTransfer(powleActorId);
    const std::optional<std::size_t> sansaStateIndex = findSetActorStateAfterTransfer(sansaActorId);
    const std::optional<std::size_t> ankleBiter1StateIndex =
        findSetActorStateAfterTransfer(ankleBiter1ActorId);

    BAHAMUT_REQUIRE(transferStart.has_value(), "Man0g1 escort content transfer should start with actor cleanup");
    BAHAMUT_REQUIRE(directorInstantiate.has_value(), "Man0g1 escort content transfer should project started director");
    BAHAMUT_REQUIRE((powleInstantiate.has_value() && sansaInstantiate.has_value() && ankleBiter1Instantiate.has_value() && ankleBiter2Instantiate.has_value() && ankleBiter3Instantiate.has_value() && ankleBiter4Instantiate.has_value() && ankleBiter5Instantiate.has_value() && ankleBiter6Instantiate.has_value() && ringInstantiate.has_value()), "Man0g1 escort content transfer should spawn content actors after cleanup");
    BAHAMUT_REQUIRE(groupHeader.has_value(), "Man0g1 escort content transfer should project current content group");
    BAHAMUT_REQUIRE(partyGroupHeader.has_value(), "Man0g1 escort content transfer should project the escort party");
    BAHAMUT_REQUIRE(kickIndex.has_value(), "Man0g1 escort content handoff should kick noticeEvent");
    BAHAMUT_REQUIRE((powleNameIndex.has_value() && sansaNameIndex.has_value()), "Man0g1 escort content transfer should project SetDisplayName for the escortees");
    BAHAMUT_REQUIRE((powleStateIndex.has_value() && sansaStateIndex.has_value() && ankleBiter1StateIndex.has_value()), "Man0g1 escort content transfer should project SetActorState for the escortees and an ankle biter");
    BAHAMUT_REQUIRE(*groupHeader < *transferStart, "Man0g1 escort content transfer should project content group before cleanup");
    BAHAMUT_REQUIRE(*kickIndex < *transferStart, "Man0g1 escort content handoff should kick noticeEvent before actor cleanup");
    BAHAMUT_REQUIRE((*powleInstantiate < *sansaInstantiate && *sansaInstantiate < *ankleBiter1Instantiate && *ankleBiter1Instantiate < *ankleBiter2Instantiate && *ankleBiter2Instantiate < *ankleBiter3Instantiate && *ankleBiter3Instantiate < *ankleBiter4Instantiate && *ankleBiter4Instantiate < *ankleBiter5Instantiate && *ankleBiter5Instantiate < *ankleBiter6Instantiate && *ankleBiter6Instantiate < *ringInstantiate), "Man0g1 escort content transfer should replay content actors in onCreate spawn order");
    BAHAMUT_REQUIRE((*partyGroupHeader > *powleInstantiate && *partyGroupHeader > *sansaInstantiate), "the escort party roster must never name an actor before its ActorInstantiate "
                                                                                                      "(round-6 wire law)");

    const bahamut::map::MapContentAreaState&  contentArea  = session->contentAreas[0];
    const bahamut::map::MapDirectorState&     director     = session->directors[0];
    const bahamut::map::MapContentGroupState& contentGroup = session->contentGroups[0];
    const bahamut::protocol::SubPacket&       kickPacket   = result.zoneInClientSends[*kickIndex];

    BAHAMUT_REQUIRE(result.clientSends.empty(), "Man0g1 escort content transfer should keep no direct sends");
    BAHAMUT_REQUIRE(CountOpcode(result.clientSends, bahamut::protocol::MapServerOpcode::KickEvent) == 0, "Man0g1 escort content handoff should move KickEvent into pre-warp segment");
    BAHAMUT_REQUIRE(ReadUInt32At(kickPacket.payload, 0x04) == directorActorId, "Man0g1 escort content handoff KickEvent should target quest director");
    BAHAMUT_REQUIRE(ReadUInt8At(kickPacket.payload, 0x08) == 5, "Man0g1 escort content handoff KickEvent should preserve event type");
    BAHAMUT_REQUIRE(PayloadMatchesString(kickPacket, 0x10, "noticeEvent"), "Man0g1 escort content handoff KickEvent should preserve notice event name");
    BAHAMUT_REQUIRE((luaRuntime.contentHookCalls.size() == 1 && luaRuntime.contentHookCalls[0].zoneId == 150 && luaRuntime.contentHookCalls[0].functionName == "onCreate"), "Man0g1 escort content transfer should invoke SimpleContentMan0g101 onCreate");
    BAHAMUT_REQUIRE((luaRuntime.directorHookCalls.size() == 1 && luaRuntime.directorHookCalls[0].directorActorId == directorActorId && luaRuntime.directorHookCalls[0].functionName == "main"), "Man0g1 escort content transfer should invoke QuestDirectorMan0g101 main");
    BAHAMUT_REQUIRE((session->contentAreas.size() == 1 && contentArea.areaClassPath == "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent" && contentArea.contentScript == "Man0g101" && contentArea.areaName == "SimpleContentMan0g101" && contentArea.directorPath == "Quest/QuestDirectorMan0g101"), "Man0g1 escort content transfer should preserve sourced content area identity");
    BAHAMUT_REQUIRE(contentArea.spawnedActorIds.size() == 9, "Man0g1 escort content transfer should keep sourced content actor count");
    BAHAMUT_REQUIRE((director.actorId == directorActorId && director.scriptPath == "Quest/QuestDirectorMan0g101" && director.isOwned && director.isStarted && director.isLoginDirector && !director.spawnImmediate), "Man0g1 escort content transfer should preserve owned login director state");
    BAHAMUT_REQUIRE(session->loginDirectorActorId == directorActorId, "Man0g1 escort content transfer should store login director actor id");
    BAHAMUT_REQUIRE((contentGroup.groupId == bahamut::map::MakeSessionContentGroupId(0x100, 1) && contentGroup.isStarted && contentGroup.memberActorIds == std::vector<std::uint32_t>(expectedMembers.begin(), expectedMembers.end())), "Man0g1 escort content transfer should start director-owned content group");
    BAHAMUT_REQUIRE(session->currentContentGroupId == bahamut::map::MakeSessionContentGroupId(0x100, 1), "Man0g1 escort content transfer should mark content group current");
    BAHAMUT_REQUIRE((session->currentParty.has_value() && session->currentParty->isLocalContentBoundary && session->currentParty->memberActorIds == expectedPartyMembers), "Man0g1 escort content transfer should keep local Powle/Sansa party boundary");
    BAHAMUT_REQUIRE((session->actorModifiers.size() == 1 && session->actorModifiers[0].actorId == 0x100 && session->actorModifiers[0].modifierId == 114 && session->actorModifiers[0].value == 1), "Man0g1 escort content transfer should keep MinimumHpLock modifier");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.zoneInClientSends[*directorInstantiate], 0x24, "QuestDirectorMan0g101"), "Man0g1 escort content transfer should bind quest director class");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.zoneInClientSends[*directorInstantiate], 0x45, "/Director/Quest/QuestDirectorMan0g101"), "Man0g1 escort content transfer should bind quest director class path");
    BAHAMUT_REQUIRE(ReadUInt32At(result.zoneInClientSends[*powleNameIndex].payload, 0x00) == 1000029, "Man0g1 escort content transfer should project Powle's display name id");
    BAHAMUT_REQUIRE(ReadUInt32At(result.zoneInClientSends[*sansaNameIndex].payload, 0x00) == 1100025, "Man0g1 escort content transfer should project Sansa's display name id");
    BAHAMUT_REQUIRE(result.zoneInClientSends[*powleStateIndex].payload[0] == 0, "Man0g1 escort content transfer should spawn Powle at civilian state 0 (no T-pose)");
    BAHAMUT_REQUIRE(result.zoneInClientSends[*sansaStateIndex].payload[0] == 0, "Man0g1 escort content transfer should spawn Sansa at civilian state 0 (no T-pose)");
    BAHAMUT_REQUIRE(result.zoneInClientSends[*ankleBiter1StateIndex].payload[0] == 2, "Man0g1 escort content transfer should keep the ankle biter at battle state 2");
}

TEST_CASE("Login projects the Uldah starter content director transfer", "[map][map-runtime-director]")
{
    bahamut::map::CharacterCore character = MakeCharacter(184);
    character.initialTown                 = 3;
    character.scenarioQuests.push_back({ 0, 110009, "{}", 0, 0 });

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry;
    bahamut::map::ZoneDefinition                              uldah = MakeZone(184, "wil0Battle01");
    uldah.regionId                                                  = 107;
    uldah.classPath                                                 = "/Area/Zone/ZoneMasterBattleWilW0";
    (void)zoneRegistry.AddZone(std::move(uldah));

    FakeMapLuaRuntime luaRuntime;
    luaRuntime.runtimeActionHook      = bahamut::map::MapLuaHookKind::OnLogin;
    luaRuntime.contentHookExecuted    = true;
    luaRuntime.contentHookScriptPath  = "instances/quests/Uldah/Flowers_for_All";
    luaRuntime.directorHookExecuted   = true;
    luaRuntime.directorHookScriptPath = "directors/Quest/QuestDirectorMan0u001";

    const std::uint32_t questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110009U;
    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(184, 0);
    const std::uint32_t thancredActorId     = bahamut::map::MakeContentBattleNpcActorId(184, 0, 184001);
    const std::uint32_t niellefresneActorId = bahamut::map::MakeContentBattleNpcActorId(184, 0, 184002);
    const std::uint32_t mob1ActorId         = bahamut::map::MakeContentBattleNpcActorId(184, 0, 184000);

    auto makeBattleSpawn =
        [](std::uint32_t                   battleNpcId,
           std::uint32_t                   poolId,
           std::uint32_t                   actorId,
           std::uint32_t                   actorClassId,
           std::string_view                uniqueId,
           bahamut::map::CharacterPosition position)
    {
        bahamut::map::MapLuaRuntimeAction action;
        action.kind                 = bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnBattleNpc;
        action.contentAreaId        = 0;
        action.hasContentAreaId     = true;
        action.battleNpcId          = battleNpcId;
        action.battleNpcPoolId      = poolId;
        action.actorId              = actorId;
        action.contentActorClassId  = actorClassId;
        action.contentActorUniqueId = std::string(uniqueId);
        action.contentActorPosition = position;
        return action;
    };
    auto makeAddMember =
        [directorActorId](std::uint32_t memberActorId)
    {
        bahamut::map::MapLuaRuntimeAction action;
        action.kind          = bahamut::map::MapLuaRuntimeActionKind::DirectorAddMember;
        action.actorId       = directorActorId;
        action.memberActorId = memberActorId;
        return action;
    };
    auto makePartyAdd =
        [](std::uint32_t memberActorId)
    {
        bahamut::map::MapLuaRuntimeAction action;
        action.kind          = bahamut::map::MapLuaRuntimeActionKind::CurrentPartyAddMember;
        action.actorId       = 0x100;
        action.memberActorId = memberActorId;
        return action;
    };

    bahamut::map::MapLuaRuntimeAction nextPhase;
    nextPhase.kind           = bahamut::map::MapLuaRuntimeActionKind::QuestNextPhase;
    nextPhase.actorId        = questActorId;
    nextPhase.questPhase     = 5;
    nextPhase.questActorName = "Man0u0";

    bahamut::map::MapLuaRuntimeAction createContentArea;
    createContentArea.kind          = bahamut::map::MapLuaRuntimeActionKind::ZoneCreateContentArea;
    createContentArea.actorId       = directorActorId;
    createContentArea.memberActorId = 0x100;
    createContentArea.contentAreaClassPath =
        "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    createContentArea.contentAreaContentScript = "man0u01";
    createContentArea.contentAreaName          = "SimpleContent30079";
    createContentArea.directorPath             = "Quest/QuestDirectorMan0u001";

    bahamut::map::MapLuaRuntimeAction hpLock;
    hpLock.kind          = bahamut::map::MapLuaRuntimeActionKind::PlayerSetMod;
    hpLock.actorId       = 0x100;
    hpLock.modifierId    = 114;
    hpLock.modifierValue = 1;

    bahamut::map::MapLuaRuntimeAction startDirector;
    startDirector.kind                   = bahamut::map::MapLuaRuntimeActionKind::DirectorStartDirector;
    startDirector.actorId                = directorActorId;
    startDirector.directorSpawnImmediate = false;

    bahamut::map::MapLuaRuntimeAction kickEvent;
    kickEvent.kind      = bahamut::map::MapLuaRuntimeActionKind::KickEvent;
    kickEvent.actorId   = directorActorId;
    kickEvent.eventName = "noticeEvent";
    kickEvent.eventType = 5;
    kickEvent.luaParams = { LuaBoolean(true) };

    bahamut::map::MapLuaRuntimeAction setLoginDirector;
    setLoginDirector.kind    = bahamut::map::MapLuaRuntimeActionKind::SetLoginDirector;
    setLoginDirector.actorId = directorActorId;

    bahamut::map::MapLuaRuntimeAction contentZoneChange;
    contentZoneChange.kind =
        bahamut::map::MapLuaRuntimeActionKind::WorldManagerDoZoneChangeContent;
    contentZoneChange.actorId          = 0x100;
    contentZoneChange.contentAreaId    = 0;
    contentZoneChange.hasContentAreaId = true;
    contentZoneChange.spawnType        = 16;
    contentZoneChange.destinationPosition =
        bahamut::map::CharacterPosition{ -24.340, 192.000, 34.220, 0.780 };

    bahamut::map::MapLuaRuntimeAction startContentGroup;
    startContentGroup.kind =
        bahamut::map::MapLuaRuntimeActionKind::DirectorStartContentGroup;
    startContentGroup.actorId = directorActorId;

    luaRuntime.runtimeActions = {
        nextPhase,
        createContentArea,
        startDirector,
        kickEvent,
        setLoginDirector,
        contentZoneChange
    };
    luaRuntime.contentRuntimeActions = {
        makeBattleSpawn(
            184001,
            9,
            thancredActorId,
            2290004,
            "Thancred",
            { -26.410, 192.000, 39.520, 1.200 }),
        makeBattleSpawn(
            184002,
            10,
            niellefresneActorId,
            2290003,
            "Niellefresne",
            { -11.860, 192.000, 35.060, -0.800 }),
        makeBattleSpawn(
            184000,
            8,
            mob1ActorId,
            2203301,
            "Mob1",
            { -6.193, 192.000, 47.658, -2.224 }),
        makePartyAdd(niellefresneActorId),
        makePartyAdd(thancredActorId),
        hpLock,
        makeAddMember(0x100),
        makeAddMember(directorActorId),
        makeAddMember(niellefresneActorId),
        makeAddMember(thancredActorId),
        makeAddMember(mob1ActorId),
        startContentGroup
    };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    runtime.SetForcedInstanceActorSpawn(
        bahamut::test::ProductionActorSpawnDefinitions(184));
    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "Uldah starter content transfer setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "Uldah starter content transfer stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(result.Succeeded(), "Uldah starter content transfer should process");
    BAHAMUT_REQUIRE(session != nullptr, "Uldah starter content transfer should keep session");
    BAHAMUT_REQUIRE(result.zoneInPlans.size() == 2, "Uldah starter content transfer should include login and content transfer plans");
    BAHAMUT_REQUIRE(result.zoneInPlans[1].kind == bahamut::map::ZoneInKind::ContentTransfer, "Uldah starter content transfer should append content transfer plan");
    BAHAMUT_REQUIRE(!result.zoneInClientSends.empty(), "Uldah starter content transfer should project zone-in packets");

    const std::array<std::uint32_t, 5> expectedMembers = {
        0x100,
        directorActorId,
        niellefresneActorId,
        thancredActorId,
        mob1ActorId
    };
    const std::vector<std::uint32_t> expectedPartyMembers = {
        0x100,
        niellefresneActorId,
        thancredActorId
    };

    const std::optional<std::size_t> transferStart =
        FindOpcodeIndex(
            result.zoneInClientSends,
            bahamut::protocol::MapServerOpcode::DeleteAllActors);
    const std::optional<std::size_t> groupHeader =
        FindOpcodeIndex(
            result.zoneInClientSends,
            bahamut::protocol::MapServerOpcode::GroupHeader);
    std::optional<std::size_t> partyGroupHeader;

    std::optional<std::size_t> directorInstantiate;
    if (transferStart.has_value())
    {
        for (std::size_t index = *transferStart; index < result.zoneInClientSends.size();
             ++index)
        {
            if (HasOpcode(
                    result.zoneInClientSends[index],
                    bahamut::protocol::MapServerOpcode::GroupHeader) &&
                ReadUInt32At(result.zoneInClientSends[index].payload, 0x30) ==
                    bahamut::protocol::game::support::GROUP_TYPE_PARTY)
            {
                partyGroupHeader = index;
            }
            if (HasOpcode(
                    result.zoneInClientSends[index],
                    bahamut::protocol::MapServerOpcode::ActorInstantiate) &&
                PayloadMatchesString(
                    result.zoneInClientSends[index],
                    0x24,
                    "QuestDirectorMan0u001"))
            {
                directorInstantiate = index;
                break;
            }
        }
    }

    auto findActorInstantiateAfterTransfer =
        [&](std::uint32_t actorId, std::string_view className)
        -> std::optional<std::size_t>
    {
        if (!transferStart.has_value())
        {
            return std::nullopt;
        }

        for (std::size_t index = *transferStart; index < result.zoneInClientSends.size();
             ++index)
        {
            const bahamut::protocol::SubPacket& packet =
                result.zoneInClientSends[index];
            if (packet.header.sourceId == actorId && HasOpcode(packet, bahamut::protocol::MapServerOpcode::ActorInstantiate) && PayloadMatchesString(packet, 0x24, className))
            {
                return index;
            }
        }

        return std::nullopt;
    };

    const std::optional<std::size_t> thancredInstantiate =
        findActorInstantiateAfterTransfer(thancredActorId, "FighterAllyOpeningAttacker");
    const std::optional<std::size_t> niellefresneInstantiate =
        findActorInstantiateAfterTransfer(niellefresneActorId, "FighterAllyOpeningHealer");
    const std::optional<std::size_t> mob1Instantiate =
        findActorInstantiateAfterTransfer(mob1ActorId, "GoobbueLesserStandard");

    std::size_t stoperInstantiateCount = 0;
    if (transferStart.has_value())
    {
        for (std::size_t index = *transferStart; index < result.zoneInClientSends.size();
             ++index)
        {
            if (HasOpcode(
                    result.zoneInClientSends[index],
                    bahamut::protocol::MapServerOpcode::ActorInstantiate) &&
                PayloadMatchesString(
                    result.zoneInClientSends[index],
                    0x24,
                    "OpeningStoperW0B1"))
            {
                ++stoperInstantiateCount;
            }
        }
    }
    const std::string thancredObjectName = bahamut::map::BuildScriptActorName(
                                               "FighterAllyOpeningAttacker",
                                               "wil0Battle01",
                                               bahamut::map::kContentActorNumberOffset | 1,
                                               184,
                                               true,
                                               1)
                                               .substr(0, 32);

    BAHAMUT_REQUIRE(transferStart.has_value(), "Uldah starter content transfer should start with actor cleanup");
    BAHAMUT_REQUIRE(directorInstantiate.has_value(), "Uldah starter content transfer should project started director");
    BAHAMUT_REQUIRE((thancredInstantiate.has_value() && niellefresneInstantiate.has_value() && mob1Instantiate.has_value()), "Uldah starter content transfer should replay content actors after cleanup");
    BAHAMUT_REQUIRE(groupHeader.has_value(), "Uldah starter content transfer should project current content group");
    BAHAMUT_REQUIRE(partyGroupHeader.has_value(), "Uldah starter content transfer should project the ally party");
    BAHAMUT_REQUIRE(*groupHeader < *transferStart, "Uldah starter content transfer should project content group before cleanup");
    BAHAMUT_REQUIRE((*thancredInstantiate < *niellefresneInstantiate && *niellefresneInstantiate < *mob1Instantiate), "Uldah starter content transfer should replay content actors in onCreate order");
    BAHAMUT_REQUIRE((*partyGroupHeader > *thancredInstantiate && *partyGroupHeader > *niellefresneInstantiate), "the ally party roster must never name an actor before its ActorInstantiate "
                                                                                                                "(round-6 wire law)");

    const bahamut::protocol::SubPacket& preWarpKickPacket =
        result.zoneInClientSends[*groupHeader + 9];

    const bahamut::map::MapContentAreaState&    contentArea  = session->contentAreas[0];
    const bahamut::map::MapDirectorState&       director     = session->directors[0];
    const bahamut::map::MapContentGroupState&   contentGroup = session->contentGroups[0];
    const bahamut::map::CharacterScenarioQuest& quest =
        session->character->scenarioQuests[0];

    const std::uint32_t baseSpawnAsciliaActorId     = bahamut::map::MakeNpcActorId(184, 1);
    std::size_t         baseStageSpawnAfterTransfer = 0;
    std::size_t         castActorAddCount           = 0;
    std::size_t         goobbueStanceState          = 0;
    std::size_t         thancredStanceState         = 0;
    for (std::size_t index = *transferStart;
         index < result.zoneInClientSends.size();
         ++index)
    {
        const bahamut::protocol::SubPacket& packet = result.zoneInClientSends[index];
        if (packet.header.sourceId == baseSpawnAsciliaActorId && HasOpcode(packet, bahamut::protocol::MapServerOpcode::AddActor))
        {
            ++baseStageSpawnAfterTransfer;
        }
        if ((packet.header.sourceId == mob1ActorId || packet.header.sourceId == thancredActorId || packet.header.sourceId == niellefresneActorId) && HasOpcode(packet, bahamut::protocol::MapServerOpcode::AddActor))
        {
            ++castActorAddCount;
        }
        if (packet.header.sourceId == mob1ActorId && HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorState))
        {
            goobbueStanceState = ReadUInt8At(packet.payload, 0x00);
        }
        if (packet.header.sourceId == thancredActorId && HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorState))
        {
            thancredStanceState = ReadUInt8At(packet.payload, 0x00);
        }
    }

    BAHAMUT_REQUIRE(baseStageSpawnAfterTransfer == 1, "Uldah content transfer should re-ship the Merchant Strip crowd as the cutscene stage");
    BAHAMUT_REQUIRE(castActorAddCount == 3, "Uldah content transfer should ship each battle-cast actor exactly once despite the stage spawn");
    BAHAMUT_REQUIRE((goobbueStanceState == 2 && thancredStanceState == 2), "the goobbue and Thancred should spawn in battle stance for the MAN0U010 staging");
    BAHAMUT_REQUIRE(result.clientSends.size() == 1, "Uldah starter content transfer should keep only quest phase as direct send");
    ExpectQuestGameMessagePacket(result.clientSends[0], 25116, 110009, "Uldah starter content handoff quest phase");
    BAHAMUT_REQUIRE(HasOpcode(preWarpKickPacket, bahamut::protocol::MapServerOpcode::KickEvent), "Uldah starter content handoff should kick noticeEvent");
    BAHAMUT_REQUIRE(ReadUInt32At(preWarpKickPacket.payload, 0x04) == directorActorId, "Uldah starter content handoff KickEvent should target quest director");
    BAHAMUT_REQUIRE((luaRuntime.contentHookCalls.size() == 1 && luaRuntime.contentHookCalls[0].zoneId == 184 && luaRuntime.contentHookCalls[0].functionName == "onCreate"), "Uldah starter content transfer should invoke SimpleContent30079 onCreate");
    BAHAMUT_REQUIRE((luaRuntime.directorHookCalls.size() == 1 && luaRuntime.directorHookCalls[0].directorActorId == directorActorId && luaRuntime.directorHookCalls[0].functionName == "main"), "Uldah starter content transfer should invoke the QuestDirectorMan0u001 main hook");
    BAHAMUT_REQUIRE((SavedScenarioQuestCalls(characterInterface.db).size() == 1 && SavedScenarioQuestCalls(characterInterface.db)[0].quest.currentPhase == 5), "Uldah starter content transfer should persist SEQ_005");
    BAHAMUT_REQUIRE(quest.currentPhase == 5, "Uldah starter content transfer should update quest phase in session");
    BAHAMUT_REQUIRE((session->contentAreas.size() == 1 && contentArea.areaClassPath == "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent" && contentArea.contentScript == "man0u01" && contentArea.areaName == "SimpleContent30079" && contentArea.directorPath == "Quest/QuestDirectorMan0u001"), "Uldah starter content transfer should preserve sourced content area identity");
    BAHAMUT_REQUIRE(contentArea.spawnedActorIds.size() == 3, "Uldah starter content transfer should keep sourced content actor count");
    BAHAMUT_REQUIRE((director.actorId == directorActorId && director.scriptPath == "Quest/QuestDirectorMan0u001" && director.isOwned && director.isStarted && director.isLoginDirector && !director.spawnImmediate), "Uldah starter content transfer should preserve owned login director state");
    BAHAMUT_REQUIRE(session->loginDirectorActorId == directorActorId, "Uldah starter content transfer should store login director actor id");
    BAHAMUT_REQUIRE((contentGroup.groupId == bahamut::map::MakeSessionContentGroupId(0x100, 1) && contentGroup.isStarted && contentGroup.memberActorIds == std::vector<std::uint32_t>(expectedMembers.begin(), expectedMembers.end())), "Uldah starter content transfer should start director-owned content group");
    BAHAMUT_REQUIRE(session->currentContentGroupId == bahamut::map::MakeSessionContentGroupId(0x100, 1), "Uldah starter content transfer should mark content group current");
    BAHAMUT_REQUIRE((session->currentParty.has_value() && session->currentParty->isLocalContentBoundary && session->currentParty->memberActorIds == expectedPartyMembers), "Uldah starter content transfer should keep the local Niellefresne/Thancred party boundary");
    BAHAMUT_REQUIRE((session->actorModifiers.size() == 1 && session->actorModifiers[0].actorId == 0x100 && session->actorModifiers[0].modifierId == 114 && session->actorModifiers[0].value == 1), "Uldah starter content transfer should keep MinimumHpLock modifier");
    BAHAMUT_REQUIRE(CountOpcode(result.zoneInClientSends, bahamut::protocol::MapServerOpcode::GroupHeader) == 3, "Uldah starter content transfer should project content and party groups");
    BAHAMUT_REQUIRE(stoperInstantiateCount == 1, "Uldah starter content transfer must not instantiate a content-area arena stopper, only the base-zone stage prop");
    BAHAMUT_REQUIRE(CountOpcode(result.zoneInClientSends, bahamut::protocol::MapServerOpcode::GroupMembersX08) == 2, "Uldah starter content transfer should project the party member rows");
    BAHAMUT_REQUIRE(CountOpcode(result.zoneInClientSends, bahamut::protocol::MapServerOpcode::SetGroupLayoutId) == 3, "Uldah starter content transfer should ship one SetGroupLayoutId row per party member: allies ride the 10001 party group, not the content group");
    BAHAMUT_REQUIRE((ReadUInt32At(result.zoneInClientSends[*groupHeader].payload, 0x30) == bahamut::protocol::game::support::GROUP_TYPE_PARTY && ReadUInt32At(result.zoneInClientSends[*groupHeader].payload, 0x74) == expectedPartyMembers.size()), "the pre-warp announce must lead with the bare full-roster party header");
    BAHAMUT_REQUIRE(ReadUInt64At(result.zoneInClientSends[*groupHeader].payload, 0x28) == ReadUInt64At(result.zoneInClientSends[*partyGroupHeader].payload, 0x28), "pre-warp and bundle party headers must carry the same group id");
    BAHAMUT_REQUIRE(ReadUInt64At(result.zoneInClientSends[*partyGroupHeader].payload, 0x28) == (bahamut::protocol::game::support::kPlayerWorkGroupFlag | (1ULL << 32) | 0x100ULL), "Uldah starter content transfer party header should carry the allocated ordinal-1 id, not the solo login id");
    BAHAMUT_REQUIRE(ReadUInt32At(result.zoneInClientSends[*partyGroupHeader].payload, 0x74) == expectedPartyMembers.size(), "the Uldah opener party header should advertise all three rows, not the solo fallback");
    BAHAMUT_REQUIRE((ReadUInt64At(result.zoneInClientSends[*groupHeader].payload, 0x10) == 0 && ReadUInt64At(result.zoneInClientSends[*groupHeader].payload, 0x18) == 0), "retail multi-member party headers zero the list-control and duplicate-id fields");
    BAHAMUT_REQUIRE((ReadUInt64At(result.zoneInClientSends[*partyGroupHeader].payload, 0x10) == 0 && ReadUInt64At(result.zoneInClientSends[*partyGroupHeader].payload, 0x18) == 0), "the Uldah opener wire header uses the retail multi-member shape");
    BAHAMUT_REQUIRE((ReadUInt32At(result.zoneInClientSends[*partyGroupHeader + 2].payload, 0x10) == 0x100 && ReadUInt8At(result.zoneInClientSends[*partyGroupHeader + 2].payload, 0x1C) == 0 && PayloadMatchesString(result.zoneInClientSends[*partyGroupHeader + 2], 0x1E, session->character->name)), "the Uldah opener party X08 body should carry the self row first with the leader flag byte clear");
    BAHAMUT_REQUIRE((ReadUInt32At(result.zoneInClientSends[*partyGroupHeader + 2].payload, 0x40) == niellefresneActorId && ReadUInt32At(result.zoneInClientSends[*partyGroupHeader + 2].payload, 0x44) == 1200024 && ReadUInt8At(result.zoneInClientSends[*partyGroupHeader + 2].payload, 0x4C) == 1 && ReadUInt8At(result.zoneInClientSends[*partyGroupHeader + 2].payload, 0x4E) == 0), "the Uldah opener party X08 body should carry Niellefresne's ally row: empty name + real displayNameId");
    BAHAMUT_REQUIRE((ReadUInt32At(result.zoneInClientSends[*partyGroupHeader + 2].payload, 0x70) == thancredActorId && ReadUInt32At(result.zoneInClientSends[*partyGroupHeader + 2].payload, 0x74) == 1000010 && ReadUInt8At(result.zoneInClientSends[*partyGroupHeader + 2].payload, 0x7C) == 1 && ReadUInt8At(result.zoneInClientSends[*partyGroupHeader + 2].payload, 0x7E) == 0), "the Uldah opener party X08 body should carry Thancred's ally row in the SAME projection as Niellefresne (batching law)");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.zoneInClientSends[*directorInstantiate], 0x45, "/Director/Quest/QuestDirectorMan0u001"), "Uldah starter content transfer should bind quest director class path");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.zoneInClientSends[*thancredInstantiate], 0x04, thancredObjectName), "Uldah starter content transfer should use private-area Thancred object name");
}

TEST_CASE("Completing Gridania starter content cleans up its instance", "[map][map-runtime-director]")
{
    bahamut::map::CharacterCore character = MakeCharacter(166);
    character.currentPrivateArea          = "SimpleContent30010";
    character.currentPrivateAreaType      = 1;
    character.position                    = { 362.409, 4.000, -703.817, 1.542 };
    character.scenarioQuests.push_back({ 0, 110005, "{}", 5, 0 });

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry;
    bahamut::map::ZoneDefinition                              battleZone = MakeZone(166, "fst0Battle03");
    battleZone.regionId                                                  = 106;
    battleZone.classPath                                                 = "/Area/Zone/ZoneMasterBattleFstF0";
    bahamut::map::ZoneDefinition returnZone                              = MakeZone(155, "fst0Town01");
    returnZone.regionId                                                  = 105;
    returnZone.classPath                                                 = "/Area/Zone/ZoneMasterTownFstF0";
    (void)zoneRegistry.AddZone(std::move(battleZone));
    (void)zoneRegistry.AddZone(std::move(returnZone));

    FakeMapLuaRuntime   luaRuntime;
    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(166, 0);
    const std::uint32_t questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110005U;
    const std::uint32_t ydaActorId      = bahamut::map::MakeContentBattleNpcActorId(166, 0, 166003);
    const std::uint32_t papalymoActorId = bahamut::map::MakeContentBattleNpcActorId(166, 0, 166004);

    bahamut::map::MapLuaRuntimeAction hpUnlock;
    hpUnlock.kind          = bahamut::map::MapLuaRuntimeActionKind::PlayerSetMod;
    hpUnlock.actorId       = 0x100;
    hpUnlock.modifierId    = 114;
    hpUnlock.modifierValue = 0;

    bahamut::map::MapLuaRuntimeAction attention;
    attention.kind      = bahamut::map::MapLuaRuntimeActionKind::SendUserData;
    attention.luaParams = {
        LuaString("attention"),
        LuaActor(bahamut::map::kWorldMasterActorId),
        LuaString(""),
        LuaNumber(51073),
        LuaNumber(2)
    };

    bahamut::map::MapLuaRuntimeAction contentFinished;
    contentFinished.kind =
        bahamut::map::MapLuaRuntimeActionKind::ContentAreaContentFinished;
    contentFinished.contentAreaId = 0;

    bahamut::map::MapLuaRuntimeAction disengage;
    disengage.kind = bahamut::map::MapLuaRuntimeActionKind::PlayerDisengage;

    bahamut::map::MapLuaRuntimeAction nextPhase;
    nextPhase.kind           = bahamut::map::MapLuaRuntimeActionKind::QuestNextPhase;
    nextPhase.actorId        = questActorId;
    nextPhase.questPhase     = 10;
    nextPhase.questActorName = "Man0g0";

    bahamut::map::MapLuaRuntimeAction processEvent;
    processEvent.kind              = bahamut::map::MapLuaRuntimeActionKind::RunEventFunction;
    processEvent.eventFunctionName = "delegateEvent";
    processEvent.luaParams         = {
        LuaActor(0x100),
        LuaActor(questActorId),
        LuaString("processEvent020_1"),
        {},
        {},
        {}
    };

    bahamut::map::MapLuaRuntimeAction music;
    music.kind    = bahamut::map::MapLuaRuntimeActionKind::PlayerChangeMusic;
    music.musicId = 7;

    bahamut::map::MapLuaRuntimeAction kickEvent;
    kickEvent.kind      = bahamut::map::MapLuaRuntimeActionKind::KickEvent;
    kickEvent.actorId   = directorActorId;
    kickEvent.eventName = "noticeEvent";
    kickEvent.eventType = 5;
    kickEvent.luaParams = { LuaString("noticeEvent") };

    bahamut::map::MapLuaRuntimeAction endEvent;
    endEvent.kind = bahamut::map::MapLuaRuntimeActionKind::EndEvent;

    bahamut::map::MapLuaRuntimeAction zoneChange;
    zoneChange.kind                       = bahamut::map::MapLuaRuntimeActionKind::WorldManagerDoZoneChange;
    zoneChange.actorId                    = 0x100;
    zoneChange.destinationZoneId          = 155;
    zoneChange.destinationPrivateArea     = "PrivateAreaMasterPast";
    zoneChange.destinationPrivateAreaType = 1;
    zoneChange.spawnType                  = 15;
    zoneChange.destinationPosition =
        bahamut::map::CharacterPosition{ 175.380, -1.210, -1156.510, -2.100 };
    luaRuntime.eventRuntimeActions = {
        hpUnlock,
        attention,
        disengage,
        nextPhase,
        processEvent,
        music,
        kickEvent,
        contentFinished,
        endEvent,
        zoneChange
    };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "Gridania completion setup packets should build");

    std::optional<std::vector<std::uint8_t>> loginBytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(loginBytes.has_value(), "Gridania completion login stream should build");

    bahamut::map::MapRuntimeResult loginResult =
        RunControlThenClientStream(
            runtime,
            runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
            *loginBytes);
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(loginResult.Succeeded(), "Gridania completion setup should login");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "Gridania completion setup should keep session character");

    const std::size_t zoneInLuaCallCountAfterLogin = session->zoneInLuaCallCount;
    const std::size_t savedPositionCountAfterLogin = SavedPositionCalls(characterInterface.db).size();

    session->zoneId                            = 166;
    session->character->currentZoneId          = 166;
    session->character->currentPrivateArea     = "SimpleContent30010";
    session->character->currentPrivateAreaType = 1;
    session->character->actorState             = bahamut::protocol::map::kSetActorStateActive;
    session->currentTarget                     = ydaActorId;
    session->attackTarget                      = ydaActorId;
    session->isAutoAttackEnabled               = true;
    session->actorModifiers.push_back({ 0x100, 114, 1 });
    session->currentContentGroupId = bahamut::map::kFirstContentGroupId;
    session->currentParty          = bahamut::map::MapPartyState{
        0x4000000000000100ULL,
        0x100,
        { 0x100, papalymoActorId, ydaActorId },
        true
    };
    session->contentAreas.push_back(
        bahamut::map::MapContentAreaState{
            0,
            0x100,
            0x100,
            166,
            1,
            directorActorId,
            "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent",
            "man0g01",
            "SimpleContent30010",
            "Quest/QuestDirectorMan0g001",
            false,
            { papalymoActorId },
            { bahamut::map::MapContentActorState{
                0,
                7,
                papalymoActorId,
                2290005,
                7,
                4,
                0,
                true,
                false,
                false,
                "Papalymo",
                { 365.890, 4.094, -706.720, -0.718 } } } });
    session->directors.push_back(
        bahamut::map::MapDirectorState{
            0,
            directorActorId,
            166,
            "Quest/QuestDirectorMan0g001",
            bahamut::map::kFirstContentGroupId,
            { 0x100, directorActorId, papalymoActorId, ydaActorId },
            true,
            true,
            true,
            false,
            true,
            {},
            {} });
    session->contentGroups.push_back(
        bahamut::map::MapContentGroupState{
            bahamut::map::kFirstContentGroupId,
            0x100,
            directorActorId,
            { 0x100, directorActorId, papalymoActorId, ydaActorId },
            true });

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, directorActorId, directorActorId, 0x410, 0x510, 5, "noticeEvent", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "Gridania completion EventStart should build");

    bahamut::map::MapRuntimeResult  result           = ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapSession* completedSession = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "Gridania completion event should process");
    BAHAMUT_REQUIRE((luaRuntime.eventHookCalls.size() == 1 && luaRuntime.eventHookCalls[0].eventOwner == directorActorId), "Gridania completion should run against QuestDirectorMan0g001");
    BAHAMUT_REQUIRE((result.clientSends.size() == 11 && HasOpcode(result.clientSends[1], bahamut::protocol::MapServerOpcode::SetActorState) && HasOpcode(result.clientSends[2], bahamut::protocol::MapServerOpcode::CommandResultX01) && HasOpcode(result.clientSends[3], bahamut::protocol::MapServerOpcode::SetEnmityIndicator) && HasOpcode(result.clientSends[4], bahamut::protocol::MapServerOpcode::ResetHead) && HasOpcode(result.clientSends[10], bahamut::protocol::MapServerOpcode::EndEvent)), "Gridania completion should send sourced event packets before EndEvent");
    BAHAMUT_REQUIRE((HasOpcode(result.clientSends[9], bahamut::protocol::MapServerOpcode::RemoveActor) && result.clientSends[9].header.sourceId == papalymoActorId), "contentFinished should despawn the content roster before EndEvent "
                                                                                                                                                                     "(Papalymo carries no conditions -> plain RemoveActor)");
    ExpectAttentionDataPacket(
        result.clientSends[0],
        0x100,
        51073,
        2,
        "Gridania completion attention packet");
    BAHAMUT_REQUIRE((result.clientSends[3].header.sourceId == ydaActorId && ReadUInt32At(result.clientSends[3].payload, 0x00) == bahamut::protocol::map::kSetEnmityIndicatorNoTarget && ReadUInt16At(result.clientSends[3].payload, 0x04) == bahamut::protocol::map::kSetEnmityIndicatorAmountLocked), "Gridania completion disengage should clear the prior target's enmity gem");
    BAHAMUT_REQUIRE(result.clientSends[4].header.sourceId == ydaActorId, "Gridania completion disengage should reset the prior target's head tracking");
    ExpectQuestGameMessagePacket(result.clientSends[5], 25116, 110005, "Gridania completion nextPhase message");
    BAHAMUT_REQUIRE((HasOpcode(result.clientSends[6], bahamut::protocol::MapServerOpcode::RunEventFunction) && PayloadMatchesString(result.clientSends[6], 0x29, "delegateEvent") && PayloadMatchesString(result.clientSends[6], 0x54, "processEvent020_1")), "Gridania completion should send processEvent020_1 delegate event");
    BAHAMUT_REQUIRE((HasOpcode(result.clientSends[7], bahamut::protocol::MapServerOpcode::SetMusic) && ReadUInt32At(result.clientSends[7].payload, 0) == (7U | (static_cast<std::uint32_t>(bahamut::protocol::map::kSetMusicEffectImmediate) << 16))), "Gridania completion should switch music to the sourced track");
    BAHAMUT_REQUIRE((HasOpcode(result.clientSends[8], bahamut::protocol::MapServerOpcode::KickEvent) && PayloadMatchesString(result.clientSends[8], 0x10, "noticeEvent")), "Gridania completion should send the final notice kick before cleanup");
    BAHAMUT_REQUIRE((result.zoneInPlans.size() == 1 && result.zoneInPlans[0].kind == bahamut::map::ZoneInKind::Transfer), "Gridania completion should plan a normal return transfer");
    BAHAMUT_REQUIRE((completedSession != nullptr && completedSession->contentAreas.empty()), "Gridania completion should destroy the finished content area");
    BAHAMUT_REQUIRE((completedSession != nullptr && completedSession->contentGroups.empty()), "Gridania completion should destroy the content group");
    BAHAMUT_REQUIRE((completedSession != nullptr && completedSession->currentContentGroupId == 0), "Gridania completion should clear current content group");
    BAHAMUT_REQUIRE((completedSession != nullptr && completedSession->currentParty.has_value() && !completedSession->currentParty->isLocalContentBoundary && completedSession->currentParty->hasBeenProjected && completedSession->currentParty->memberActorIds.size() == 1), "Gridania completion should project the solo party in the arrival bundle");
    BAHAMUT_REQUIRE((completedSession != nullptr && completedSession->directors.size() == 1 && completedSession->directors[0].contentGroupId == 0), "Gridania completion should clear the director content-group handle");
    BAHAMUT_REQUIRE((completedSession != nullptr && completedSession->character->actorState == bahamut::protocol::map::kSetActorStatePassive), "Gridania completion should return the player to passive state");
    BAHAMUT_REQUIRE((completedSession != nullptr && completedSession->currentTarget == bahamut::map::kInvalidActorId && completedSession->attackTarget == bahamut::protocol::map::kSetTargetNoAttackTarget && !completedSession->isAutoAttackEnabled), "Gridania completion should clear target and auto-attack state");
    BAHAMUT_REQUIRE((completedSession != nullptr && completedSession->actorModifiers.empty()), "Gridania completion should release the MinimumHpLock modifier");
    BAHAMUT_REQUIRE((completedSession != nullptr && !completedSession->character->scenarioQuests.empty() && completedSession->character->scenarioQuests[0].currentPhase == 10), "Gridania completion should advance Man0g0 to phase 10");
    BAHAMUT_REQUIRE((completedSession != nullptr && completedSession->character->currentZoneId == 155), "Gridania completion should return to the sourced Gridania private zone");
    BAHAMUT_REQUIRE((completedSession != nullptr && completedSession->character->currentPrivateArea.has_value() && *completedSession->character->currentPrivateArea == "PrivateAreaMasterPast"), "Gridania completion should preserve return private area");
    BAHAMUT_REQUIRE((completedSession != nullptr && completedSession->character->currentPrivateAreaType == 1), "Gridania completion should preserve return private area type");
    BAHAMUT_REQUIRE((completedSession != nullptr && completedSession->character->position.x == 175.38), "Gridania completion should preserve return x");
    BAHAMUT_REQUIRE((SavedPositionCalls(characterInterface.db).size() == savedPositionCountAfterLogin + 1 && SavedPositionCalls(characterInterface.db)[savedPositionCountAfterLogin].currentZoneId == 155), "Gridania completion should persist the return zone");
    BAHAMUT_REQUIRE((SavedScenarioQuestCalls(characterInterface.db).size() == 1 && SavedScenarioQuestCalls(characterInterface.db)[0].quest.questId == 110005 && SavedScenarioQuestCalls(characterInterface.db)[0].quest.currentPhase == 10), "Gridania completion should persist sourced nextPhase");
    BAHAMUT_REQUIRE(CountOpcode(result.zoneInClientSends, bahamut::protocol::MapServerOpcode::GroupHeader) == 1, "Gridania completion return warp should project only the solo party group");
    BAHAMUT_REQUIRE(([&result]
                     {
                         for (const bahamut::protocol::SubPacket& packet : result.zoneInClientSends)
                         {
                             if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::GroupHeader))
                             {
                                 const std::optional<std::uint64_t> groupId = ReadUInt64At(packet.payload, 0x18);
                                 return groupId.has_value() && (*groupId & bahamut::protocol::game::support::kPlayerWorkGroupFlag) != 0;
                             }
                         }
                         return false;
                     }()),
                    "Gridania completion arrival group header should be the player-work party, not the content group");
    BAHAMUT_REQUIRE((completedSession != nullptr && completedSession->zoneInLuaCallCount == zoneInLuaCallCountAfterLogin + 1), "Gridania completion arrival should re-fire OnZoneIn exactly once for the returned zone");
    BAHAMUT_REQUIRE((completedSession != nullptr && completedSession->lastZoneInLuaZoneId == 155), "Gridania completion arrival OnZoneIn should target zone 155, where the registry now resolves the SEQ_010 ENpcs");
    BAHAMUT_REQUIRE((completedSession != nullptr && completedSession->activeQuests.count(110005) == 1), "Gridania completion arrival should keep Man0g0 active so the dirty-quest auto-fire has a quest to walk");
}

TEST_CASE("Login starts a Lua director content group from start director", "[map][map-runtime-director]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);

    bahamut::map::MapLuaRuntimeAction createDirector;
    createDirector.kind                    = bahamut::map::MapLuaRuntimeActionKind::ZoneCreateDirector;
    createDirector.actorId                 = directorActorId;
    createDirector.directorPath            = "OpeningDirector";
    createDirector.directorHasContentGroup = true;

    bahamut::map::MapLuaRuntimeAction startDirector;
    startDirector.kind                   = bahamut::map::MapLuaRuntimeActionKind::DirectorStartDirector;
    startDirector.actorId                = directorActorId;
    startDirector.directorSpawnImmediate = true;

    luaRuntime.runtimeActions = { createDirector, startDirector };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua startDirector content group setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua startDirector content group stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua startDirector content group stream should process");
    BAHAMUT_REQUIRE((session != nullptr && session->contentGroups.size() == 1), "login Lua startDirector should keep one content group");
    BAHAMUT_REQUIRE((session != nullptr && session->contentGroups[0].isStarted), "login Lua startDirector spawn-immediate should start content group");
}

TEST_CASE("Login runs the Lua director main from start director", "[map][map-runtime-director]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook    = bahamut::map::MapLuaHookKind::OnLogin;
    luaRuntime.directorHookExecuted = true;

    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);

    bahamut::map::MapLuaRuntimeAction createDirector;
    createDirector.kind                    = bahamut::map::MapLuaRuntimeActionKind::ZoneCreateDirector;
    createDirector.actorId                 = directorActorId;
    createDirector.directorPath            = "Quest/QuestDirectorMan0g001";
    createDirector.directorHasContentGroup = true;

    bahamut::map::MapLuaRuntimeAction startDirector;
    startDirector.kind    = bahamut::map::MapLuaRuntimeActionKind::DirectorStartDirector;
    startDirector.actorId = directorActorId;

    bahamut::map::MapLuaRuntimeAction startContentGroup;
    startContentGroup.kind =
        bahamut::map::MapLuaRuntimeActionKind::DirectorStartContentGroup;
    startContentGroup.actorId = directorActorId;

    luaRuntime.runtimeActions         = { createDirector, startDirector };
    luaRuntime.directorRuntimeActions = { startContentGroup };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua Director main setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua Director main stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua Director main stream should process");
    BAHAMUT_REQUIRE(luaRuntime.directorHookCalls.size() == 1, "login Lua startDirector should call director main once");
    BAHAMUT_REQUIRE(luaRuntime.directorHookCalls[0].sessionId == 0x100, "login Lua Director main should preserve session id");
    BAHAMUT_REQUIRE(luaRuntime.directorHookCalls[0].zoneId == 23001, "login Lua Director main should preserve zone id");
    BAHAMUT_REQUIRE(luaRuntime.directorHookCalls[0].zoneName == "sea0Field01", "login Lua Director main should preserve zone name");
    BAHAMUT_REQUIRE(luaRuntime.directorHookCalls[0].directorActorId == directorActorId, "login Lua Director main should preserve director actor id");
    BAHAMUT_REQUIRE(luaRuntime.directorHookCalls[0].functionName == "main", "login Lua startDirector should call main");
    BAHAMUT_REQUIRE((session != nullptr && session->contentGroups.size() == 1), "login Lua Director main should keep one content group");
    BAHAMUT_REQUIRE((session != nullptr && session->contentGroups[0].isStarted), "login Lua Director main should apply startContentGroup action");
}

TEST_CASE("Login rejects a missing Lua director start content group", "[map][map-runtime-director]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction startContentGroup;
    startContentGroup.kind =
        bahamut::map::MapLuaRuntimeActionKind::DirectorStartContentGroup;
    startContentGroup.actorId = bahamut::map::MakeDirectorActorId(23001, 7);

    luaRuntime.runtimeActions = { startContentGroup };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua missing startContentGroup setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua missing startContentGroup stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);

    BAHAMUT_REQUIRE(!result.Succeeded(), "login Lua missing startContentGroup should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed, "login Lua missing startContentGroup should report Lua failure");
    BAHAMUT_REQUIRE(result.luaRuntimeStatus.error == bahamut::map::MapLuaRuntimeError::ActionFailed, "login Lua missing startContentGroup should report action failure");
    BAHAMUT_REQUIRE(result.luaRuntimeStatus.message.rfind("failed to apply Lua runtime action DirectorStartContentGroup", 0) == 0, "login Lua missing startContentGroup should name failed action");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "login Lua missing startContentGroup should not send client packets");
}

TEST_CASE("Login routes the Lua content area create action", "[map][map-runtime-director]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);

    bahamut::map::MapLuaRuntimeAction createContentArea;
    createContentArea.kind          = bahamut::map::MapLuaRuntimeActionKind::ZoneCreateContentArea;
    createContentArea.actorId       = directorActorId;
    createContentArea.memberActorId = 0x100;
    createContentArea.contentAreaClassPath =
        "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    createContentArea.contentAreaContentScript = "man0u01";
    createContentArea.contentAreaName          = "SimpleContent30079";
    createContentArea.directorPath             = "Quest/QuestDirectorMan0u001";
    createContentArea.luaParams                = { LuaNumber(99) };

    bahamut::map::MapLuaRuntimeAction addDirector;
    addDirector.kind    = bahamut::map::MapLuaRuntimeActionKind::AddDirector;
    addDirector.actorId = directorActorId;

    bahamut::map::MapLuaRuntimeAction startDirector;
    startDirector.kind                   = bahamut::map::MapLuaRuntimeActionKind::DirectorStartDirector;
    startDirector.actorId                = directorActorId;
    startDirector.directorSpawnImmediate = false;
    startDirector.luaParams              = { LuaString("content-start") };

    luaRuntime.runtimeActions = {
        createContentArea,
        addDirector,
        startDirector
    };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua content area setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua content area stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua content area stream should process");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "login Lua content area actions should stay packet silent");
    BAHAMUT_REQUIRE((session != nullptr && session->contentAreas.size() == 1), "login Lua content area action should create one content area");
    BAHAMUT_REQUIRE((session != nullptr && session->directors.size() == 1), "login Lua content area action should create one director");
    BAHAMUT_REQUIRE((session != nullptr && session->contentGroups.size() == 1), "login Lua content area action should create one content group");
    BAHAMUT_REQUIRE((session != nullptr && session->nextContentAreaId == 1), "login Lua content area action should advance content area id");
    BAHAMUT_REQUIRE((session != nullptr && session->nextDirectorId == 1), "login Lua content area action should advance director id");
    BAHAMUT_REQUIRE((session != nullptr && session->nextContentGroupId == bahamut::map::kFirstContentGroupId + 1), "login Lua content area action should advance content group id");
    BAHAMUT_REQUIRE((session != nullptr && session->contentAreas[0].contentAreaId == 0), "login Lua content area action should preserve local content area id");
    BAHAMUT_REQUIRE((session != nullptr && session->contentAreas[0].ownerSessionId == 0x100), "login Lua content area action should preserve owner session");
    BAHAMUT_REQUIRE((session != nullptr && session->contentAreas[0].starterActorId == 0x100), "login Lua content area action should preserve starter actor");
    BAHAMUT_REQUIRE((session != nullptr && session->contentAreas[0].parentZoneId == 23001), "login Lua content area action should preserve parent zone");
    BAHAMUT_REQUIRE((session != nullptr && session->contentAreas[0].privateAreaType == 1), "login Lua content area action should preserve private area type");
    BAHAMUT_REQUIRE((session != nullptr && session->contentAreas[0].directorActorId == directorActorId), "login Lua content area action should preserve content director");
    BAHAMUT_REQUIRE((session != nullptr && session->contentAreas[0].areaClassPath == "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent"), "login Lua content area action should preserve area class path");
    BAHAMUT_REQUIRE((session != nullptr && session->contentAreas[0].contentScript == "man0u01"), "login Lua content area action should preserve content script arg");
    BAHAMUT_REQUIRE((session != nullptr && session->contentAreas[0].areaName == "SimpleContent30079"), "login Lua content area action should preserve area name");
    BAHAMUT_REQUIRE((session != nullptr && session->contentAreas[0].directorPath == "Quest/QuestDirectorMan0u001"), "login Lua content area action should preserve director path");
    BAHAMUT_REQUIRE((session != nullptr && !session->contentAreas[0].isFinished), "login Lua content area action should leave content unfinished");
    BAHAMUT_REQUIRE((session != nullptr && session->contentAreas[0].spawnedActorIds.empty()), "login Lua content area action should not invent spawned actors");
    BAHAMUT_REQUIRE(luaRuntime.contentHookCalls.size() == 1, "login Lua content area action should call content hook once");
    BAHAMUT_REQUIRE((luaRuntime.contentHookCalls.size() == 1 && luaRuntime.contentHookCalls[0].contentAreaId == 0), "login Lua content area action should pass content area id");
    BAHAMUT_REQUIRE((luaRuntime.contentHookCalls.size() == 1 && luaRuntime.contentHookCalls[0].functionName == "onCreate"), "login Lua content area action should pass onCreate hook");
    BAHAMUT_REQUIRE((session != nullptr && session->directors[0].actorId == directorActorId), "login Lua content area action should preserve director actor id");
    BAHAMUT_REQUIRE((session != nullptr && session->directors[0].hasContentGroup), "login Lua content area action should create content director group");
    BAHAMUT_REQUIRE((session != nullptr && session->directors[0].isOwned), "login Lua content area addDirector should mark director owned");
    BAHAMUT_REQUIRE((session != nullptr && session->directors[0].isStarted), "login Lua content area startDirector should mark director started");
    BAHAMUT_REQUIRE((session != nullptr && !session->contentGroups[0].isStarted), "login Lua content area startDirector(false) should not start group");
    BAHAMUT_REQUIRE((session != nullptr && session->directors[0].encodedCreateParams == std::vector<std::uint8_t>({ 0x00, 0x00, 0x00, 0x00, 0x63, 0x0F })), "login Lua content area action should encode director create params");
    BAHAMUT_REQUIRE((session != nullptr && session->directors[0].encodedStartParams == std::vector<std::uint8_t>({ 0x02, 'c', 'o', 'n', 't', 'e', 'n', 't', '-', 's', 't', 'a', 'r', 't', 0x00, 0x0F })), "login Lua content area action should encode director start params");
}

TEST_CASE("Login routes Lua content area spawn and finish actions", "[map][map-runtime-director]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);
    const std::uint32_t contentActorId =
        bahamut::map::MakeNpcActorId(23001, 1);

    bahamut::map::MapLuaRuntimeAction createContentArea;
    createContentArea.kind          = bahamut::map::MapLuaRuntimeActionKind::ZoneCreateContentArea;
    createContentArea.actorId       = directorActorId;
    createContentArea.memberActorId = 0x100;
    createContentArea.contentAreaClassPath =
        "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    createContentArea.contentAreaContentScript = "man0l01";
    createContentArea.contentAreaName          = "SimpleContent30002";
    createContentArea.directorPath             = "Quest/QuestDirectorMan0l001";

    bahamut::map::MapLuaRuntimeAction spawnActor;
    spawnActor.kind                 = bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnActor;
    spawnActor.contentAreaId        = 0;
    spawnActor.actorId              = contentActorId;
    spawnActor.contentActorClassId  = 2290001;
    spawnActor.contentActorUniqueId = "Yshtola";
    spawnActor.contentActorPosition = bahamut::map::CharacterPosition{ -8.000, 16.350, 6.000, 0.500 };

    bahamut::map::MapLuaRuntimeAction addMember;
    addMember.kind          = bahamut::map::MapLuaRuntimeActionKind::DirectorAddMember;
    addMember.actorId       = directorActorId;
    addMember.memberActorId = contentActorId;

    bahamut::map::MapLuaRuntimeAction contentFinished;
    contentFinished.kind =
        bahamut::map::MapLuaRuntimeActionKind::ContentAreaContentFinished;
    contentFinished.contentAreaId = 0;

    luaRuntime.runtimeActions = {
        createContentArea,
        spawnActor,
        addMember,
        contentFinished
    };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua content actor setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua content actor stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    const bool                      groupHasContentActor =
        session != nullptr && !session->contentGroups.empty() && std::find(session->contentGroups[0].memberActorIds.begin(), session->contentGroups[0].memberActorIds.end(), contentActorId) != session->contentGroups[0].memberActorIds.end();

    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua content actor stream should process");
    BAHAMUT_REQUIRE((result.clientSends.size() == 1 && HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::RemoveActor) && result.clientSends[0].header.sourceId == contentActorId), "contentFinished should despawn the spawned content actor (RemoveActor; "
                                                                                                                                                                                                      "no conditions to disarm)");
    BAHAMUT_REQUIRE((session != nullptr && session->contentAreas.size() == 1), "login Lua content actor actions should keep one content area");
    BAHAMUT_REQUIRE((session != nullptr && session->contentAreas[0].isFinished), "login Lua content actor actions should mark content finished");
    BAHAMUT_REQUIRE((session != nullptr && session->contentAreas[0].spawnedActorIds.size() == 1), "login Lua content actor actions should track spawned actor id");
    BAHAMUT_REQUIRE((session != nullptr && session->contentAreas[0].spawnedActorIds[0] == contentActorId), "login Lua content actor actions should store actor id");
    BAHAMUT_REQUIRE((session != nullptr && session->contentAreas[0].spawnedActors.size() == 1), "login Lua content actor actions should store spawned actor details");
    BAHAMUT_REQUIRE((session != nullptr && session->contentAreas[0].spawnedActors[0].actorNumber == 1), "login Lua content actor actions should store local actor number");
    BAHAMUT_REQUIRE((session != nullptr && session->contentAreas[0].spawnedActors[0].actorId == contentActorId), "login Lua content actor actions should preserve spawned actor id");
    BAHAMUT_REQUIRE((session != nullptr && session->contentAreas[0].spawnedActors[0].actorClassId == 2290001), "login Lua content actor actions should preserve actor class id");
    BAHAMUT_REQUIRE((session != nullptr && session->contentAreas[0].spawnedActors[0].uniqueId == "Yshtola"), "login Lua content actor actions should preserve unique id");
    BAHAMUT_REQUIRE((session != nullptr && session->contentAreas[0].spawnedActors[0].position.x == -8.0 && session->contentAreas[0].spawnedActors[0].position.y == 16.35 && session->contentAreas[0].spawnedActors[0].position.z == 6.0 && session->contentAreas[0].spawnedActors[0].position.rotation == 0.5), "login Lua content actor actions should preserve spawn position");
    BAHAMUT_REQUIRE(groupHasContentActor, "login Lua content actor addMember should mirror into content group");
}

// A downed bystander only reads as downed when its idle motion pack reaches the
// client, and the spawn burst carries it in the 0x0144 sub-stat.
TEST_CASE("Login streams the content actor motion pack", "[map][map-runtime-director]")
{
    constexpr std::uint32_t kFlhaminnClassId       = 1000038;
    constexpr std::uint32_t kMotionPackDeadOnFront = 1001;
    constexpr std::size_t   kMotionPackOffset      = 0x06;

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(170));
    bahamut::map::ZoneRegistry zoneRegistry;
    (void)zoneRegistry.AddZone(MakeZone(170, "wil0Field01"));

    FakeMapLuaRuntime luaRuntime;
    luaRuntime.runtimeActionHook   = bahamut::map::MapLuaHookKind::OnLogin;
    luaRuntime.contentHookExecuted = true;

    const std::uint32_t directorActorId = bahamut::map::MakeDirectorActorId(170, 0);
    const std::uint32_t contentActorId  = bahamut::map::MakeNpcActorId(170, 1);

    bahamut::map::MapLuaRuntimeAction createContentArea;
    createContentArea.kind          = bahamut::map::MapLuaRuntimeActionKind::ZoneCreateContentArea;
    createContentArea.actorId       = directorActorId;
    createContentArea.memberActorId = 0x100;
    createContentArea.contentAreaClassPath =
        "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    createContentArea.contentAreaContentScript = "Man2u001";
    createContentArea.contentAreaName          = "SimpleContentMan2u001";
    createContentArea.directorPath             = "Quest/QuestDirectorMan2u001";

    bahamut::map::MapLuaRuntimeAction spawnActor;
    spawnActor.kind                    = bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnActor;
    spawnActor.contentAreaId           = 0;
    spawnActor.actorId                 = contentActorId;
    spawnActor.contentActorClassId     = kFlhaminnClassId;
    spawnActor.contentActorUniqueId    = "Flhaminn";
    spawnActor.contentActorPosition    = bahamut::map::CharacterPosition{ -120.300, 215.704, -770.100, 1.192 };
    spawnActor.contentActorAnimationId = kMotionPackDeadOnFront;

    luaRuntime.runtimeActions                              = { createContentArea };
    luaRuntime.contentRuntimeActionsByFunction["onCreate"] = { spawnActor };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "content actor motion pack stream should build");

    bahamut::map::MapRuntimeResult loginResult = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(loginResult.Succeeded(), "content actor motion pack login should process");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->contentAreas.size() == 1 && session->contentAreas[0].spawnedActors.size() == 1), "the onCreate hook should spawn the one bystander");
    BAHAMUT_REQUIRE(session->contentAreas[0].spawnedActors[0].animationId == kMotionPackDeadOnFront, "the spawned content actor should carry the motion pack the Lua call passed");

    session->character->currentPrivateArea     = "SimpleContentMan2u001";
    session->character->currentPrivateAreaType = 1;

    std::optional<bahamut::protocol::SubPacket> move =
        BuildPositionUpdatePacket(0x100, -117.242F, 215.653F, -769.757F, 1.442F, 2);
    BAHAMUT_REQUIRE(move.has_value(), "content actor motion pack move packet should build");

    bahamut::map::MapRuntimeResult streamResult = ProcessClientPacket(runtime, *move);
    BAHAMUT_REQUIRE(streamResult.Succeeded(), "content actor motion pack stream tick should process");
    BAHAMUT_REQUIRE(ContainsAddActorFromSource(streamResult.clientSends, contentActorId), "the content stream should ship the bystander");

    const bahamut::protocol::SubPacket* subStat = nullptr;
    for (const bahamut::protocol::SubPacket& packet : streamResult.clientSends)
    {
        if (packet.header.sourceId == contentActorId &&
            HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorSubStat))
        {
            subStat = &packet;
        }
    }

    BAHAMUT_REQUIRE(subStat != nullptr, "the bystander spawn should carry a SetActorSubStat packet");
    BAHAMUT_REQUIRE(ReadUInt16At(subStat->payload, kMotionPackOffset) == kMotionPackDeadOnFront, "the sub-stat should write the spawn's motion pack");
}

TEST_CASE("Login runs the Lua content area onCreate hook", "[map][map-runtime-director]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook   = bahamut::map::MapLuaHookKind::OnLogin;
    luaRuntime.contentHookExecuted = true;

    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);
    const std::uint32_t contentActorId =
        bahamut::map::MakeNpcActorId(23001, 1);

    bahamut::map::MapLuaRuntimeAction createContentArea;
    createContentArea.kind          = bahamut::map::MapLuaRuntimeActionKind::ZoneCreateContentArea;
    createContentArea.actorId       = directorActorId;
    createContentArea.memberActorId = 0x100;
    createContentArea.contentAreaClassPath =
        "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    createContentArea.contentAreaContentScript = "man0u01";
    createContentArea.contentAreaName          = "SimpleContent30079";
    createContentArea.directorPath             = "Quest/QuestDirectorMan0u001";

    bahamut::map::MapLuaRuntimeAction spawnActor;
    spawnActor.kind                 = bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnActor;
    spawnActor.contentAreaId        = 0;
    spawnActor.actorId              = contentActorId;
    spawnActor.contentActorClassId  = 2290003;
    spawnActor.contentActorUniqueId = "Niellefresne";
    spawnActor.contentActorPosition =
        bahamut::map::CharacterPosition{ -11.860, 192.000, 35.060, -0.800 };

    bahamut::map::MapLuaRuntimeAction addStarter;
    addStarter.kind          = bahamut::map::MapLuaRuntimeActionKind::DirectorAddMember;
    addStarter.actorId       = directorActorId;
    addStarter.memberActorId = 0x100;

    bahamut::map::MapLuaRuntimeAction addActor;
    addActor.kind          = bahamut::map::MapLuaRuntimeActionKind::DirectorAddMember;
    addActor.actorId       = directorActorId;
    addActor.memberActorId = contentActorId;

    bahamut::map::MapLuaRuntimeAction startGroup;
    startGroup.kind    = bahamut::map::MapLuaRuntimeActionKind::DirectorStartContentGroup;
    startGroup.actorId = directorActorId;

    bahamut::map::MapLuaRuntimeAction contentFinished;
    contentFinished.kind =
        bahamut::map::MapLuaRuntimeActionKind::ContentAreaContentFinished;
    contentFinished.contentAreaId = 0;

    luaRuntime.runtimeActions        = { createContentArea };
    luaRuntime.contentRuntimeActions = {
        spawnActor,
        addStarter,
        addActor,
        startGroup,
        contentFinished
    };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua content onCreate setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua content onCreate stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    const bool                      groupHasStarter =
        session != nullptr && !session->contentGroups.empty() && std::find(session->contentGroups[0].memberActorIds.begin(), session->contentGroups[0].memberActorIds.end(), 0x100) != session->contentGroups[0].memberActorIds.end();
    const bool groupHasContentActor =
        session != nullptr && !session->contentGroups.empty() && std::find(session->contentGroups[0].memberActorIds.begin(), session->contentGroups[0].memberActorIds.end(), contentActorId) != session->contentGroups[0].memberActorIds.end();

    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua content onCreate stream should process");
    BAHAMUT_REQUIRE(session != nullptr, "login Lua content onCreate should keep session");

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x200, contentActorId, 0x410, 0x510, 2, "contentActorEvent", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "content actor event-start packet should build");

    bahamut::map::MapRuntimeResult eventResult =
        ProcessClientPacket(runtime, *eventStart);

    // The onCreate finish tears the run down, so onDestroy follows onCreate.
    BAHAMUT_REQUIRE((luaRuntime.contentHookCalls.size() == 2 && luaRuntime.contentHookCalls[0].functionName == "onCreate" && luaRuntime.contentHookCalls[1].functionName == "onDestroy"), "login Lua content onCreate should call onCreate then the finish onDestroy");
    BAHAMUT_REQUIRE(luaRuntime.contentHookCalls[0].contentAreaId == 0, "login Lua content onCreate should pass content area id");
    BAHAMUT_REQUIRE(luaRuntime.contentHookCalls[0].functionName == "onCreate", "login Lua content onCreate should pass onCreate function");
    BAHAMUT_REQUIRE(session->contentAreas.size() == 1, "login Lua content onCreate should keep one content area");
    BAHAMUT_REQUIRE(session->contentAreas[0].isFinished, "login Lua content onCreate should mark content finished");
    BAHAMUT_REQUIRE((session->contentAreas[0].spawnedActorIds.size() == 1 && session->contentAreas[0].spawnedActorIds[0] == contentActorId), "login Lua content onCreate should store spawned actor id");
    BAHAMUT_REQUIRE(groupHasStarter, "login Lua content onCreate should add starter to content group");
    BAHAMUT_REQUIRE(groupHasContentActor, "login Lua content onCreate should add spawned actor to content group");
    BAHAMUT_REQUIRE((!session->contentGroups.empty() && session->contentGroups[0].isStarted), "login Lua content onCreate should start content group");
    BAHAMUT_REQUIRE(eventResult.Succeeded(), "content actor event start should resolve after onCreate spawn");
    BAHAMUT_REQUIRE(eventResult.eventStates.size() == 1, "content actor event start should emit event state");
    BAHAMUT_REQUIRE(eventResult.eventStates[0].ownerActorId == contentActorId, "content actor event start should preserve content owner");
}

TEST_CASE("Login applies the simple content 30002 onCreate hook", "[map][map-runtime-director]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook     = bahamut::map::MapLuaHookKind::OnLogin;
    luaRuntime.contentHookExecuted   = true;
    luaRuntime.contentHookScriptPath = "instances/quests/Rhotano_Sea/Shapeless_Melody";

    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);
    const std::uint32_t contentActorBaseId =
        bahamut::map::MakeNpcActorId(23001, 0);
    const std::array<std::uint32_t, 5> contentActorIds = {
        contentActorBaseId + 1,
        contentActorBaseId + 2,
        contentActorBaseId + 3,
        contentActorBaseId + 4,
        contentActorBaseId + 5
    };

    bahamut::map::MapLuaRuntimeAction createContentArea;
    createContentArea.kind          = bahamut::map::MapLuaRuntimeActionKind::ZoneCreateContentArea;
    createContentArea.actorId       = directorActorId;
    createContentArea.memberActorId = 0x100;
    createContentArea.contentAreaClassPath =
        "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    createContentArea.contentAreaContentScript = "man0l01";
    createContentArea.contentAreaName          = "SimpleContent30002";
    createContentArea.directorPath             = "Quest/QuestDirectorMan0l001";

    auto makeSpawn =
        [](std::uint32_t                   actorId,
           std::uint32_t                   actorClassId,
           std::string_view                uniqueId,
           bahamut::map::CharacterPosition position)
    {
        bahamut::map::MapLuaRuntimeAction action;
        action.kind                 = bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnActor;
        action.contentAreaId        = 0;
        action.actorId              = actorId;
        action.contentActorClassId  = actorClassId;
        action.contentActorUniqueId = std::string(uniqueId);
        action.contentActorPosition = position;
        return action;
    };
    auto makeAddMember =
        [directorActorId](std::uint32_t memberActorId)
    {
        bahamut::map::MapLuaRuntimeAction action;
        action.kind          = bahamut::map::MapLuaRuntimeActionKind::DirectorAddMember;
        action.actorId       = directorActorId;
        action.memberActorId = memberActorId;
        return action;
    };

    bahamut::map::MapLuaRuntimeAction startGroup;
    startGroup.kind    = bahamut::map::MapLuaRuntimeActionKind::DirectorStartContentGroup;
    startGroup.actorId = directorActorId;

    luaRuntime.runtimeActions        = { createContentArea };
    luaRuntime.contentRuntimeActions = {
        makeSpawn(contentActorIds[0], 2290001, "Yshtola", { -8.000, 16.350, 6.000, 0.500 }),
        makeSpawn(contentActorIds[1], 2290002, "Stahlmann", { 0.000, 16.350, 22.000, 3.000 }),
        makeSpawn(contentActorIds[2], 2205403, "Mob1", { -0.020, 17.350, 14.240, -2.810 }),
        makeSpawn(contentActorIds[3], 2205403, "Mob2", { -3.020, 17.350, 14.240, -2.810 }),
        makeSpawn(contentActorIds[4], 2205403, "Mob3", { -6.020, 17.350, 14.240, -2.810 }),
        makeAddMember(0x100),
        makeAddMember(directorActorId),
        makeAddMember(contentActorIds[0]),
        makeAddMember(contentActorIds[1]),
        makeAddMember(contentActorIds[2]),
        makeAddMember(contentActorIds[3]),
        makeAddMember(contentActorIds[4]),
        startGroup
    };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "SimpleContent30002 setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "SimpleContent30002 stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(result.Succeeded(), "SimpleContent30002 stream should process");
    BAHAMUT_REQUIRE(session != nullptr, "SimpleContent30002 should keep session");
    BAHAMUT_REQUIRE(session->contentAreas.size() == 1, "SimpleContent30002 should keep one content area");
    BAHAMUT_REQUIRE(!session->contentGroups.empty(), "SimpleContent30002 should keep a content group");

    const bahamut::map::MapContentAreaState&  contentArea  = session->contentAreas[0];
    const bahamut::map::MapContentGroupState& contentGroup = session->contentGroups[0];

    struct ExpectedSpawn
    {
        std::uint32_t                   actorClassId = 0;
        std::string_view                uniqueId;
        bahamut::map::CharacterPosition position;
    };

    const std::array<ExpectedSpawn, 5> expectedSpawns  = { { { 2290001, "Yshtola", { -8.000, 16.350, 6.000, 0.500 } },
                                                             { 2290002, "Stahlmann", { 0.000, 16.350, 22.000, 3.000 } },
                                                             { 2205403, "Mob1", { -0.020, 17.350, 14.240, -2.810 } },
                                                             { 2205403, "Mob2", { -3.020, 17.350, 14.240, -2.810 } },
                                                             { 2205403, "Mob3", { -6.020, 17.350, 14.240, -2.810 } } } };
    const std::array<std::uint32_t, 7> expectedMembers = {
        0x100,
        directorActorId,
        contentActorIds[0],
        contentActorIds[1],
        contentActorIds[2],
        contentActorIds[3],
        contentActorIds[4]
    };
    const bool groupHasAllMembers =
        std::all_of(
            expectedMembers.begin(),
            expectedMembers.end(),
            [&contentGroup](std::uint32_t memberActorId)
            {
                return std::find(
                           contentGroup.memberActorIds.begin(),
                           contentGroup.memberActorIds.end(),
                           memberActorId) != contentGroup.memberActorIds.end();
            });

    BAHAMUT_REQUIRE(result.clientSends.empty(), "SimpleContent30002 onCreate should stay packet silent");
    BAHAMUT_REQUIRE(luaRuntime.contentHookCalls.size() == 1, "SimpleContent30002 should call content hook once");
    BAHAMUT_REQUIRE(luaRuntime.contentHookCalls[0].contentAreaId == 0, "SimpleContent30002 should pass content area id");
    BAHAMUT_REQUIRE(luaRuntime.contentHookCalls[0].functionName == "onCreate", "SimpleContent30002 should pass onCreate hook");
    BAHAMUT_REQUIRE(!contentArea.isFinished, "SimpleContent30002 should not finish content");
    BAHAMUT_REQUIRE(contentArea.spawnedActorIds.size() == contentActorIds.size(), "SimpleContent30002 should track all spawned actor ids");
    BAHAMUT_REQUIRE(contentArea.spawnedActors.size() == expectedSpawns.size(), "SimpleContent30002 should track all spawned actor details");
    BAHAMUT_REQUIRE(contentGroup.isStarted, "SimpleContent30002 should start the content group");
    BAHAMUT_REQUIRE(contentGroup.memberActorIds.size() == expectedMembers.size(), "SimpleContent30002 should preserve member count");
    BAHAMUT_REQUIRE(groupHasAllMembers, "SimpleContent30002 should preserve all group members");

    for (std::size_t i = 0; i < expectedSpawns.size(); ++i)
    {
        const bahamut::map::MapContentActorState& actor    = contentArea.spawnedActors[i];
        const ExpectedSpawn&                      expected = expectedSpawns[i];
        BAHAMUT_REQUIRE(contentArea.spawnedActorIds[i] == contentActorIds[i], "SimpleContent30002 should preserve spawned actor id order");
        BAHAMUT_REQUIRE(actor.contentAreaId == 0, "SimpleContent30002 should preserve actor content area id");
        BAHAMUT_REQUIRE(actor.actorNumber == i + 1, "SimpleContent30002 should assign sourced actor numbers");
        BAHAMUT_REQUIRE(actor.actorId == contentActorIds[i], "SimpleContent30002 should preserve generated actor id");
        BAHAMUT_REQUIRE(actor.actorClassId == expected.actorClassId, "SimpleContent30002 should preserve actor class id");
        BAHAMUT_REQUIRE(actor.uniqueId == expected.uniqueId, "SimpleContent30002 should preserve unique id");
        BAHAMUT_REQUIRE((actor.position.x == expected.position.x && actor.position.y == expected.position.y && actor.position.z == expected.position.z && actor.position.rotation == expected.position.rotation), "SimpleContent30002 should preserve spawn position");
    }
}

TEST_CASE("Login applies the simple content 30079 onCreate hook", "[map][map-runtime-director]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook     = bahamut::map::MapLuaHookKind::OnLogin;
    luaRuntime.contentHookExecuted   = true;
    luaRuntime.contentHookScriptPath = "instances/quests/Uldah/Flowers_for_All";

    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);
    const std::uint32_t contentActorBaseId =
        bahamut::map::MakeNpcActorId(23001, 0);
    const std::array<std::uint32_t, 4> contentActorIds = {
        contentActorBaseId + 1,
        contentActorBaseId + 2,
        contentActorBaseId + 3,
        contentActorBaseId + 4
    };

    bahamut::map::MapLuaRuntimeAction createContentArea;
    createContentArea.kind          = bahamut::map::MapLuaRuntimeActionKind::ZoneCreateContentArea;
    createContentArea.actorId       = directorActorId;
    createContentArea.memberActorId = 0x100;
    createContentArea.contentAreaClassPath =
        "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    createContentArea.contentAreaContentScript = "man0u01";
    createContentArea.contentAreaName          = "SimpleContent30079";
    createContentArea.directorPath             = "Quest/QuestDirectorMan0u001";

    auto makeSpawn =
        [](std::uint32_t                   actorId,
           std::uint32_t                   actorClassId,
           std::string_view                uniqueId,
           bahamut::map::CharacterPosition position)
    {
        bahamut::map::MapLuaRuntimeAction action;
        action.kind                 = bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnActor;
        action.contentAreaId        = 0;
        action.actorId              = actorId;
        action.contentActorClassId  = actorClassId;
        action.contentActorUniqueId = std::string(uniqueId);
        action.contentActorPosition = position;
        return action;
    };
    auto makeAddMember =
        [directorActorId](std::uint32_t memberActorId)
    {
        bahamut::map::MapLuaRuntimeAction action;
        action.kind          = bahamut::map::MapLuaRuntimeActionKind::DirectorAddMember;
        action.actorId       = directorActorId;
        action.memberActorId = memberActorId;
        return action;
    };

    bahamut::map::MapLuaRuntimeAction thancredState;
    thancredState.kind       = bahamut::map::MapLuaRuntimeActionKind::ActorChangeState;
    thancredState.actorId    = contentActorIds[1];
    thancredState.actorState = 2;

    bahamut::map::MapLuaRuntimeAction startGroup;
    startGroup.kind    = bahamut::map::MapLuaRuntimeActionKind::DirectorStartContentGroup;
    startGroup.actorId = directorActorId;

    luaRuntime.runtimeActions        = { createContentArea };
    luaRuntime.contentRuntimeActions = {
        makeSpawn(contentActorIds[0], 2290003, "Niellefresne", { -11.860, 192.000, 35.060, -0.800 }),
        makeSpawn(contentActorIds[1], 2290004, "Thancred", { -26.410, 192.000, 39.520, 1.200 }),
        thancredState,
        makeSpawn(contentActorIds[2], 2203301, "Mob1", { -6.193, 192.000, 47.658, -2.224 }),
        makeSpawn(contentActorIds[3], 1090385, "Opening_Stoper", { -24.340, 192.000, 34.220, 0.000 }),
        makeAddMember(0x100),
        makeAddMember(directorActorId),
        makeAddMember(contentActorIds[0]),
        makeAddMember(contentActorIds[1]),
        makeAddMember(contentActorIds[2]),
        startGroup
    };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "SimpleContent30079 setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "SimpleContent30079 stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(result.Succeeded(), "SimpleContent30079 stream should process");
    BAHAMUT_REQUIRE(session != nullptr, "SimpleContent30079 should keep session");
    BAHAMUT_REQUIRE(session->contentAreas.size() == 1, "SimpleContent30079 should keep one content area");
    BAHAMUT_REQUIRE(!session->contentGroups.empty(), "SimpleContent30079 should keep a content group");

    const bahamut::map::MapContentAreaState&  contentArea  = session->contentAreas[0];
    const bahamut::map::MapContentGroupState& contentGroup = session->contentGroups[0];

    struct ExpectedSpawn
    {
        std::uint32_t                   actorClassId = 0;
        std::string_view                uniqueId;
        bahamut::map::CharacterPosition position;
        std::uint16_t                   actorState = 0;
    };

    const std::array<ExpectedSpawn, 4> expectedSpawns  = { { { 2290003, "Niellefresne", { -11.860, 192.000, 35.060, -0.800 }, 0 },
                                                             { 2290004, "Thancred", { -26.410, 192.000, 39.520, 1.200 }, 2 },
                                                             { 2203301, "Mob1", { -6.193, 192.000, 47.658, -2.224 }, 0 },
                                                             { 1090385, "Opening_Stoper", { -24.340, 192.000, 34.220, 0.000 }, 0 } } };
    const std::array<std::uint32_t, 5> expectedMembers = {
        0x100,
        directorActorId,
        contentActorIds[0],
        contentActorIds[1],
        contentActorIds[2]
    };
    const bool groupHasAllMembers =
        std::all_of(
            expectedMembers.begin(),
            expectedMembers.end(),
            [&contentGroup](std::uint32_t memberActorId)
            {
                return std::find(
                           contentGroup.memberActorIds.begin(),
                           contentGroup.memberActorIds.end(),
                           memberActorId) != contentGroup.memberActorIds.end();
            });

    BAHAMUT_REQUIRE(result.clientSends.empty(), "SimpleContent30079 onCreate should stay packet silent");
    BAHAMUT_REQUIRE(luaRuntime.contentHookCalls.size() == 1, "SimpleContent30079 should call content hook once");
    BAHAMUT_REQUIRE(luaRuntime.contentHookCalls[0].contentAreaId == 0, "SimpleContent30079 should pass content area id");
    BAHAMUT_REQUIRE(luaRuntime.contentHookCalls[0].functionName == "onCreate", "SimpleContent30079 should pass onCreate hook");
    BAHAMUT_REQUIRE(!contentArea.isFinished, "SimpleContent30079 should not finish content");
    BAHAMUT_REQUIRE(contentArea.spawnedActorIds.size() == contentActorIds.size(), "SimpleContent30079 should track all spawned actor ids");
    BAHAMUT_REQUIRE(contentArea.spawnedActors.size() == expectedSpawns.size(), "SimpleContent30079 should track all spawned actor details");
    BAHAMUT_REQUIRE(contentGroup.isStarted, "SimpleContent30079 should start the content group");
    BAHAMUT_REQUIRE(contentGroup.memberActorIds.size() == expectedMembers.size(), "SimpleContent30079 should preserve member count");
    BAHAMUT_REQUIRE(groupHasAllMembers, "SimpleContent30079 should preserve all group members");

    for (std::size_t i = 0; i < expectedSpawns.size(); ++i)
    {
        const bahamut::map::MapContentActorState& actor    = contentArea.spawnedActors[i];
        const ExpectedSpawn&                      expected = expectedSpawns[i];
        BAHAMUT_REQUIRE(contentArea.spawnedActorIds[i] == contentActorIds[i], "SimpleContent30079 should preserve spawned actor id order");
        BAHAMUT_REQUIRE(actor.contentAreaId == 0, "SimpleContent30079 should preserve actor content area id");
        BAHAMUT_REQUIRE(actor.actorNumber == i + 1, "SimpleContent30079 should assign sourced actor numbers");
        BAHAMUT_REQUIRE(actor.actorId == contentActorIds[i], "SimpleContent30079 should preserve generated actor id");
        BAHAMUT_REQUIRE(actor.actorClassId == expected.actorClassId, "SimpleContent30079 should preserve actor class id");
        BAHAMUT_REQUIRE(actor.actorState == expected.actorState, "SimpleContent30079 should preserve actor main state");
        BAHAMUT_REQUIRE(actor.uniqueId == expected.uniqueId, "SimpleContent30079 should preserve unique id");
        BAHAMUT_REQUIRE((actor.position.x == expected.position.x && actor.position.y == expected.position.y && actor.position.z == expected.position.z && actor.position.rotation == expected.position.rotation), "SimpleContent30079 should preserve spawn position");
    }
}

TEST_CASE("Login applies the simple content 30010 onCreate hook", "[map][map-runtime-director]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter(166));
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry({ 166 });
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook     = bahamut::map::MapLuaHookKind::OnLogin;
    luaRuntime.contentHookExecuted   = true;
    luaRuntime.contentHookScriptPath = "instances/quests/Central_Shroud/Sundered_Skies";

    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(166, 0);
    const std::uint32_t ydaActorId      = bahamut::map::MakeContentBattleNpcActorId(166, 0, 166003);
    const std::uint32_t papalymoActorId = bahamut::map::MakeContentBattleNpcActorId(166, 0, 166004);
    const std::uint32_t mob1ActorId     = bahamut::map::MakeContentBattleNpcActorId(166, 0, 166000);
    const std::uint32_t mob2ActorId     = bahamut::map::MakeContentBattleNpcActorId(166, 0, 166001);
    const std::uint32_t mob3ActorId     = bahamut::map::MakeContentBattleNpcActorId(166, 0, 166002);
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

    auto makeBattleSpawn =
        [](std::uint32_t                   battleNpcId,
           std::uint32_t                   poolId,
           std::uint32_t                   actorId,
           std::uint32_t                   actorClassId,
           std::string_view                uniqueId,
           bahamut::map::CharacterPosition position)
    {
        bahamut::map::MapLuaRuntimeAction action;
        action.kind                 = bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnBattleNpc;
        action.contentAreaId        = 0;
        action.hasContentAreaId     = true;
        action.battleNpcId          = battleNpcId;
        action.battleNpcPoolId      = poolId;
        action.actorId              = actorId;
        action.contentActorClassId  = actorClassId;
        action.contentActorUniqueId = std::string(uniqueId);
        action.contentActorPosition = position;
        return action;
    };
    auto makeSpawn =
        [](std::uint32_t                   actorId,
           std::uint32_t                   actorClassId,
           std::string_view                uniqueId,
           bahamut::map::CharacterPosition position)
    {
        bahamut::map::MapLuaRuntimeAction action;
        action.kind                 = bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnActor;
        action.contentAreaId        = 0;
        action.actorId              = actorId;
        action.contentActorClassId  = actorClassId;
        action.contentActorUniqueId = std::string(uniqueId);
        action.contentActorPosition = position;
        return action;
    };
    auto makeAddMember =
        [directorActorId](std::uint32_t memberActorId)
    {
        bahamut::map::MapLuaRuntimeAction action;
        action.kind          = bahamut::map::MapLuaRuntimeActionKind::DirectorAddMember;
        action.actorId       = directorActorId;
        action.memberActorId = memberActorId;
        return action;
    };
    auto makePartyAdd =
        [](std::uint32_t memberActorId)
    {
        bahamut::map::MapLuaRuntimeAction action;
        action.kind          = bahamut::map::MapLuaRuntimeActionKind::CurrentPartyAddMember;
        action.actorId       = 0x100;
        action.memberActorId = memberActorId;
        return action;
    };

    bahamut::map::MapLuaRuntimeAction hpLock;
    hpLock.kind          = bahamut::map::MapLuaRuntimeActionKind::PlayerSetMod;
    hpLock.actorId       = 0x100;
    hpLock.modifierId    = 114;
    hpLock.modifierValue = 1;

    luaRuntime.runtimeActions        = { createContentArea };
    luaRuntime.contentRuntimeActions = {
        makeBattleSpawn(166003, 3, ydaActorId, 2290006, "Yda", { 365.266, 4.122, -700.730, 1.566 }),
        makeBattleSpawn(
            166004,
            4,
            papalymoActorId,
            2290005,
            "Papalymo",
            { 365.890, 4.094, -706.720, -0.718 }),
        makeBattleSpawn(
            166000,
            2,
            mob1ActorId,
            2201407,
            "Mob1",
            { 374.427, 4.400, -698.711, -1.942 }),
        makeBattleSpawn(
            166001,
            2,
            mob2ActorId,
            2201407,
            "Mob2",
            { 375.377, 4.400, -700.247, -1.992 }),
        makeBattleSpawn(
            166002,
            2,
            mob3ActorId,
            2201407,
            "Mob3",
            { 375.125, 4.400, -703.591, -1.540 }),
        makePartyAdd(papalymoActorId),
        makePartyAdd(ydaActorId),
        hpLock,
        makeSpawn(
            openingStoperActorId,
            1090384,
            "Opening_Stoper",
            { 356.090, 3.740, -701.620, -1.410 }),
        makeAddMember(0x100),
        makeAddMember(directorActorId),
        makeAddMember(papalymoActorId),
        makeAddMember(ydaActorId),
        makeAddMember(mob1ActorId),
        makeAddMember(mob2ActorId),
        makeAddMember(mob3ActorId)
    };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "SimpleContent30010 setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "SimpleContent30010 stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(result.Succeeded(), "SimpleContent30010 stream should process");
    BAHAMUT_REQUIRE(session != nullptr, "SimpleContent30010 should keep session");
    BAHAMUT_REQUIRE(session->contentAreas.size() == 1, "SimpleContent30010 should keep one content area");
    BAHAMUT_REQUIRE(!session->contentGroups.empty(), "SimpleContent30010 should keep a content group");
    BAHAMUT_REQUIRE(session->currentParty.has_value(), "SimpleContent30010 should create a local current-party boundary");

    const bahamut::map::MapContentAreaState&  contentArea      = session->contentAreas[0];
    const bahamut::map::MapContentGroupState& contentGroup     = session->contentGroups[0];
    const std::array<std::uint32_t, 6>        expectedSpawnIds = {
        ydaActorId,
        papalymoActorId,
        mob1ActorId,
        mob2ActorId,
        mob3ActorId,
        openingStoperActorId
    };
    const std::array<std::uint32_t, 7> expectedMembers = {
        0x100,
        directorActorId,
        papalymoActorId,
        ydaActorId,
        mob1ActorId,
        mob2ActorId,
        mob3ActorId
    };
    const std::vector<std::uint32_t> expectedPartyMembers = {
        0x100,
        papalymoActorId,
        ydaActorId
    };

    BAHAMUT_REQUIRE(result.clientSends.empty(), "SimpleContent30010 onCreate should stay packet silent");
    BAHAMUT_REQUIRE(luaRuntime.contentHookCalls.size() == 1, "SimpleContent30010 should call content hook once");
    BAHAMUT_REQUIRE(luaRuntime.contentHookCalls[0].zoneId == 166, "SimpleContent30010 should run in Gridania battle zone");
    BAHAMUT_REQUIRE(!contentArea.isFinished, "SimpleContent30010 should not finish content from onCreate");
    BAHAMUT_REQUIRE(contentArea.spawnedActorIds.size() == expectedSpawnIds.size(), "SimpleContent30010 should track all content-owned actors");
    BAHAMUT_REQUIRE(contentArea.spawnedActors.size() == expectedSpawnIds.size(), "SimpleContent30010 should track all actor details");
    BAHAMUT_REQUIRE(!contentGroup.isStarted, "SimpleContent30010 should keep content group start director-owned");
    BAHAMUT_REQUIRE(contentGroup.memberActorIds == std::vector<std::uint32_t>(expectedMembers.begin(), expectedMembers.end()), "SimpleContent30010 should preserve member order");
    BAHAMUT_REQUIRE(session->currentParty->isLocalContentBoundary, "SimpleContent30010 current party should be a local content boundary");
    BAHAMUT_REQUIRE(session->currentParty->memberActorIds == expectedPartyMembers, "SimpleContent30010 should preserve current-party member order");
    BAHAMUT_REQUIRE((session->actorModifiers.size() == 1 && session->actorModifiers[0].actorId == 0x100 && session->actorModifiers[0].modifierId == 114 && session->actorModifiers[0].value == 1), "SimpleContent30010 should represent MinimumHpLock only");

    for (std::size_t i = 0; i < expectedSpawnIds.size(); ++i)
    {
        BAHAMUT_REQUIRE(contentArea.spawnedActorIds[i] == expectedSpawnIds[i], "SimpleContent30010 should preserve spawned actor id order");
        BAHAMUT_REQUIRE(contentArea.spawnedActors[i].actorId == expectedSpawnIds[i], "SimpleContent30010 should preserve spawned actor details order");
    }

    BAHAMUT_REQUIRE((contentArea.spawnedActors[0].isBattleNpc && contentArea.spawnedActors[0].battleNpcId == 166003 && contentArea.spawnedActors[0].battleNpcPoolId == 3 && contentArea.spawnedActors[0].actorNumber == 166003), "SimpleContent30010 should mark Yda as sourced battle spawn");
    BAHAMUT_REQUIRE((contentArea.spawnedActors[1].isBattleNpc && contentArea.spawnedActors[1].battleNpcId == 166004 && contentArea.spawnedActors[1].battleNpcPoolId == 4 && contentArea.spawnedActors[1].actorNumber == 166004), "SimpleContent30010 should mark Papalymo as sourced battle spawn");
    BAHAMUT_REQUIRE((contentArea.spawnedActors[5].uniqueId == "Opening_Stoper" && !contentArea.spawnedActors[5].isBattleNpc), "SimpleContent30010 should keep openingstoper as normal content actor");
}

TEST_CASE("Login rejects an unsupported battle NPC spawn point", "[map][map-runtime-director]")
{
    bahamut::test::TestChar    characterFixture = bahamut::test::TestChar::Create(MakeCharacter(166));
    bahamut::map::ZoneRegistry zoneRegistry     = MakeZoneRegistry({ 166 });
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook     = bahamut::map::MapLuaHookKind::OnLogin;
    luaRuntime.contentHookExecuted   = true;
    luaRuntime.contentHookScriptPath = "instances/quests/Central_Shroud/Sundered_Skies";

    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(166, 0);

    bahamut::map::MapLuaRuntimeAction createContentArea;
    createContentArea.kind          = bahamut::map::MapLuaRuntimeActionKind::ZoneCreateContentArea;
    createContentArea.actorId       = directorActorId;
    createContentArea.memberActorId = 0x100;
    createContentArea.contentAreaClassPath =
        "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    createContentArea.contentAreaContentScript = "man0g01";
    createContentArea.contentAreaName          = "SimpleContent30010";
    createContentArea.directorPath             = "Quest/QuestDirectorMan0g001";

    bahamut::map::MapLuaRuntimeAction unsupported;
    unsupported.kind                 = bahamut::map::MapLuaRuntimeActionKind::ContentAreaSpawnBattleNpc;
    unsupported.contentAreaId        = 0;
    unsupported.hasContentAreaId     = true;
    unsupported.battleNpcId          = 8;
    unsupported.battleNpcPoolId      = 2;
    unsupported.actorId              = bahamut::map::MakeContentNpcActorId(166, 8);
    unsupported.contentActorClassId  = 2201407;
    unsupported.contentActorUniqueId = "unsourced";
    unsupported.contentActorPosition = { 0.000, 0.000, 0.000, 0.000 };

    luaRuntime.runtimeActions        = { createContentArea };
    luaRuntime.contentRuntimeActions = { unsupported };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "unsupported battle spawn setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "unsupported battle spawn stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    BAHAMUT_REQUIRE(!result.Succeeded(), "unsupported battle spawn should fail runtime");
    BAHAMUT_REQUIRE(result.luaRuntimeStatus.error == bahamut::map::MapLuaRuntimeError::ActionFailed, "unsupported battle spawn should report Lua action failure");
    BAHAMUT_REQUIRE(result.luaRuntimeStatus.message.rfind("failed to apply Lua runtime action ContentAreaSpawnBattleNpc", 0) == 0, "unsupported battle spawn should report the battle spawn point action");
}

// A login director is bound and projected only in the zone it was created for.
// Quest:kickNoticeDirector creates it on the player's current zone, so a warp
// that crosses zones has to name the destination or the kick reaches an actor
// the arrival bundle never spawned.
struct TransferLoginDirectorZoneInRun
{
    bool                                      ran             = false;
    std::uint32_t                             directorActorId = 0;
    bahamut::map::ZoneInPlan                  transferPlan;
    std::uint32_t                             sessionLoginDirectorActorId = 0;
    std::vector<bahamut::protocol::SubPacket> zoneInClientSends;
    std::vector<bahamut::protocol::SubPacket> clientSends;
    // The transfer arrival's own slice of zoneInClientSends: the login bundle
    // occupies the segment before it.
    std::size_t arrivalSendOffset = 0;
    std::size_t arrivalSendCount  = 0;
};

static constexpr std::uint32_t kTransferDirectorOriginZoneId      = 23001;
static constexpr std::uint32_t kTransferDirectorDestinationZoneId = 24002;

static TransferLoginDirectorZoneInRun RunTransferZoneInWithLoginDirector(
    std::uint32_t directorZoneId)
{
    TransferLoginDirectorZoneInRun run;

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter(kTransferDirectorOriginZoneId));
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry(
        { kTransferDirectorOriginZoneId, kTransferDirectorDestinationZoneId });

    FakeMapLuaRuntime luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(directorZoneId, 0);
    run.directorActorId = directorActorId;

    bahamut::map::MapLuaRuntimeAction createDirector;
    createDirector.kind              = bahamut::map::MapLuaRuntimeActionKind::ZoneCreateDirector;
    createDirector.actorId           = directorActorId;
    createDirector.directorPath      = "AfterQuestWarpDirector";
    createDirector.destinationZoneId = directorZoneId;

    bahamut::map::MapLuaRuntimeAction startDirector;
    startDirector.kind                   = bahamut::map::MapLuaRuntimeActionKind::DirectorStartDirector;
    startDirector.actorId                = directorActorId;
    startDirector.directorSpawnImmediate = true;

    bahamut::map::MapLuaRuntimeAction addDirector;
    addDirector.kind    = bahamut::map::MapLuaRuntimeActionKind::AddDirector;
    addDirector.actorId = directorActorId;

    bahamut::map::MapLuaRuntimeAction setLoginDirector;
    setLoginDirector.kind    = bahamut::map::MapLuaRuntimeActionKind::SetLoginDirector;
    setLoginDirector.actorId = directorActorId;

    bahamut::map::MapLuaRuntimeAction kickEvent;
    kickEvent.kind      = bahamut::map::MapLuaRuntimeActionKind::KickEvent;
    kickEvent.actorId   = directorActorId;
    kickEvent.eventName = "noticeEvent";
    kickEvent.eventType = 5;
    kickEvent.luaParams = { LuaString("noticeEvent") };

    bahamut::map::MapLuaRuntimeAction zoneChange;
    zoneChange.kind                = bahamut::map::MapLuaRuntimeActionKind::WorldManagerDoZoneChange;
    zoneChange.actorId             = 0x100;
    zoneChange.destinationZoneId   = kTransferDirectorDestinationZoneId;
    zoneChange.spawnType           = 2;
    zoneChange.destinationPosition = bahamut::map::CharacterPosition{ 9.000, 8.000, 7.000, 1.500 };

    luaRuntime.runtimeActions = {
        createDirector,
        startDirector,
        addDirector,
        setLoginDirector,
        kickEvent,
        zoneChange
    };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    if (!bytes.has_value())
    {
        return run;
    }

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    if (!result.Succeeded() || result.zoneInPlans.size() != 2 || session == nullptr ||
        result.zoneInClientSendSegments.empty())
    {
        return run;
    }

    const bahamut::map::ZoneInClientSendSegment& arrival =
        result.zoneInClientSendSegments.back();

    run.ran                         = true;
    run.transferPlan                = result.zoneInPlans[1];
    run.sessionLoginDirectorActorId = session->loginDirectorActorId;
    run.zoneInClientSends           = result.zoneInClientSends;
    run.clientSends                 = result.clientSends;
    run.arrivalSendOffset           = arrival.zoneInClientSendOffset;
    run.arrivalSendCount            = arrival.zoneInClientSendCount;
    return run;
}

// The self player's bind params are the last Player_work instantiate in the
// stream: the login bundle carries one before the transfer bundle's.
static std::optional<bahamut::protocol::SubPacket> FindLastSelfPlayerInstantiate(
    std::span<const bahamut::protocol::SubPacket> packets)
{
    constexpr std::size_t  kPlayerScriptPathOffset = 0x45;
    const std::string_view playerScriptPath        = "/Chara/Player/Player_work";

    std::optional<bahamut::protocol::SubPacket> found;
    for (const bahamut::protocol::SubPacket& packet : packets)
    {
        if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::ActorInstantiate) &&
            PayloadMatchesString(packet, kPlayerScriptPathOffset, playerScriptPath))
        {
            found = packet;
        }
    }

    return found;
}

static std::optional<std::size_t> FindDirectorInstantiateIndex(
    std::span<const bahamut::protocol::SubPacket> packets,
    std::uint32_t                                 directorActorId)
{
    for (std::size_t index = 0; index < packets.size(); ++index)
    {
        if (HasOpcode(packets[index], bahamut::protocol::MapServerOpcode::ActorInstantiate) &&
            packets[index].header.sourceId == directorActorId)
        {
            return index;
        }
    }

    return std::nullopt;
}

TEST_CASE("Transfer zone-in binds a login director created for the destination", "[map][map-runtime-director]")
{
    const TransferLoginDirectorZoneInRun run =
        RunTransferZoneInWithLoginDirector(kTransferDirectorDestinationZoneId);
    BAHAMUT_REQUIRE(run.ran, "destination-zone login director run should login, warp, and keep both plans");

    BAHAMUT_REQUIRE((run.arrivalSendCount != 0 && run.arrivalSendOffset + run.arrivalSendCount <= run.zoneInClientSends.size()), "the transfer arrival should own a segment of the zone-in sends");

    // Scoped to the arrival segment: a hit anywhere in the stream would also be
    // satisfied by the login bundle, which is not what this test claims.
    const std::span<const bahamut::protocol::SubPacket> arrivalSends =
        std::span<const bahamut::protocol::SubPacket>(run.zoneInClientSends)
            .subspan(run.arrivalSendOffset, run.arrivalSendCount);

    const std::optional<bahamut::protocol::SubPacket> playerInstantiate =
        FindLastSelfPlayerInstantiate(run.zoneInClientSends);
    const std::optional<std::size_t> directorInstantiate =
        FindDirectorInstantiateIndex(arrivalSends, run.directorActorId);
    BAHAMUT_REQUIRE(playerInstantiate.has_value(), "destination-zone login director transfer should instantiate the self player");
    BAHAMUT_REQUIRE(directorInstantiate.has_value(), "a login director created for the destination should ride the arrival bundle");

    const std::vector<std::uint8_t> expectedPlayerLoginDirectorFlags = {
        0x04,
        0x04,
        0x03,
        0x06,
        static_cast<std::uint8_t>((run.directorActorId >> 24) & 0xFF),
        static_cast<std::uint8_t>((run.directorActorId >> 16) & 0xFF),
        static_cast<std::uint8_t>((run.directorActorId >> 8) & 0xFF),
        static_cast<std::uint8_t>(run.directorActorId & 0xFF),
        0x03,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x04
    };
    constexpr std::size_t  kPlayerScriptPathOffset = 0x45;
    const std::string_view playerScriptPath        = "/Chara/Player/Player_work";
    const std::size_t      loginDirectorFlagOffset =
        kPlayerScriptPathOffset + playerScriptPath.size() + 1;

    BAHAMUT_REQUIRE(run.transferPlan.kind == bahamut::map::ZoneInKind::Transfer, "the second plan should be the transfer zone-in");
    BAHAMUT_REQUIRE(run.transferPlan.zoneId == kTransferDirectorDestinationZoneId, "the transfer plan should target the destination zone");
    BAHAMUT_REQUIRE(run.transferPlan.loginDirectorActorId == run.directorActorId, "the transfer plan should keep a login director created for the destination");
    BAHAMUT_REQUIRE(run.transferPlan.droppedLoginDirectorActorId == 0, "a destination-zone login director should record no drop");
    BAHAMUT_REQUIRE(run.sessionLoginDirectorActorId == run.directorActorId, "the session should keep the login director across the warp");
    BAHAMUT_REQUIRE(PayloadMatchesBytes(*playerInstantiate, loginDirectorFlagOffset, expectedPlayerLoginDirectorFlags), "the arrival self-player init should bind the login director actor");
    BAHAMUT_REQUIRE(PayloadMatchesString(arrivalSends[*directorInstantiate], 0x45, "/Director/AfterQuestWarpDirector"), "the projected director should bind its class path");
    BAHAMUT_REQUIRE(CountOpcode(run.clientSends, bahamut::protocol::MapServerOpcode::KickEvent) == 1, "the notice kick should ship for the director the bundle spawned");
}

TEST_CASE("Transfer zone-in drops a login director from another zone", "[map][map-runtime-director]")
{
    const TransferLoginDirectorZoneInRun run =
        RunTransferZoneInWithLoginDirector(kTransferDirectorOriginZoneId);
    BAHAMUT_REQUIRE(run.ran, "origin-zone login director run should login, warp, and keep both plans");

    const std::optional<bahamut::protocol::SubPacket> playerInstantiate =
        FindLastSelfPlayerInstantiate(run.zoneInClientSends);
    BAHAMUT_REQUIRE(playerInstantiate.has_value(), "origin-zone login director transfer should instantiate the self player");

    const std::vector<std::uint8_t> expectedNoDirectorFlags = {
        0x04,
        0x04,
        0x04,
        0x03,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x04
    };
    constexpr std::size_t  kPlayerScriptPathOffset = 0x45;
    const std::string_view playerScriptPath        = "/Chara/Player/Player_work";
    const std::size_t      loginDirectorFlagOffset =
        kPlayerScriptPathOffset + playerScriptPath.size() + 1;

    BAHAMUT_REQUIRE(run.transferPlan.loginDirectorActorId == 0, "a login director created for another zone should not bind on arrival");
    BAHAMUT_REQUIRE(run.transferPlan.droppedLoginDirectorActorId == run.directorActorId, "the plan should record which login director it dropped");
    BAHAMUT_REQUIRE(run.transferPlan.droppedLoginDirectorZoneId == kTransferDirectorOriginZoneId, "the recorded drop should name the director's own zone");
    BAHAMUT_REQUIRE(PayloadMatchesBytes(*playerInstantiate, loginDirectorFlagOffset, expectedNoDirectorFlags), "the arrival self-player init should carry the no-director variant");
    BAHAMUT_REQUIRE(!FindDirectorInstantiateIndex(run.zoneInClientSends, run.directorActorId).has_value(), "an off-zone director must not be projected into the arrival bundle");
}

TEST_CASE("Guildleve session admission fails interrupted attempts and preserves saved results", "[map][map-runtime-director]")
{
    using namespace bahamut::map;
    using State                          = CharacterRegionalGuildleve::AttemptState;
    auto                       character = MakeCharacter();
    CharacterRegionalGuildleve journal{ 0, 120, false, false };
    journal.attemptCount = 3;
    journal.aimTargets   = { 2, 0, 0, 0 };
    journal.aimCurrent   = { 1, 0, 0, 0 };
    journal.rewardGil    = 777;
    journal.rewardExp    = 888;
    journal.SetAttemptState(State::Active);
    journal.startTime = 500;
    SECTION("normal hydration leaves a live attempt active; admission saves Failed")
    {
        character.regionalGuildleves.push_back(journal);
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
        const auto                                                liveRead = LoadCharacterCore(0x100);
        REQUIRE(liveRead.Succeeded());
        CHECK(liveRead.character->regionalGuildleves[0].state == State::Active);
        CHECK(dbInterface.db.callsMatching(kSaveCharacterRegionalGuildleveSql).empty());
        auto                zones = MakeZoneRegistry();
        MapSessionContainer sessions;
        const auto          admitted = sessions.ApplySessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }, zones);
        REQUIRE(admitted.Succeeded());
        const auto& recovered = sessions.GetSession(0x100)->character->regionalGuildleves[0];
        CHECK(recovered.state == State::Failed);
        CHECK(recovered.attemptCount == 3);
        CHECK(recovered.aimCurrent == journal.aimCurrent);
        CHECK(recovered.rewardGil == 777);
        CHECK(recovered.rewardExp == 888);
        CHECK_FALSE(recovered.rewardClaimed);
        CHECK(dbInterface.db.callsMatching(kSavePublisherTerminalSql).size() == 1);
        const auto repeated = sessions.ApplySessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }, zones);
        REQUIRE(repeated.Succeeded());
        CHECK(dbInterface.db.callsMatching(kSavePublisherTerminalSql).size() == 1);
    }
    SECTION("a rejected reload transaction prevents session admission")
    {
        character.regionalGuildleves.push_back(journal);
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
        dbInterface.db.onFailureOnce(std::string(kSaveCharacterRegionalGuildleveSql), 0);
        auto                zones = MakeZoneRegistry();
        MapSessionContainer sessions;
        const auto          admitted = sessions.ApplySessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }, zones);
        CHECK_FALSE(admitted.Succeeded());
        CHECK(sessions.GetSession(0x100) == nullptr);
        const auto stored = LoadCharacterCore(0x100);
        REQUIRE(stored.Succeeded());
        CHECK(stored.character->regionalGuildleves[0].state == State::Active);
        CHECK(dbInterface.db.callsMatching(kSavePublisherTerminalSql).empty());
    }
    SECTION("saved Completed remains unclaimed and keeps its quote")
    {
        journal.SetAttemptState(State::Completed);
        journal.startTime      = 0;
        journal.completionTime = 700;
        journal.aimCurrent     = journal.aimTargets;
        character.regionalGuildleves.push_back(journal);
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
        auto                                                      zones = MakeZoneRegistry();
        MapSessionContainer                                       sessions;
        REQUIRE(sessions.ApplySessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }, zones).Succeeded());
        const auto& recovered = sessions.GetSession(0x100)->character->regionalGuildleves[0];
        CHECK(recovered.state == State::Completed);
        CHECK_FALSE(recovered.rewardClaimed);
        CHECK(recovered.completionTime == 700);
        CHECK(recovered.rewardGil == 777);
        CHECK(recovered.rewardExp == 888);
        CHECK(dbInterface.db.callsMatching(kSaveCharacterRegionalGuildleveSql).empty());
    }
}

TEST_CASE("Guildleve interaction prefix and aims save and replay together", "[map][guildleve][database][map-runtime-director]")
{
    using namespace bahamut::map;
    using State = CharacterRegionalGuildleve::AttemptState;
    CharacterRegionalGuildleve quote;
    quote.guildleveId            = 10889;
    quote.slot                   = 0;
    quote.aimTargets             = { 5, 0, 0, 0 };
    quote.rewardGil              = 70;
    quote.rewardExp              = 450;
    auto character               = MakeCharacter();
    character.regionalGuildleves = { quote };
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
    const auto                                                id = dbInterface.db.character().id;
    quote                                                        = LoadCharacterCore(id).character->regionalGuildleves.front();
    quote.SetAttemptState(State::Active);
    quote.startTime = static_cast<std::uint32_t>(std::time(nullptr));
    REQUIRE(SaveRegionalGuildleve(id, quote).Succeeded());
    const std::array<std::uint8_t, 5> slots{ 0, 0, 0, 0, 0 };
    const auto                        deadline = quote.startTime + 1200;
    auto                              read     = [&]()
    {
        return ReadGuildleveInteractionProgress(id, quote, slots, deadline);
    };
    SECTION("out of order and stale attempts cannot advance")
    {
        CHECK_FALSE(RecordGuildleveInteractionStage(id, quote, slots, 1, deadline).save.Succeeded());
        auto stale = quote;
        ++stale.attemptCount;
        CHECK_FALSE(RecordGuildleveInteractionStage(id, stale, slots, 0, deadline).save.Succeeded());
        const auto empty = read();
        REQUIRE(empty.save.Succeeded());
        CHECK(empty.stageCount == 0);
        CHECK(empty.journal.aimCurrent[0] == 0);
    }
    SECTION("overlapping duplicate and repeat keep one effect")
    {
        GuildleveInteractionProgress overlap;
        dbInterface.db.onNextCommit([&]
                                    {
                                        overlap = RecordGuildleveInteractionStage(id, quote, slots, 0, deadline);
                                    });
        const auto first = RecordGuildleveInteractionStage(id, quote, slots, 0, deadline);
        REQUIRE(first.save.Succeeded());
        REQUIRE(overlap.save.Succeeded());
        CHECK(overlap.stageCount == 1);
        CHECK(overlap.lastRecordedAt == first.lastRecordedAt);
        const auto repeated = RecordGuildleveInteractionStage(id, quote, slots, 0, deadline);
        REQUIRE(repeated.save.Succeeded());
        CHECK(repeated.journal.aimCurrent[0] == 1);
        CHECK(repeated.stageCount == 1);
        CHECK(dbInterface.db.callsMatching(kInsertGuildleveEvidenceSql).size() == 1);
    }
    SECTION("an aim failure rolls the receipt back")
    {
        dbInterface.db.onFailureOnce(std::string(kSaveGuildleveEvidenceAimSql), 1);
        CHECK_FALSE(RecordGuildleveInteractionStage(id, quote, slots, 0, deadline).save.Succeeded());
        const auto empty = read();
        REQUIRE(empty.save.Succeeded());
        CHECK(empty.stageCount == 0);
        CHECK(empty.journal.aimCurrent[0] == 0);
        REQUIRE(RecordGuildleveInteractionStage(id, quote, slots, 0, deadline).save.Succeeded());
    }
    SECTION("lost save reply is reconciled from the saved prefix")
    {
        dbInterface.db.onNextCommit([]
                                    {
                                    },
                                    true);
        CHECK_FALSE(RecordGuildleveInteractionStage(id, quote, slots, 0, deadline).save.Succeeded());
        const auto recovered = read();
        REQUIRE(recovered.save.Succeeded());
        CHECK(recovered.stageCount == 1);
        CHECK(recovered.journal.aimCurrent[0] == 1);
        const auto repeated = RecordGuildleveInteractionStage(id, quote, slots, 0, deadline);
        REQUIRE(repeated.save.Succeeded());
        CHECK(repeated.lastRecordedAt == recovered.lastRecordedAt);
    }
    SECTION("completion failure holds a replayable prefix and terminal cleanup is atomic")
    {
        GuildleveInteractionProgress progress;
        for (std::uint16_t stage = 0; stage < slots.size(); ++stage)
        {
            progress = RecordGuildleveInteractionStage(id, quote, slots, stage, deadline);
            REQUIRE(progress.save.Succeeded());
        }
        auto terminal = progress.journal;
        terminal.SetAttemptState(State::Completed);
        terminal.startTime      = 0;
        terminal.completionTime = progress.lastRecordedAt;
        dbInterface.db.onFailureOnce(std::string(kDeleteGuildleveEvidenceSql), 1);
        CHECK_FALSE(SaveRegionalGuildleve(id, terminal).Succeeded());
        REQUIRE(read().save.Succeeded());
        CHECK(read().stageCount == 5);
        REQUIRE(SaveRegionalGuildleve(id, terminal).Succeeded());
        const auto receipts = bahamut::db::PreparedStmt(std::string(kReadGuildleveEvidenceSql), id, quote.guildleveId, quote.attemptCount);
        REQUIRE(receipts);
        CHECK_FALSE(receipts->Next());
        const auto saved = LoadCharacterCore(id);
        REQUIRE(saved.Succeeded());
        CHECK(saved.character->regionalGuildleves.front().state == State::Completed);
        CHECK(saved.character->regionalGuildleves.front().completionTime == progress.lastRecordedAt);
    }
    SECTION("admission fails interruption and removes its ordered interaction receipts")
    {
        REQUIRE(RecordGuildleveInteractionStage(id, quote, slots, 0, deadline).save.Succeeded());
        MapSessionContainer sessions;
        const auto          zones = MakeZoneRegistry();
        REQUIRE(sessions.ApplySessionBegin({ id, true }, zones).Succeeded());
        CHECK(sessions.GetSession(id)->character->regionalGuildleves.front().state == State::Failed);
        const auto receipts = bahamut::db::PreparedStmt(std::string(kReadGuildleveEvidenceSql), id, quote.guildleveId, quote.attemptCount);
        REQUIRE(receipts);
        CHECK_FALSE(receipts->Next());
    }
}

TEST_CASE("Guildleve ordered events use exact live sources and hold the terminal result", "[map][guildleve][lua][database][map-runtime-director]")
{
    using namespace bahamut::map;
    using State                     = CharacterRegionalGuildleve::AttemptState;
    const std::uint16_t guildleveId = GENERATE(std::uint16_t{ 5 }, std::uint16_t{ 10863 }, std::uint16_t{ 10889 }, std::uint16_t{ 10890 }, std::uint16_t{ 10891 }, std::uint16_t{ 10892 }, std::uint16_t{ 10893 }, std::uint16_t{ 10894 }, std::uint16_t{ 10895 }, std::uint16_t{ 6 }, std::uint16_t{ 7 }, std::uint16_t{ 8 }, std::uint16_t{ 9 }, std::uint16_t{ 10 }, std::uint16_t{ 11 }, std::uint16_t{ 10864 });
    const bool          tutorial    = guildleveId >= 5 && guildleveId <= 11;
    const bool          collection  = guildleveId == 10863 || guildleveId == 10864;
    const std::uint32_t zoneId      = tutorial ? 128 : collection ? 130
                                                                  : 129;
    std::ifstream       input(tutorial ? "data/guildleves/lower_la_noscea/" + std::to_string(guildleveId) + ".yaml" : collection ? bahamut::test::CollectGuildlevePlacementPath(guildleveId)
                                                                                                                                 : "data/guildleves/western_la_noscea/" + std::to_string(guildleveId) + ".yaml");
    REQUIRE(input);
    const std::string    text((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    const auto           placement = std::make_shared<const data::guildleves::Placement>(data::guildleves::Decode(text));
    MapLuaGuildleveEntry entry;
    entry.guildleveId  = guildleveId;
    entry.classType    = 1;
    const auto catalog = bahamut::db::PreparedStmt("SELECT level,aetheryte,time_limit,aim_num1,item1 FROM guildleve WHERE id=?", guildleveId);
    REQUIRE(catalog);
    REQUIRE(catalog->Next());
    entry.level     = catalog->Get<std::uint16_t>("level");
    entry.aetheryte = catalog->Get<std::uint32_t>("aetheryte");
    entry.timeLimit = catalog->Get<std::uint8_t>("time_limit");
    entry.aim1      = catalog->Get<std::int8_t>("aim_num1");
    entry.item1     = catalog->Get<std::uint32_t>("item1");
    std::vector<MapLuaItemEntry> items;
    if (collection)
    {
        const auto row = bahamut::db::PreparedStmt("SELECT item_id,name,category,max_stack,is_rare,is_exclusive FROM item WHERE item_id=?", entry.item1);
        REQUIRE(row);
        REQUIRE(row->Next());
        MapLuaItemEntry item;
        item.itemId      = row->Get<std::uint32_t>("item_id");
        item.name        = row->Get<std::string>("name");
        item.category    = row->Get<std::string>("category");
        item.maxStack    = row->Get<std::uint32_t>("max_stack");
        item.isRare      = row->Get<bool>("is_rare");
        item.isExclusive = row->Get<bool>("is_exclusive");
        items.push_back(item);
    }
    entry.placement = placement;
    CharacterRegionalGuildleve quote;
    quote.guildleveId       = guildleveId;
    quote.aimTargets        = { static_cast<std::uint8_t>(entry.aim1), 0, 0, 0 };
    quote.rewardGil         = 100;
    quote.rewardExp         = 500;
    auto character          = MakeCharacter();
    character.currentZoneId = zoneId;
    // This narrow catalog models a returning character, without starter items.
    character.playTime           = 900;
    character.position           = { placement->markers[0].x, placement->markers[0].y, placement->markers[0].z, 0 };
    character.regionalGuildleves = { quote };
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
    const auto                                                id    = dbInterface.db.character().id;
    auto                                                      zones = MakeZoneRegistry({ zoneId });
    bahamut::lua::LuaHost                                     host(std::filesystem::path("scripts"));
    LuaHostMapRuntime                                         luaRuntime(host, {}, {}, items, {}, {}, {}, { entry });
    REQUIRE(luaRuntime.FindGuildleveDefinition(guildleveId));
    sol::state_view state(host.RawState());
    if (collection)
    {
        state["bahamut"]["guildleve"]["_byId"][guildleveId]["contentScript"] = "content/Stages";
    }
    const sol::object sourceKey = state["bahamut"]["guildleve"]["_byId"][guildleveId]["_source"];
    REQUIRE(sourceKey.get_type() == sol::type::string);
    CHECK(sourceKey.as<std::string>() == "scripts/guildleves/regional.lua");
    SeededMapRuntime runtime(zones, luaRuntime);
    REQUIRE(runtime.ProcessSessionBegin({ id, true }).Succeeded());
    auto* session = runtime.Sessions().GetSession(id);
    REQUIRE(session);
    const auto login = BuildLanguageCodePacket(id, 1);
    REQUIRE(login);
    const auto loginBytes = MakeStream({ *login });
    REQUIRE(loginBytes);
    const auto loginResult = runtime.ProcessClientPacketStream(*loginBytes);
    INFO("ordered login runtime=" << ToString(loginResult.error)
                                  << "; packet=" << static_cast<unsigned>(loginResult.packetError)
                                  << "; lua=" << static_cast<unsigned>(loginResult.luaRuntimeStatus.error)
                                  << "; hook=" << static_cast<unsigned>(loginResult.luaRuntimeStatus.hook)
                                  << "; script=" << loginResult.luaRuntimeStatus.scriptPath
                                  << "; function=" << loginResult.luaRuntimeStatus.functionName
                                  << "; message=" << loginResult.luaRuntimeStatus.message
                                  << "; events=" << loginResult.events.size());
    REQUIRE(loginResult.Succeeded());
    session->directors.clear();
    session->contentAreas.clear();
    quote = session->character->regionalGuildleves.front();
    quote.SetAttemptState(State::Active);
    quote.startTime = static_cast<std::uint32_t>(std::time(nullptr));
    REQUIRE(SaveRegionalGuildleve(id, quote).Succeeded());
    session->character->regionalGuildleves.front() = quote;
    session->character->currentPrivateArea         = placement->contentAreaName;
    session->character->currentPrivateAreaType     = 1;
    const auto       masterId                      = MakeDirectorActorId(zoneId, 0);
    MapDirectorState master;
    master.actorId                = masterId;
    master.zoneId                 = zoneId;
    master.scriptPath             = tutorial ? "Guildleve/PrivateGLBattleTutorial" : "Guildleve/PrivateGLBattleGatherNormal";
    master.isOwned                = true;
    master.isStarted              = true;
    master.registrationGeneration = 71;
    master.guildleve.emplace();
    master.guildleve->guildleveId  = guildleveId;
    master.guildleve->attemptCount = quote.attemptCount;
    master.guildleve->startTime    = quote.startTime;
    master.guildleve->aimNum       = quote.aimTargets;
    master.guildleve->phase        = MapDirectorState::Guildleve::Phase::Started;
    session->directors.push_back(master);
    MapDirectorState areaDirector;
    areaDirector.actorId                = MakeDirectorActorId(zoneId, 1);
    areaDirector.zoneId                 = zoneId;
    areaDirector.scriptPath             = "Guildleve/GuildleveContentArea";
    areaDirector.isOwned                = true;
    areaDirector.isStarted              = true;
    areaDirector.registrationGeneration = 72;
    session->directors.push_back(areaDirector);
    MapContentAreaState area;
    area.contentAreaId                           = 1;
    area.ownerSessionId                          = id;
    area.starterActorId                          = id;
    area.parentZoneId                            = zoneId;
    area.privateAreaType                         = session->character->currentPrivateAreaType;
    area.directorActorId                         = areaDirector.actorId;
    area.directorPath                            = areaDirector.scriptPath;
    area.guildleveId                             = guildleveId;
    area.guildleveAttemptCount                   = quote.attemptCount;
    area.guildleveDirectorActorId                = masterId;
    area.areaName                                = placement->contentAreaName;
    area.contentScript                           = "content/Stages";
    area.registrationGeneration                  = 73;
    area.instanceSlot                            = 1;
    session->character->currentContentInstanceId = ContentInstanceIdOf(area);
    for (const auto& source : *placement->interactionSources)
    {
        const auto&          marker = placement->markers[source.markerIndex];
        MapContentActorState actor;
        actor.contentAreaId          = area.contentAreaId;
        actor.actorId                = MakeContentSpawnActorId(zoneId, area.instanceSlot, source.stageIndex + 1);
        actor.actorClassId           = source.actorClassId;
        actor.uniqueId               = source.uniqueId;
        actor.position               = { marker.x, marker.y, marker.z, 0 };
        actor.registrationGeneration = 80 + source.stageIndex;
        runtime.AttachContentSpawnMetadata(area, actor);
        area.spawnedActorIds.push_back(actor.actorId);
        area.spawnedActors.push_back(actor);
    }
    session->contentAreas.push_back(area);
    const auto& replayPosition = session->character->position;
    const auto  move           = BuildPositionUpdatePacket(id, static_cast<float>(replayPosition.x), static_cast<float>(replayPosition.y), static_cast<float>(replayPosition.z), static_cast<float>(replayPosition.rotation), 2);
    REQUIRE(move);
    const auto moveBytes = MakeStream({ *move });
    REQUIRE(moveBytes);
    const auto replay = runtime.ProcessClientPacketStream(*moveBytes);
    INFO("ordered replay runtime=" << ToString(replay.error)
                                   << "; lua=" << static_cast<unsigned>(replay.luaRuntimeStatus.error)
                                   << "; message=" << replay.luaRuntimeStatus.message);
    REQUIRE(replay.Succeeded());
    for (const auto& interactionActor : session->contentAreas.front().spawnedActors)
    {
        CHECK(ContainsAddActorFromSource(replay.clientSends, interactionActor.actorId));
        const bahamut::protocol::SubPacket* instantiate   = nullptr;
        const bahamut::protocol::SubPacket* talkCondition = nullptr;
        for (const auto& replayPacket : replay.clientSends)
        {
            if (replayPacket.header.sourceId != interactionActor.actorId)
            {
                continue;
            }
            if (HasOpcode(replayPacket, bahamut::protocol::MapServerOpcode::ActorInstantiate))
            {
                instantiate = &replayPacket;
            }
            else if (HasOpcode(replayPacket, bahamut::protocol::MapServerOpcode::SetTalkEventCondition))
            {
                talkCondition = &replayPacket;
            }
        }
        REQUIRE(instantiate);
        CHECK(PayloadMatchesString(*instantiate, 0x24, "PopulaceStandard"));
        CHECK(PayloadMatchesString(*instantiate, 0x45, "/chara/npc/populace/PopulaceStandard"));
        REQUIRE(talkCondition);
        CHECK(ReadUInt8At(talkCondition->payload, 0) == 1);
        CHECK(ReadUInt8At(talkCondition->payload, 1) == 0);
        CHECK(PayloadMatchesString(*talkCondition, 0x02, "talkDefault"));
    }
    const auto                stageCount      = static_cast<std::uint16_t>(placement->interactionSources->size());
    const auto                deadlineSeconds = static_cast<std::uint32_t>(entry.timeLimit) * 60U;
    std::vector<std::uint8_t> slots;
    for (const auto& source : *placement->interactionSources)
    {
        slots.push_back(source.aimSlot);
    }
    GuildleveCollectionStageRequest collectionRequest;
    collectionRequest.journal       = quote;
    collectionRequest.stageAimSlots = slots;
    collectionRequest.deadlineUtc   = quote.startTime + deadlineSeconds;
    for (const auto& item : items)
    {
        InventoryOperation output;
        output.packageId   = kCharacterItemPackageNormal;
        output.itemId      = item.itemId;
        output.quantity    = 1;
        output.maxStack    = item.maxStack;
        output.isExclusive = item.isExclusive;
        collectionRequest.stageOutputs.assign(stageCount, output);
    }
    auto savedProgress = [&]()
    {
        return collection ? AcquireGuildleveCollectionStage(id, collectionRequest).progress : ReadGuildleveInteractionProgress(id, quote, slots, quote.startTime + deadlineSeconds);
    };
    runtime.TickContentUpdate(0);
    CHECK(session->character->regionalGuildleves.front().state == State::Active);
    CHECK_FALSE(session->directors.front().guildleve->pendingTerminalJournal);
    CHECK(dbInterface.db.callsMatching(kInsertGuildleveEvidenceSql).empty());
    auto click = [&](std::uint16_t stage)
    {
        const auto actorId = session->contentAreas.front().spawnedActors[stage].actorId;
        const auto packet  = BuildEventStartPacket(id, actorId, actorId, 0, 0, 2, "talkDefault", { 0x0F });
        REQUIRE(packet);
        const auto bytes = MakeStream({ *packet });
        REQUIRE(bytes);
        return runtime.ProcessClientPacketStream(*bytes);
    };
    auto checkTerminalSaveReentry = [&]()
    {
        CHECK(session->guildleveTerminalSaving);
        const auto generation             = session->registrationGeneration;
        auto       begin                  = bahamut::ipc::SessionBegin{ id, true };
        begin.worldRegistrationGeneration = session->worldRegistrationGeneration;
        REQUIRE_FALSE(runtime.ProcessSessionBegin(begin).Succeeded());
        auto end                        = bahamut::ipc::SessionEnd{ id };
        end.worldRegistrationGeneration = session->worldRegistrationGeneration;
        REQUIRE_FALSE(runtime.ProcessSessionEnd(end).Succeeded());
        REQUIRE(runtime.Sessions().GetSession(id) == session);
        CHECK(session->registrationGeneration == generation);
    };
    SECTION("stage save blocks synchronous session replacement and releases its guard")
    {
        bool observedCommit = false;
        dbInterface.db.onNextCommit([&]
                                    {
                                        observedCommit = true;
                                        CHECK(session->guildleveInteractionSaving);
                                        const auto generation             = session->registrationGeneration;
                                        auto       begin                  = bahamut::ipc::SessionBegin{ id, true };
                                        begin.worldRegistrationGeneration = session->worldRegistrationGeneration;
                                        CHECK_FALSE(runtime.ProcessSessionBegin(begin).Succeeded());
                                        auto end                        = bahamut::ipc::SessionEnd{ id };
                                        end.worldRegistrationGeneration = session->worldRegistrationGeneration;
                                        CHECK_FALSE(runtime.ProcessSessionEnd(end).Succeeded());
                                        REQUIRE(runtime.Sessions().GetSession(id) == session);
                                        CHECK(session->registrationGeneration == generation);
                                    });
        static_cast<void>(click(0));
        CHECK(observedCommit);
        CHECK_FALSE(session->guildleveInteractionSaving);
        CHECK_FALSE(session->guildleveItemReloadPending);
        CHECK(session->character->regionalGuildleves.front().aimCurrent[0] == (tutorial ? 0 : 1));
        auto end                        = bahamut::ipc::SessionEnd{ id };
        end.worldRegistrationGeneration = session->worldRegistrationGeneration;
        CHECK(runtime.ProcessSessionEnd(end).Succeeded());
    }
    SECTION("real onCreate decodes the current native spawn signature")
    {
        luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
        const auto created = luaRuntime.CallContentHook(*session, zoneId, tutorial ? "sea0Field02" : collection ? "sea0Field04"
                                                                                                                : "sea0Field03",
                                                        area.contentAreaId,
                                                        "onCreate");
        REQUIRE(created.Succeeded());
        REQUIRE(created.executed);
        std::uint16_t sourceCount = 0;
        std::uint16_t anchorCount = 0;
        for (const auto& action : created.runtimeActions)
        {
            if (action.kind == MapLuaRuntimeActionKind::ContentAreaSpawnActor)
            {
                REQUIRE(sourceCount < stageCount);
                const auto& source = (*placement->interactionSources)[sourceCount];
                const auto& marker = placement->markers[source.markerIndex];
                CHECK(action.contentActorClassId == source.actorClassId);
                CHECK(action.contentActorUniqueId == source.uniqueId);
                CHECK(action.contentActorPosition.x == marker.x);
                CHECK(action.contentActorPosition.y == marker.y);
                CHECK(action.contentActorPosition.z == marker.z);
                ++sourceCount;
            }
            else if (action.kind == MapLuaRuntimeActionKind::ContentAreaSpawnBattleNpc)
            {
                REQUIRE(anchorCount < placement->markers.size());
                CHECK(action.battleNpcId == placement->markers[anchorCount].anchorBattleNpcId);
                ++anchorCount;
            }
            else if (action.kind == MapLuaRuntimeActionKind::DirectorStartContentGroup)
            {
                CHECK(sourceCount == stageCount);
                CHECK(anchorCount == placement->markers.size());
            }
        }
        CHECK(sourceCount == stageCount);
        CHECK(anchorCount == placement->markers.size());
    }
    SECTION("a skipped stage and wrong attempt/source cannot credit")
    {
        static_cast<void>(click(1));
        CHECK(session->character->regionalGuildleves.front().aimCurrent[0] == 0);
        ++session->contentAreas.front().guildleveAttemptCount;
        static_cast<void>(click(0));
        CHECK(session->character->regionalGuildleves.front().aimCurrent[0] == 0);
        --session->contentAreas.front().guildleveAttemptCount;
        session->contentAreas.front().spawnedActors.front().actorClassId = 1000002;
        static_cast<void>(click(0));
        CHECK(session->character->regionalGuildleves.front().aimCurrent[0] == 0);
        CHECK(dbInterface.db.callsMatching(kInsertGuildleveEvidenceSql).empty());
    }
    SECTION("duplicate source produces one stage and terminal failure holds its area")
    {
        static_cast<void>(click(0));
        static_cast<void>(click(0));
        CHECK(session->character->regionalGuildleves.front().aimCurrent[0] == (tutorial ? 0 : 1));
        const auto first = savedProgress();
        REQUIRE(first.save.Succeeded());
        CHECK(first.stageCount == 1);
        CHECK(session->character->regionalGuildleves.front().state == State::Active);
        for (std::uint16_t stage = 1; stage + 1 < stageCount; ++stage)
        {
            static_cast<void>(click(stage));
        }
        dbInterface.db.onFailureOnce(std::string(kSaveCharacterRegionalGuildleveSql), 1);
        const auto failed = click(stageCount - 1);
        CHECK(CountGuildleveProperty(failed.clientSends, bahamut::protocol::map::kGuildleveSignalProperty) == 0);
        REQUIRE(session->directors.front().guildleve->pendingTerminalJournal);
        CHECK(session->character->regionalGuildleves.front().state == State::Active);
        CHECK_FALSE(session->contentAreas.front().isFinished);
        const auto timestamp = session->directors.front().guildleve->pendingTerminalJournal->completionTime;
        CHECK_FALSE(session->guildleveTerminalSaving);
        bool observedCommit = false;
        dbInterface.db.onNextCommit([&]
                                    {
                                        observedCommit = true;
                                        checkTerminalSaveReentry();
                                    });
        runtime.TickEventCoroutines(session->directors.front().guildleve->terminalRetryAtMillis);
        CHECK(observedCommit);
        CHECK_FALSE(session->guildleveTerminalSaving);
        const auto recovered = runtime.ProcessDrainPendingSends(id);
        CHECK(CountGuildleveProperty(recovered.clientSends, bahamut::protocol::map::kGuildleveSignalProperty) == 1);
        CHECK(session->character->regionalGuildleves.front().state == State::Completed);
        CHECK(session->character->regionalGuildleves.front().completionTime == timestamp);
        if (collection)
        {
            std::vector<GuildleveInteractionItemReceipt> outputs;
            REQUIRE(ReadGuildleveInteractionItemsInCurrentTransaction(id, guildleveId, quote.attemptCount, outputs).Succeeded());
            REQUIRE(outputs.size() == stageCount);
            CHECK(std::all_of(outputs.begin(), outputs.end(), [&](const auto& output)
                              {
                                  return output.itemId == entry.item1 && output.quantity == 1 && output.itemInstanceId != 0 && !output.consumed;
                              }));
        }
        CHECK(dbInterface.db.callsMatching(kInsertGuildleveEvidenceSql).size() == stageCount);
        auto end                        = bahamut::ipc::SessionEnd{ id };
        end.worldRegistrationGeneration = session->worldRegistrationGeneration;
        REQUIRE(runtime.ProcessSessionEnd(end).Succeeded());
        CHECK(runtime.Sessions().GetSession(id) == nullptr);
        REQUIRE(runtime.ProcessSessionBegin({ id, true }).Succeeded());
        CHECK_FALSE(runtime.Sessions().GetSession(id)->guildleveTerminalSaving);
    }
    SECTION("unknown final stage save resolves before the timeout decision")
    {
        for (std::uint16_t stage = 0; stage + 1 < stageCount; ++stage)
        {
            static_cast<void>(click(stage));
        }
        dbInterface.db.onNextCommit([]
                                    {
                                    },
                                    true);
        const auto uncertain = click(stageCount - 1);
        CHECK(CountGuildleveProperty(uncertain.clientSends, bahamut::protocol::map::kGuildleveSignalProperty) == 0);
        CHECK(session->character->regionalGuildleves.front().aimCurrent[0] == (tutorial ? 0 : stageCount - 1));
        runtime.TickContentUpdate(0);
        CHECK(session->character->regionalGuildleves.front().state == State::Completed);
        CHECK(dbInterface.db.callsMatching(kInsertGuildleveEvidenceSql).size() == stageCount);
    }
    SECTION("registration replacement after save suppresses stale projection")
    {
        dbInterface.db.onNextCommit([&]
                                    {
                                        ++session->contentAreas.front().registrationGeneration;
                                    });
        const auto stale = click(0);
        CHECK(session->character->regionalGuildleves.front().aimCurrent[0] == 0);
        CHECK(CountGuildleveProperty(stale.clientSends, bahamut::protocol::map::kGuildleveAimNumNowProperties[0]) == 0);
        const auto saved = savedProgress();
        REQUIRE(saved.save.Succeeded());
        CHECK(saved.stageCount == 1);
    }
    SECTION("timeout write failure holds the result and retries Failed")
    {
        quote.startTime -= deadlineSeconds;
        const auto updated = bahamut::db::PreparedStmt(
            "UPDATE chara_quest_guildleve_regional SET start_time=? WHERE character_id=? AND guildleve_id=?", quote.startTime, id, quote.guildleveId);
        REQUIRE(updated);
        session->character->regionalGuildleves.front()  = quote;
        session->directors.front().guildleve->startTime = quote.startTime;
        dbInterface.db.onFailureOnce(std::string(kSaveCharacterRegionalGuildleveSql), 1);
        runtime.TickContentUpdate(0);
        REQUIRE(session->directors.front().guildleve->pendingTerminalJournal);
        CHECK(session->directors.front().guildleve->pendingTerminalJournal->state == State::Failed);
        CHECK(session->character->regionalGuildleves.front().state == State::Active);
        CHECK_FALSE(session->contentAreas.front().isFinished);
        CHECK_FALSE(session->guildleveTerminalSaving);
        unsigned int observedCommits = 0;
        dbInterface.db.onNextCommit([&]
                                    {
                                        ++observedCommits;
                                        checkTerminalSaveReentry();
                                        dbInterface.db.onNextCommit([&]
                                                                    {
                                                                        ++observedCommits;
                                                                        checkTerminalSaveReentry();
                                                                    });
                                    });
        runtime.TickEventCoroutines(session->directors.front().guildleve->terminalRetryAtMillis);
        CHECK(observedCommits == 2);
        CHECK_FALSE(session->guildleveTerminalSaving);
        CHECK(session->character->regionalGuildleves.front().state == State::Failed);
        CHECK_FALSE(session->directors.front().guildleve->pendingTerminalJournal);
    }
}

TEST_CASE("Guildleve zone-in sync resends a started run to a fresh Director", "[map][guildleve][map-runtime-director]")
{
    using bahamut::map::MapDirectorState;
    MapDirectorState director;
    director.actorId = bahamut::map::MakeDirectorActorId(23001, 0);
    director.guildleve.emplace();
    auto& run      = *director.guildleve;
    run.startTime  = 4242;
    run.signal     = 1;
    run.aimNum     = { 3, 0, 0, 0 };
    run.aimNumNow  = { 2, 0, 0, 0 };
    run.markers[1] = { 1.5, 2.25, -3.5, 0.0 };
    SECTION("Created runs have nothing to resend")
    {
        std::vector<bahamut::protocol::SubPacket> packets;
        REQUIRE(bahamut::map::runtime_detail::AppendGuildleveDirectorSync(director, packets));
        CHECK(packets.empty());
    }
    SECTION("Started runs resend aims, markers, signal and start time")
    {
        run.phase = MapDirectorState::Guildleve::Phase::Started;
        std::vector<bahamut::protocol::SubPacket> packets;
        REQUIRE(bahamut::map::runtime_detail::AppendGuildleveDirectorSync(director, packets));
        REQUIRE(packets.size() == 4);
        for (const auto& packet : packets)
        {
            CHECK(HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorProperty));
            CHECK(packet.header.sourceId == director.actorId);
        }
        const auto& clock = packets[2];
        CHECK(IsWorkPacket(clock, bahamut::protocol::map::kGuildleveStartTimeProperty, bahamut::protocol::map::kGuildleveStartTarget));
        CHECK(ReadUInt32At(clock.payload, 6) == 4242);
        const auto& signal = packets[3];
        CHECK(IsWorkPacket(signal, bahamut::protocol::map::kGuildleveSignalProperty, bahamut::protocol::map::kGuildleveSignalTarget));
        CHECK(ReadUInt8At(signal.payload, 6) == 1);
    }
    SECTION("Finished runs are not resent")
    {
        run.phase = MapDirectorState::Guildleve::Phase::Completed;
        std::vector<bahamut::protocol::SubPacket> packets;
        REQUIRE(bahamut::map::runtime_detail::AppendGuildleveDirectorSync(director, packets));
        CHECK(packets.empty());
    }
}

TEST_CASE("Login zone-in resends the started Guildleve director state", "[map][guildleve][map-runtime-director]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.regionalGuildleves.push_back({ 0, 120, false, false });
    character.regionalGuildleves.back().aimTargets[2] = 7;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(
        std::move(character));
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnBeginLogin;

    const std::uint32_t directorActorId =
        bahamut::map::MakeDirectorActorId(23001, 0);

    bahamut::map::MapLuaRuntimeAction create;
    create.kind =
        bahamut::map::MapLuaRuntimeActionKind::ZoneCreateGuildleveDirector;
    create.actorId             = directorActorId;
    create.memberActorId       = 0x100;
    create.guildleveId         = 120;
    create.guildleveDifficulty = 3;
    create.directorPath        = "Guildleve/PrivateGLBattleOrbNormal";

    bahamut::map::MapLuaGuildleveDefinition definition;
    definition.catalog.guildleveId = create.guildleveId;
    definition.catalog.aim3        = 7;
    definition.directorPath        = create.directorPath;
    luaRuntime.guildleveDefinitions.emplace(create.guildleveId, std::move(definition));

    bahamut::map::MapLuaRuntimeAction add;
    add.kind    = bahamut::map::MapLuaRuntimeActionKind::AddDirector;
    add.actorId = directorActorId;

    bahamut::map::MapLuaRuntimeAction startDirector;
    startDirector.kind =
        bahamut::map::MapLuaRuntimeActionKind::DirectorStartDirector;
    startDirector.actorId                = directorActorId;
    startDirector.directorSpawnImmediate = true;

    bahamut::map::MapLuaRuntimeAction startGuildleve;
    startGuildleve.kind =
        bahamut::map::MapLuaRuntimeActionKind::DirectorStartGuildleve;
    startGuildleve.actorId = directorActorId;

    bahamut::map::MapLuaRuntimeAction aim;
    aim.kind =
        bahamut::map::MapLuaRuntimeActionKind::DirectorUpdateGuildleveAim;
    aim.actorId           = directorActorId;
    aim.guildleveIndex    = 2;
    aim.guildleveAimValue = 7;

    luaRuntime.runtimeActions = { create, add, startDirector, startGuildleve, aim };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    const std::optional<bahamut::protocol::SubPacket> login =
        BuildLanguageCodePacket(0x100, 1);
    const std::optional<std::vector<std::uint8_t>> bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "guildleve zone-in setup stream should build");

    const bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    BAHAMUT_REQUIRE(result.Succeeded(), "guildleve zone-in should process");

    const auto clockSyncs = std::count_if(
        result.zoneInClientSends.begin(),
        result.zoneInClientSends.end(),
        [&](const bahamut::protocol::SubPacket& packet)
        {
            return packet.header.sourceId == directorActorId &&
                   IsWorkPacket(packet, bahamut::protocol::map::kGuildleveStartTimeProperty, bahamut::protocol::map::kGuildleveStartTarget) &&
                   ReadUInt32At(packet.payload, 6) > 0;
        });
    const auto signalSyncs = std::count_if(
        result.zoneInClientSends.begin(),
        result.zoneInClientSends.end(),
        [&](const bahamut::protocol::SubPacket& packet)
        {
            return packet.header.sourceId == directorActorId &&
                   IsWorkPacket(packet, bahamut::protocol::map::kGuildleveSignalProperty, bahamut::protocol::map::kGuildleveSignalTarget);
        });
    BAHAMUT_REQUIRE((clockSyncs == 1 && signalSyncs == 1), "zone-in should resend the started run's signal and start time to the fresh Director");
}
