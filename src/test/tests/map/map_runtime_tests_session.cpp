#include "actor/player_init.h"
#include "data/enums/command.h"
#include "harness/starter_actions.h"

#include "harness/require.h"
#include "harness/scoped_ipc_fixture.h"
#include "harness/test_game_messages.h"
#include "map/map_runtime_movement.h"
#include "map_runtime_tests_common.h"
#include "parameter_data.h"
#include "session_lifecycle.h"
#include "utils/charutils.h"

// Define protocol enums before Lua dependencies expose Windows message macros.
#include "map_lua_runtime_tests_common.h"

#include <bit>
#include <catch2/catch_test_macros.hpp>

#include "ipc_client.h"
#include "world/client_session.h"
#include "world/world_peer.h"

#ifdef _WIN32
// Lua dependencies expose legacy Windows macros that collide with fixture names.
#undef SendMessage
#undef near
#undef far
#endif

// The helpers defined in this file are used by this domain only, so they
// carry internal linkage; anything a second domain needs lives in
// map_runtime_tests_common.h instead of being copied here.

using bahamut::db::testing::Cell;

static constexpr std::string_view kExpectedNormalStatusDeleteSql =
    "DELETE FROM chara_status_effects WHERE character_id = ? AND status_id NOT IN "
    "(300005,300007,300008,300009,300010,300011,300014,300015)";

TEST_CASE("Map confirms logout only after successful saves", "[map][session][ipc][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase database(MakeCharacter());
    auto                                                      zones = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zones);
    constexpr std::uint64_t                                   generation = 77;
    const auto                                                begin      = runtime.ProcessSessionBegin({ 0x100, true, 0, generation });
    REQUIRE(begin.error == bahamut::map::MapRuntimeError::None);
    auto* session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    REQUIRE(session->character.has_value());
    session->character->position.x = 123.000F;

    bool saveSucceeds = true;
    SECTION("successful save confirms its world generation")
    {
    }
    SECTION("position save failure reports failure")
    {
        database.db.onFailure(std::string(bahamut::map::kSavePlayerPositionSql), 1);
        saveSucceeds = false;
    }
    SECTION("status save failure reports failure")
    {
        database.db.onFailure(std::string(kExpectedNormalStatusDeleteSql), 1);
        saveSucceeds = false;
    }
    bahamut::tests::harness::ScopedMapEndpoint channelFixture{ runtime };
    auto&                                      outgoing = channelFixture;
    channelFixture.AttachExisting();
    channelFixture.Deliver(bahamut::ipc::SessionEnd{ 0x100, {}, generation });
    std::optional<bahamut::ipc::SessionEndConfirm> confirmation;
    std::vector<std::uint8_t>                      bytes;
    while (outgoing.TryTakePublished(bytes))
    {
        if (const auto parsed = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::SessionEndConfirm>(bytes); parsed.has_value())
        {
            confirmation = parsed;
        }
    }
    REQUIRE(confirmation.has_value());
    CHECK((confirmation->errorCode == 0) == saveSucceeds);
    CHECK_FALSE(runtime.Sessions().Contains(0x100));
    if (saveSucceeds)
    {
        CHECK(confirmation->worldRegistrationGeneration == generation);
        CHECK(confirmation->errorCode == 0);
        CHECK(confirmation->destinationZone == 0);
        const auto saved = bahamut::map::LoadCharacterCore(0x100);
        REQUIRE(saved.Succeeded());
        REQUIRE(saved.character.has_value());
        CHECK(saved.character->position.x == 123.000F);
    }
}

TEST_CASE("Map end retries release replacement only after writer session end", "[map][world][session][ipc][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase database(MakeCharacter());
    auto                                                      zones = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zones);
    const bahamut::ZoneEndpoint                               endpoint{ "127.0.0.1", 1989 };
    const std::vector<bahamut::ServerZoneRecord>              records{ { MakeCharacter().EffectiveZoneId(), endpoint } };
    const auto                                                built = bahamut::world::BuildRouteTable(records);
    REQUIRE(built.table.has_value());
    const auto&                                routes = *built.table;
    bahamut::world::WorldClientSessionRegistry registry;
    std::vector<std::uint8_t>                  sessionFramePayload(0x20, 0);
    const std::string                          digits = "000000000256";
    std::copy(digits.begin(), digits.end(), sessionFramePayload.begin() + 4);
    const auto sessionFrame = bahamut::protocol::MakeDirectSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::SessionId), 0, sessionFramePayload);
    REQUIRE(sessionFrame.has_value());
    const auto original = registry.ApplySessionId(*sessionFrame, bahamut::protocol::ConnectionType::Zone, records[0].id, routes);
    REQUIRE(original.backendSend.has_value());
    const auto  begin        = std::get<bahamut::ipc::SessionBegin>(original.backendSend->message);
    bool        failedBegin  = false;
    bool        failedSave   = false;
    bool        heldSave     = false;
    bool        heldSnapshot = false;
    std::string failedSaveSql;
    bool        peerLoss     = false;
    bool        declaredDead = false;
    SECTION("failed position save releases on the absent-session retry")
    {
        failedSave    = true;
        failedSaveSql = bahamut::map::kSavePlayerPositionSql;
    }
    SECTION("failed status save releases on the absent-session retry")
    {
        failedSave    = true;
        failedSaveSql = kExpectedNormalStatusDeleteSql;
    }
    SECTION("held runtime transaction retries without admitting a second writer")
    {
        heldSave = true;
    }
    SECTION("held tonic snapshot retries without admitting a second writer")
    {
        heldSave     = true;
        heldSnapshot = true;
    }
    SECTION("failed SessionBegin confirms that no map session was held")
    {
        failedBegin = true;
        database.db.onFailureOnce(std::string(bahamut::map::kGetCharacterCoreSql), 1);
    }
    SECTION("map peer-loss teardown releases on a later probe")
    {
        peerLoss = true;
    }
    SECTION("world map-loss reservation waits for the map response")
    {
        declaredDead = true;
    }
    const auto admitted = runtime.ProcessSessionBegin(begin);
    REQUIRE((admitted.error != bahamut::map::MapRuntimeError::None) == failedBegin);
    if (failedSave)
    {
        database.db.onFailureOnce(failedSaveSql, 1);
    }
    if (!failedBegin)
    {
        auto* session = runtime.Sessions().GetSession(begin.sessionId);
        REQUIRE(session != nullptr);
        REQUIRE(session->character.has_value());
        session->character->position.x     = 123.000F;
        session->bazaarPurchaseSaving      = heldSave && !heldSnapshot;
        session->tonicMedicineRaisePending = heldSnapshot;
    }
    if (peerLoss)
    {
        runtime.EndAllSessionsForPeerLoss();
        REQUIRE_FALSE(runtime.Sessions().Contains(begin.sessionId));
    }
    if (declaredDead)
    {
        std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              peers;
        std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pending;
        const auto                                                                     lost = bahamut::world::HandleDeadMapSessionDisconnect(begin.sessionId, endpoint, registry, peers, pending);
        REQUIRE_FALSE(lost.backendSend.has_value());
        REQUIRE(runtime.Sessions().Contains(begin.sessionId));
    }
    const auto waiting = registry.ApplySessionId(*sessionFrame, bahamut::protocol::ConnectionType::Zone, records[0].id, routes);
    REQUIRE(waiting.action == bahamut::world::WorldClientSessionAction::WaitingForSave);
    const bahamut::world::WorldPeerChannel identity{ waiting.channel, waiting.sessionId, waiting.admissionCredential, waiting.connectionGeneration };
    auto                                   retryAt = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    auto                                   probe   = registry.ResumeWaitingAdmission(identity, routes, retryAt);
    REQUIRE(probe.backendSend.has_value());
    CHECK(registry.GetZoneSession(begin.sessionId) == nullptr);
    bahamut::tests::harness::ScopedMapEndpoint channelFixture{ runtime };
    auto&                                      outgoing = channelFixture;
    channelFixture.AttachExisting();
    const auto answer = [&]()
    {
        channelFixture.Deliver(bahamut::ipc::SessionEnd{ std::get<bahamut::ipc::SessionEnd>(probe.backendSend->message) });
        std::optional<bahamut::ipc::SessionEndConfirm> confirmation;
        std::vector<std::uint8_t>                      bytes;
        while (outgoing.TryTakePublished(bytes))
        {
            if (const auto parsed = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::SessionEndConfirm>(bytes); parsed.has_value())
            {
                REQUIRE_FALSE(confirmation.has_value());
                confirmation = parsed;
            }
        }
        REQUIRE(confirmation.has_value());
        CHECK(confirmation->worldRegistrationGeneration == begin.worldRegistrationGeneration);
        return *confirmation;
    };
    auto confirmation = answer();
    if (failedSave || heldSave)
    {
        REQUIRE(confirmation.errorCode != 0);
        REQUIRE(registry.ApplyBackendSessionEndConfirm(confirmation, routes).Succeeded());
        CHECK(registry.GetRetiringMapOwner(begin.sessionId) != nullptr);
        CHECK(registry.GetZoneSession(begin.sessionId) == nullptr);
        const auto stillWaiting = registry.ResumeWaitingAdmission(identity, routes, retryAt);
        CHECK(stillWaiting.action == bahamut::world::WorldClientSessionAction::WaitingForSave);
        CHECK_FALSE(stillWaiting.backendSend.has_value());
        CHECK(runtime.Sessions().Contains(begin.sessionId) == heldSave);
        if (heldSave)
        {
            runtime.Sessions().GetSession(begin.sessionId)->bazaarPurchaseSaving      = false;
            runtime.Sessions().GetSession(begin.sessionId)->tonicMedicineRaisePending = false;
        }
        retryAt += std::chrono::seconds(1);
        probe = registry.ResumeWaitingAdmission(identity, routes, retryAt);
        REQUIRE(probe.backendSend.has_value());
        confirmation = answer();
    }
    REQUIRE(confirmation.errorCode == 0);
    CHECK_FALSE(runtime.Sessions().Contains(begin.sessionId));
    CHECK(registry.GetRetiringMapOwner(begin.sessionId) != nullptr);
    const auto positionWrites = database.db.callsMatching(bahamut::map::kSavePlayerPositionSql).size();
    REQUIRE(runtime.Movement().FlushDirtyPositions().Succeeded());
    CHECK(database.db.callsMatching(bahamut::map::kSavePlayerPositionSql).size() == positionWrites);
    if (failedSave)
    {
        const auto saved = bahamut::map::LoadCharacterCore(begin.sessionId);
        REQUIRE(saved.Succeeded());
        REQUIRE(saved.character.has_value());
        // The retry persists the retained placement before it confirms.
        CHECK(saved.character->position.x == 123.000F);
    }
    REQUIRE(registry.ApplyBackendSessionEndConfirm(confirmation, routes).Succeeded());
    CHECK(registry.GetRetiringMapOwner(begin.sessionId) == nullptr);
    const auto resumed = registry.ResumeWaitingAdmission(identity, routes, retryAt);
    REQUIRE(resumed.action == bahamut::world::WorldClientSessionAction::SessionStarted);
    REQUIRE(resumed.backendSend.has_value());
    const auto replacement = std::get<bahamut::ipc::SessionBegin>(resumed.backendSend->message);
    CHECK(replacement.worldRegistrationGeneration != begin.worldRegistrationGeneration);
    REQUIRE(runtime.ProcessSessionBegin(replacement).error == bahamut::map::MapRuntimeError::None);
    CHECK(runtime.Sessions().GetSession(begin.sessionId)->worldRegistrationGeneration == replacement.worldRegistrationGeneration);
}

TEST_CASE("Map cannot confirm a stale end while another generation is held", "[map][session][ipc][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase database(MakeCharacter());
    auto                                                      zones = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zones);
    REQUIRE(runtime.ProcessSessionBegin({ 0x100, true, 0, 78 }).error == bahamut::map::MapRuntimeError::None);
    bahamut::tests::harness::ScopedMapEndpoint channelFixture{ runtime };
    auto&                                      outgoing = channelFixture;
    channelFixture.AttachExisting();
    channelFixture.Deliver(bahamut::ipc::SessionEnd{ 0x100, {}, 77 });
    std::vector<std::uint8_t> bytes;
    while (outgoing.TryTakePublished(bytes))
    {
        const auto confirmation = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::SessionEndConfirm>(bytes);
        if (confirmation.has_value())
        {
            CHECK(confirmation->errorCode != 0);
        }
    }
    REQUIRE(runtime.Sessions().Contains(0x100));
    CHECK(runtime.Sessions().GetSession(0x100)->worldRegistrationGeneration == 78);
    channelFixture.Deliver(bahamut::ipc::SessionEnd{ 0x100, {}, 78 });
    bool confirmed = false;
    while (outgoing.TryTakePublished(bytes))
    {
        if (const auto confirmation = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::SessionEndConfirm>(bytes); confirmation.has_value())
        {
            CHECK(confirmation->worldRegistrationGeneration == 78);
            CHECK(confirmation->errorCode == 0);
            confirmed = true;
        }
    }
    CHECK(confirmed);
    CHECK_FALSE(runtime.Sessions().Contains(0x100));
}

static std::optional<bahamut::protocol::SubPacket> BuildPlayerChatPacket(
    std::uint32_t    sessionId,
    std::uint32_t    messageType,
    std::string_view message)
{
    bahamut::protocol::ByteWriter payload(
        bahamut::protocol::map::kChatMessagePrefixSize +
        bahamut::protocol::map::kChatMessageTextSize);
    if (!payload.WriteUInt64(0xAABBCCDDEEFF0011ULL) ||
        !payload.WriteFloat32(9999.0F) || !payload.WriteFloat32(9999.0F) ||
        !payload.WriteFloat32(9999.0F) || !payload.WriteFloat32(3.0F) ||
        !payload.WriteUInt32(messageType) || !WriteString(payload, message) ||
        !payload.WriteUInt8(0))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Chat),
        sessionId,
        payload.Bytes());
}

struct SavedPlayTimeCall
{
    std::uint32_t characterId = 0;
    std::uint32_t playTime    = 0;
};

static std::vector<SavedPlayTimeCall> SavedPlayTimeCalls(
    const bahamut::tests::harness::CharacterInterfaceDatabase& dbInterface)
{
    std::vector<SavedPlayTimeCall> calls;
    for (const auto& call : dbInterface.callsMatching(bahamut::map::kSavePlayerPlayTimeSql))
    {
        SavedPlayTimeCall entry;
        entry.playTime    = ParamAs<std::uint32_t>(call.params.at(0));
        entry.characterId = ParamAs<std::uint32_t>(call.params.at(1));
        calls.push_back(entry);
    }
    return calls;
}

struct SavedStatusEffectBatch
{
    std::uint32_t                                    characterId = 0;
    std::vector<bahamut::map::CharacterStatusEffect> effects;
};

static std::vector<SavedStatusEffectBatch> SavedStatusEffectBatches(
    const bahamut::tests::harness::CharacterInterfaceDatabase& dbInterface)
{
    std::vector<SavedStatusEffectBatch> batches;
    for (const auto& call : dbInterface.calls())
    {
        if (call.query == std::string(kExpectedNormalStatusDeleteSql))
        {
            SavedStatusEffectBatch batch;
            batch.characterId = ParamAs<std::uint32_t>(call.params.at(0));
            batches.push_back(std::move(batch));
        }
        else if (call.query == std::string(bahamut::map::kSavePlayerStatusEffectSql) && !batches.empty())
        {
            bahamut::map::CharacterStatusEffect effect;
            effect.statusId  = ParamAs<std::uint32_t>(call.params.at(1));
            effect.magnitude = ParamAs<std::uint64_t>(call.params.at(2));
            effect.duration  = ParamAs<std::uint32_t>(call.params.at(3));
            effect.tick      = ParamAs<std::uint32_t>(call.params.at(4));
            effect.tier      = ParamAs<std::uint8_t>(call.params.at(5));
            effect.extra     = ParamAs<std::uint64_t>(call.params.at(6));
            batches.back().effects.push_back(effect);
        }
    }
    return batches;
}

static const std::vector<std::string> kRetainerColumns = {
    "id", "name", "actor_class_id", "class_path", "display_name_id", "property_flags", "event_conditions", "push_command", "push_command_sub", "push_command_priority", "base", "size", "hair_style", "hair_highlight_color", "hair_variation", "face_type", "characteristics", "characteristics_color", "face_eyebrows", "face_iris_size", "face_eye_shape", "face_nose", "face_features", "face_mouth", "ears", "hair_color", "skin_color", "eye_color", "voice", "main_hand", "off_hand", "sp_main_hand", "sp_off_hand", "throwing", "pack", "pouch", "head", "body", "legs", "hands", "feet", "waist", "neck", "left_ear", "right_ear", "left_index", "right_index", "left_finger", "right_finger"
};

static Row MakeRetainerRow(bool nullClassPath = false)
{
    Row row;
    row.push_back(static_cast<std::int64_t>(700));
    row.push_back(std::string("Bellkeep"));
    row.push_back(static_cast<std::int64_t>(3001101));
    row.push_back(nullClassPath ? Cell{} : Cell(std::string("/Chara/Npc/Retainer/OrdinaryRetainer")));
    row.push_back(static_cast<std::int64_t>(1900066));
    row.push_back(static_cast<std::int64_t>(19));
    row.push_back(std::string("{}"));
    row.push_back(static_cast<std::int64_t>(0));
    row.push_back(static_cast<std::int64_t>(0));
    row.push_back(static_cast<std::int64_t>(0));

    const std::int64_t appearanceValues[39] = {
        1, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xBEEF, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
    };
    for (std::int64_t value : appearanceValues)
    {
        row.push_back(value);
    }

    return row;
}

static void RegisterRetainerFixture(bahamut::tests::harness::CharacterInterfaceDatabase& db)
{
    db.onSelect(std::string(bahamut::map::kGetPlayerRetainerSql), kRetainerColumns, { MakeRetainerRow() });
}

static void RegisterMissingRetainerFixture(bahamut::tests::harness::CharacterInterfaceDatabase& db)
{
    db.onSelect(std::string(bahamut::map::kGetPlayerRetainerSql), kRetainerColumns, {});
}

static void RegisterInvalidRetainerFixture(bahamut::tests::harness::CharacterInterfaceDatabase& db)
{
    db.onSelect(std::string(bahamut::map::kGetPlayerRetainerSql), kRetainerColumns, { MakeRetainerRow(true) });
}

static bahamut::map::ScriptActorLookupEntry MakeRetainerBellActor(
    bahamut::map::CharacterPosition position,
    std::uint32_t                   zoneId = 23001)
{
    bahamut::map::ScriptActorLookupEntry entry;
    entry.actorNumber    = 33;
    entry.actorId        = bahamut::map::MakeNpcActorId(zoneId, entry.actorNumber);
    entry.spawn.zoneId   = zoneId;
    entry.spawn.uniqueId = "RetainerBell";
    entry.spawn.position = position;
    return entry;
}

static bahamut::map::ScriptActorSpawn MakeRetainerBellSpawn(
    bahamut::map::CharacterPosition position,
    std::uint32_t                   zoneId = 23001)
{
    bahamut::map::ScriptActorSpawn spawn;
    spawn.spawnId      = 33;
    spawn.actorClassId = 1200027;
    spawn.uniqueId     = "RetainerBell";
    spawn.zoneId       = zoneId;
    spawn.position     = position;
    spawn.classPath    = "/Chara/Npc/Object/RetainerFurniture";
    spawn.className    = "RetainerFurniture";
    return spawn;
}

TEST_CASE("Transfer runtime plans and applies zone in", "[map][map-runtime-session]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.destinationZoneId           = 24002;
    character.destinationSpawnType        = 3;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry({ 24002 });
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);

    bahamut::map::MapRuntimeResult result =
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, false });
    const bahamut::map::MapSession* session         = runtime.Sessions().GetSession(0x100);
    const std::size_t               zoneInSendCount = result.zoneInClientSends.size();

    BAHAMUT_REQUIRE(result.Succeeded(), "transfer runtime stream should process");
    BAHAMUT_REQUIRE(result.events.size() == 1, "transfer runtime should keep packet event");
    BAHAMUT_REQUIRE(result.zoneInPlans.size() == 1, "transfer runtime should produce one zone-in plan");
    BAHAMUT_REQUIRE(result.zoneInPlans[0].kind == bahamut::map::ZoneInKind::Transfer, "transfer runtime should plan transfer zone-in");
    BAHAMUT_REQUIRE(result.zoneInPlans[0].zoneId == 24002, "transfer runtime should plan destination zone");
    BAHAMUT_REQUIRE(result.zoneInPlans[0].spawnType == 3, "transfer runtime should preserve destination spawn type");
    BAHAMUT_REQUIRE(result.zoneInDispatchIntents.size() == 27, "transfer runtime should emit cleanup, keep-list mass delete, plus zone-in dispatch intents");
    BAHAMUT_REQUIRE(result.zoneInDispatchIntents[0].kind == bahamut::map::ZoneInDispatchIntentKind::Unknown0xE2Packet, "transfer runtime should start dispatch with _0xE2 cleanup, no upfront wipe");
    BAHAMUT_REQUIRE(result.zoneInDispatchIntents[0].argument == 0x2, "transfer runtime should preserve _0xE2 cleanup value");
    BAHAMUT_REQUIRE(result.zoneInClientSends.size() == 86, "transfer runtime should materialize cleanup, zone-in, player-spawn, item package, equipment, inventory, player-init, static actor, and keep-list mass delete packets");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[0], bahamut::protocol::MapServerOpcode::Unknown0xE2), "transfer runtime client sends should start with _0xE2, no upfront wipe");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[6], bahamut::protocol::MapServerOpcode::AddActor), "transfer runtime should splice player spawn after transfer SetMap");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[28], bahamut::protocol::MapServerOpcode::ActorInstantiate), "transfer runtime should send ActorInstantiate before inventory");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[29], bahamut::protocol::MapServerOpcode::InventoryBeginChange), "transfer runtime should send inventory begin after player spawn");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[30], bahamut::protocol::MapServerOpcode::InventorySetBegin), "transfer runtime should send first item package after inventory begin");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[42], bahamut::protocol::MapServerOpcode::InventorySetBegin), "transfer runtime should send equipment update after item packages");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[44], bahamut::protocol::MapServerOpcode::InventoryEndChange), "transfer runtime should send inventory end after item package slots");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[zoneInSendCount - 3], bahamut::protocol::MapServerOpcode::MassDeleteActorStart), "transfer runtime should close the arrival burst with MassDeleteActorStart");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[zoneInSendCount - 2], bahamut::protocol::MapServerOpcode::MassDeleteActorX11), "transfer runtime keep-list mass delete should carry the exempt chunk");
    BAHAMUT_REQUIRE(HasOpcode(result.zoneInClientSends[zoneInSendCount - 1], bahamut::protocol::MapServerOpcode::DeleteAllActors), "transfer runtime should mass delete the keep list with the DeleteAllActors wire shape");
    BAHAMUT_REQUIRE(result.zoneInRuntimeActions.size() == 7, "transfer runtime should apply modeled instance, save, Lua, and keep-list mass delete tail actions");
    BAHAMUT_REQUIRE(result.zoneInRuntimeActions.back().kind == bahamut::map::ZoneInDispatchRuntimeActionKind::TransferKeepListMassDelete, "transfer runtime should end with the keep-list mass delete action");
    BAHAMUT_REQUIRE(result.zoneInRuntimeActions[1].kind == bahamut::map::ZoneInDispatchRuntimeActionKind::SavePlayerPosition, "transfer runtime should save player position after zone packets");
    BAHAMUT_REQUIRE(result.zoneInRuntimeActions[3].kind == bahamut::map::ZoneInDispatchRuntimeActionKind::SendInstanceUpdate, "transfer runtime should include forced post-clear instance update");
    BAHAMUT_REQUIRE(result.zoneInRuntimeActions[3].force, "transfer runtime should force post-clear instance update");
    BAHAMUT_REQUIRE(result.deferredZoneInDispatchIntents.empty(), "transfer runtime should fully materialize player packet tails");
    BAHAMUT_REQUIRE(session != nullptr, "transfer runtime should keep session");
    BAHAMUT_REQUIRE((session != nullptr && !session->needsZoneIn), "transfer runtime should clear pending zone-in");
    BAHAMUT_REQUIRE((session != nullptr && session->zoneId == 24002), "transfer runtime should update session zone");
    BAHAMUT_REQUIRE((session != nullptr && session->instanceClearCount == 1), "transfer runtime should apply ClearInstance once");
    BAHAMUT_REQUIRE((session != nullptr && session->instanceUpdateCount == 2), "transfer runtime should apply both instance updates");
    BAHAMUT_REQUIRE((session != nullptr && session->lastInstanceUpdateForced), "transfer runtime should record forced post-clear instance update");
    BAHAMUT_REQUIRE((session != nullptr && session->updatesUnlockCount == 1), "transfer runtime should apply update unlock once");
    BAHAMUT_REQUIRE((session != nullptr && session->zoneInLuaCallCount == 1), "transfer runtime should queue onZoneIn once");
    BAHAMUT_REQUIRE((session != nullptr && session->lastZoneInLuaZoneId == 24002), "transfer runtime should preserve onZoneIn destination zone");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "transfer runtime should keep loaded character");
    BAHAMUT_REQUIRE((session != nullptr && session->character->currentZoneId == 24002), "transfer runtime should promote destination to current zone");
    BAHAMUT_REQUIRE((session != nullptr && session->character->destinationZoneId == 0), "transfer runtime should clear destination zone");
    BAHAMUT_REQUIRE((session != nullptr && session->character->destinationSpawnType == 0), "transfer runtime should clear destination spawn type");
    BAHAMUT_REQUIRE(SavedPositionCalls(characterInterface.db).size() == 1, "transfer runtime should save player position once");
    BAHAMUT_REQUIRE(SavedPositionCalls(characterInterface.db)[0].currentZoneId == 24002, "transfer runtime save should persist promoted current zone");
    BAHAMUT_REQUIRE(SavedPositionCalls(characterInterface.db)[0].destinationZoneId == 0, "transfer runtime save should persist cleared destination zone");
    BAHAMUT_REQUIRE(SavedPositionCalls(characterInterface.db)[0].destinationSpawnType == 0, "transfer runtime save should persist cleared destination spawn type");
    BAHAMUT_REQUIRE(runtime.Players().PlayerCount() == 1, "transfer runtime should add player to live registry");
    BAHAMUT_REQUIRE(runtime.Players().ZonePlayerCount(24002) == 1, "transfer runtime should index player by destination zone");
}

TEST_CASE("Transfer keep list mass delete trails the spawned NPCs and spares them", "[map][map-runtime-session]")
{
    std::vector<bahamut::map::ScriptActorSpawnDefinition> templates =
        bahamut::test::ProductionActorSpawnDefinitions(166);
    BAHAMUT_REQUIRE(!templates.empty(), "keep-list mass delete test spawn templates should exist");

    bahamut::map::CharacterCore character = MakeCharacter();
    character.destinationZoneId           = 24002;
    character.destinationSpawnType        = 3;
    character.position                    = templates[0].position;
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(std::move(character));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry({ 24002 });
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    constexpr std::uint32_t kZone        = 24002;
    constexpr std::uint32_t kActorNumber = bahamut::map::kAmbientMobActorNumberBase + 3;
    const std::uint32_t     kMobId       = bahamut::map::MakeNpcActorId(kZone, kActorNumber);

    bahamut::map::AmbientMobSpawn spawn;
    spawn.spawn             = templates[0];
    spawn.spawn.actorId     = kMobId;
    spawn.spawn.actorNumber = kActorNumber;
    spawn.spawn.zoneId      = kZone;
    spawn.spawn.battleKind  = bahamut::map::ScriptActorBattleKind::HostileBattleNpc;
    spawn.poolOverrides     = { 50, 4, 4, 4, 4, 4, 4, 4 };
    spawn.isCaster          = false;
    runtime.SetAmbientMobSpawns({ spawn });

    bahamut::map::MapRuntimeResult result =
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, false });
    BAHAMUT_REQUIRE(result.Succeeded(), "keep-list mass delete transfer should process");
    BAHAMUT_REQUIRE((result.zoneInPlans.size() == 1 && result.zoneInPlans[0].kind == bahamut::map::ZoneInKind::Transfer), "keep-list mass delete test should plan a transfer zone-in");

    std::optional<std::size_t> mobIndex;
    std::optional<std::size_t> massDeleteStartIndex;
    for (std::size_t index = 0; index < result.zoneInClientSends.size(); ++index)
    {
        const bahamut::protocol::SubPacket& packet = result.zoneInClientSends[index];
        if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::AddActor) &&
            packet.header.sourceId == kMobId)
        {
            mobIndex = index;
        }
        if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::MassDeleteActorStart))
        {
            massDeleteStartIndex = index;
        }
    }

    bool exemptChunkKeepsMob         = false;
    bool exemptChunkKeepsAreaMaster  = false;
    bool exemptChunkKeepsNumericZone = false;
    for (const bahamut::protocol::SubPacket& packet : result.zoneInClientSends)
    {
        if (!HasOpcode(packet, bahamut::protocol::MapServerOpcode::MassDeleteActorX11))
        {
            continue;
        }
        const std::uint32_t count =
            ReadUInt32At(packet.payload, bahamut::protocol::map::kMassDeleteActorX11CountOffset);
        for (std::uint32_t slot = 0; slot < count; ++slot)
        {
            const std::size_t offset =
                bahamut::protocol::map::kMassDeleteActorX11ActorsOffset +
                static_cast<std::size_t>(slot) * 4;
            if (offset + 4 <= packet.payload.size() &&
                ReadUInt32At(packet.payload, offset) == kMobId)
            {
                exemptChunkKeepsMob = true;
            }
            if (offset + 4 <= packet.payload.size())
            {
                const std::uint32_t actorId = ReadUInt32At(packet.payload, offset);
                exemptChunkKeepsAreaMaster =
                    exemptChunkKeepsAreaMaster || actorId == bahamut::map::MakeAreaMasterActorId(kZone);
                exemptChunkKeepsNumericZone = exemptChunkKeepsNumericZone || actorId == kZone;
            }
        }
    }

    BAHAMUT_REQUIRE(mobIndex.has_value(), "transfer arrival should spawn the ambient mob AddActor");
    BAHAMUT_REQUIRE(massDeleteStartIndex.has_value(), "transfer arrival should close with a MassDeleteActorStart sequence");
    BAHAMUT_REQUIRE((mobIndex.has_value() && massDeleteStartIndex.has_value() && *massDeleteStartIndex > *mobIndex), "keep-list mass delete should trail the spawned NPCs, not precede them");
    BAHAMUT_REQUIRE(exemptChunkKeepsMob, "keep-list mass delete exempt chunk should spare the just-spawned NPC");
    BAHAMUT_REQUIRE(exemptChunkKeepsAreaMaster, "keep-list mass delete should spare the encoded AreaMaster");
    BAHAMUT_REQUIRE(!exemptChunkKeepsNumericZone, "keep-list mass delete should not include the numeric territory as an actor");
}

TEST_CASE("Map runtime rejects zone in position save failure", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    characterInterface.db.onFailure(std::string(bahamut::map::kSavePlayerPositionSql), 1);
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "runtime save failure packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "runtime save failure stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const std::size_t                          saveCountAfterZoneIn = SavedPositionCalls(characterInterface.db).size();
    const bahamut::map::MapPositionFlushResult retry                = runtime.Movement().FlushDirtyPositions();
    const std::size_t                          saveCountAfterRetry  = SavedPositionCalls(characterInterface.db).size();

    BAHAMUT_REQUIRE(!result.Succeeded(), "runtime should reject failed zone-in position save");
    BAHAMUT_REQUIRE(result.error == bahamut::map::MapRuntimeError::CharacterSaveFailed, "runtime should report character save failure");
    BAHAMUT_REQUIRE(result.characterRepositoryError == bahamut::map::CharacterRepositoryError::QueryFailed, "runtime should preserve character repository save error");
    BAHAMUT_REQUIRE(saveCountAfterZoneIn == 1, "runtime should attempt one zone-in position save");
    BAHAMUT_REQUIRE((!retry.Succeeded() && saveCountAfterRetry == saveCountAfterZoneIn + 1), "failed zone-in position should remain queued for retry");
}

TEST_CASE("Map runtime flushes latest dirty position once", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);
    {
        INFO("dirty position setup should login session");
        PrimeLoggedInRuntime(runtime);
    }
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "dirty position setup should load character");

    const std::size_t                       before = SavedPositionCalls(characterInterface.db).size();
    bahamut::map::SameZoneMoveRuntimeResult firstMove =
        runtime.Movement().MovePlayerWithinZone(0x100, bahamut::map::CharacterPosition{ 10.000, 0.000, 0.000, 0.000 });
    bahamut::map::SameZoneMoveRuntimeResult secondMove =
        runtime.Movement().MovePlayerWithinZone(0x100, bahamut::map::CharacterPosition{ 20.000, 0.000, 0.000, 0.000 });

    const bahamut::map::MapPositionFlushResult flush            = runtime.Movement().FlushDirtyPositions();
    const std::vector<SavedPositionCall>       calls            = SavedPositionCalls(characterInterface.db);
    const bahamut::map::MapPositionFlushResult repeat           = runtime.Movement().FlushDirtyPositions();
    const std::size_t                          callsAfterRepeat = SavedPositionCalls(characterInterface.db).size();

    BAHAMUT_REQUIRE((firstMove.Succeeded() && secondMove.Succeeded()), "dirty position movement should succeed");
    BAHAMUT_REQUIRE(flush.Succeeded(), "dirty position flush should succeed");
    BAHAMUT_REQUIRE(calls.size() == before + 1, "dirty position flush should issue one save");
    BAHAMUT_REQUIRE(calls.back().positionX == 20.000, "dirty position flush should save latest position");
    BAHAMUT_REQUIRE((repeat.Succeeded() && callsAfterRepeat == calls.size()), "repeated successful dirty position flush should not save again");
}

TEST_CASE("Map runtime dirty position flush retains failure for retry", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);
    {
        INFO("dirty retry setup should login session");
        PrimeLoggedInRuntime(runtime);
    }
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "dirty retry setup should load character");

    bahamut::map::SameZoneMoveRuntimeResult move =
        runtime.Movement().MovePlayerWithinZone(0x100, bahamut::map::CharacterPosition{ 30.000, 0.000, 0.000, 0.000 });
    const std::size_t before = SavedPositionCalls(characterInterface.db).size();
    characterInterface.db.onFailureOnce(std::string(bahamut::map::kSavePlayerPositionSql), 1);

    const bahamut::map::MapPositionFlushResult failed  = runtime.Movement().FlushDirtyPositions();
    const bahamut::map::MapPositionFlushResult retried = runtime.Movement().FlushDirtyPositions();

    BAHAMUT_REQUIRE(move.Succeeded(), "dirty retry movement should succeed");
    BAHAMUT_REQUIRE(!failed.Succeeded(), "failed dirty position flush should report failure");
    BAHAMUT_REQUIRE(retried.Succeeded(), "dirty position flush should retry retained failure");
    BAHAMUT_REQUIRE(SavedPositionCalls(characterInterface.db).size() == before + 2, "dirty position retry should issue exactly one retry");
}

TEST_CASE("Map runtime session end failure retains position for retry", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);
    {
        INFO("session end retry setup should login session");
        PrimeLoggedInRuntime(runtime);
    }

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "session end retry setup should keep character");
    session->character->contentReturn = bahamut::map::CharacterContentReturn{
        24002,
        bahamut::map::CharacterPosition{ 4.5, 5.5, 6.5, 0.75 }
    };
    bahamut::map::SameZoneMoveRuntimeResult move =
        runtime.Movement().MovePlayerWithinZone(0x100, bahamut::map::CharacterPosition{ 70.000, 0.000, 0.000, 0.000 });
    const std::size_t before = SavedPositionCalls(characterInterface.db).size();
    characterInterface.db.onFailureOnce(std::string(bahamut::map::kSavePlayerPositionSql), 1);
    const bahamut::map::MapRuntimeResult endResult =
        runtime.ProcessSessionEnd(bahamut::ipc::SessionEnd{ 0x100, MakeDestination(0) });
    const bahamut::map::MapPositionFlushResult retry = runtime.Movement().FlushDirtyPositions();
    const std::vector<SavedPositionCall>       calls = SavedPositionCalls(characterInterface.db);

    BAHAMUT_REQUIRE(move.Succeeded(), "session end retry movement should succeed");
    BAHAMUT_REQUIRE((calls.size() >= before + 1 && calls[before].destinationZoneId == 24002 && calls[before].destinationSpawnType == bahamut::map::kContentReturnSpawnType), "session end save inside content should route the login to the return zone");
    BAHAMUT_REQUIRE((calls.size() == before + 2 && calls.back().destinationZoneId == 24002 && calls.back().destinationSpawnType == bahamut::map::kContentReturnSpawnType && calls.back().contentReturnZoneId == 24002), "session end retry should keep the return routing");
    BAHAMUT_REQUIRE(!endResult.Succeeded(), "failed session end position save should report failure");
    BAHAMUT_REQUIRE(retry.Succeeded(), "failed session end position should remain retryable after erase");
    BAHAMUT_REQUIRE(calls.size() == before + 2, "failed session end position should issue one retry");
    BAHAMUT_REQUIRE(calls.back().positionX == 70.000, "session end retry should save the boundary snapshot");
}

TEST_CASE("Map runtime dirty position flush continues after failure", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::CharacterCore                               secondCharacter = MakeCharacter();
    secondCharacter.id                                                        = 0x200;
    characterInterface.db.AddCharacter(std::move(secondCharacter));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);
    {
        INFO("position flush failure setup should login first session");
        PrimeLoggedInRuntime(runtime);
    }
    BAHAMUT_REQUIRE(LoginHarnessPlayer(runtime, 0x200), "position flush failure setup should login second session");

    bahamut::map::SameZoneMoveRuntimeResult firstMove =
        runtime.Movement().MovePlayerWithinZone(0x100, bahamut::map::CharacterPosition{ 10.000, 0.000, 0.000, 0.000 });
    bahamut::map::SameZoneMoveRuntimeResult secondMove =
        runtime.Movement().MovePlayerWithinZone(0x200, bahamut::map::CharacterPosition{ 20.000, 0.000, 0.000, 0.000 });
    const std::size_t before = SavedPositionCalls(characterInterface.db).size();
    characterInterface.db.onFailureOnce(std::string(bahamut::map::kSavePlayerPositionSql), 1);

    const bahamut::map::MapPositionFlushResult failed       = runtime.Movement().FlushDirtyPositions();
    const std::vector<SavedPositionCall>       afterFailure = SavedPositionCalls(characterInterface.db);
    const bahamut::map::MapPositionFlushResult retried      = runtime.Movement().FlushDirtyPositions();
    const std::vector<SavedPositionCall>       afterRetry   = SavedPositionCalls(characterInterface.db);

    BAHAMUT_REQUIRE((firstMove.Succeeded() && secondMove.Succeeded()), "position flush failure movement should succeed");
    BAHAMUT_REQUIRE(!failed.Succeeded(), "position flush should report a failed save");
    BAHAMUT_REQUIRE(afterFailure.size() == before + 2, "position flush should attempt every dirty slot after a failure");
    BAHAMUT_REQUIRE((retried.Succeeded() && afterRetry.size() == before + 3 && afterRetry.back().characterId == afterFailure[before].characterId), "position flush should retry only the retained failed slot");
}

TEST_CASE("Map runtime new registration applies ended position", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);
    {
        INFO("registration application setup should login session");
        PrimeLoggedInRuntime(runtime);
    }

    bahamut::map::SameZoneMoveRuntimeResult oldMove =
        runtime.Movement().MovePlayerWithinZone(0x100, bahamut::map::CharacterPosition{ 70.000, 0.000, 0.000, 0.000 });
    characterInterface.db.onFailureOnce(std::string(bahamut::map::kSavePlayerPositionSql), 1);
    const bahamut::map::MapRuntimeResult oldEnd =
        runtime.ProcessSessionEnd(bahamut::ipc::SessionEnd{ 0x100, MakeDestination(0) });
    BAHAMUT_REQUIRE(oldMove.Succeeded(), "registration application old movement should succeed");
    BAHAMUT_REQUIRE(!oldEnd.Succeeded(), "registration application should retain failed old save");

    const std::optional<bahamut::protocol::SubPacket> newLogin =
        BuildLanguageCodePacket(0x100, 1);
    const std::optional<std::vector<std::uint8_t>> newLoginBytes =
        newLogin.has_value() ? MakeStream({ *newLogin }) : std::nullopt;
    BAHAMUT_REQUIRE(newLoginBytes.has_value(), "registration application should build new login stream");

    bahamut::map::MapRuntimeResult newBegin =
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true });
    const bahamut::map::MapSession* sessionBeforeSave = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((sessionBeforeSave != nullptr && sessionBeforeSave->character.has_value() && sessionBeforeSave->character->position.x == 70.0), "new registration should apply the ended position before zone-in save");
    BAHAMUT_REQUIRE(RunControlThenClientStream(runtime, std::move(newBegin), *newLoginBytes).Succeeded(), "registration application should login new registration");

    const std::vector<SavedPositionCall> appliedCalls = SavedPositionCalls(characterInterface.db);
    const bahamut::map::MapSession*      newSession   = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((newSession != nullptr && newSession->character.has_value() && newSession->character->position.x == 70.0), "new registration should apply the ended position into the live session");
    BAHAMUT_REQUIRE((!appliedCalls.empty() && appliedCalls.back().positionX == 70.000), "new registration should apply the ended failed position before movement");

    bahamut::map::SameZoneMoveRuntimeResult newMove =
        runtime.Movement().MovePlayerWithinZone(0x100, bahamut::map::CharacterPosition{ 80.000, 0.000, 0.000, 0.000 });
    const std::size_t                          beforeFlush = SavedPositionCalls(characterInterface.db).size();
    const bahamut::map::MapPositionFlushResult flush       = runtime.Movement().FlushDirtyPositions();
    const std::vector<SavedPositionCall>       calls       = SavedPositionCalls(characterInterface.db);

    BAHAMUT_REQUIRE(newMove.Succeeded(), "registration application new movement should succeed");
    BAHAMUT_REQUIRE((flush.Succeeded() && calls.size() == beforeFlush + 1), "new registration should leave only its latest position dirty");
    BAHAMUT_REQUIRE((!calls.empty() && calls.back().positionX == 80.000), "new registration should prevent stale ended position replay");
}

TEST_CASE("Map runtime new registration applies cross zone destination", "[map][map-runtime-session]")
{
    constexpr std::uint32_t destinationZoneId    = 24002;
    constexpr std::uint8_t  destinationSpawnType = 3;

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry =
        MakeZoneRegistry({ 23001, destinationZoneId });
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);
    {
        INFO("cross-zone registration application setup should login session");
        PrimeLoggedInRuntime(runtime);
    }

    bahamut::map::MapSession* oldSession = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((oldSession != nullptr && oldSession->character.has_value()), "cross-zone registration application should keep old session");

    const bahamut::map::SameZoneMoveRuntimeResult oldMove =
        runtime.Movement().MovePlayerWithinZone(
            0x100,
            bahamut::map::CharacterPosition{ 70.000, 0.000, 0.000, 0.000 });
    bahamut::ipc::ZoneTransferDestination destination = MakeDestination(destinationZoneId);
    destination.destinationSpawnType                  = destinationSpawnType;
    destination.destinationX                          = 70.000F;
    destination.destinationY                          = 0.000F;
    destination.destinationZ                          = 0.000F;
    destination.destinationRot                        = 0.000F;
    characterInterface.db.onFailureOnce(
        std::string(bahamut::map::kSavePlayerPositionSql),
        1);
    const bahamut::map::MapRuntimeResult oldEnd =
        runtime.ProcessSessionEnd(bahamut::ipc::SessionEnd{ 0x100, destination });
    const std::vector<SavedPositionCall> failedCalls = SavedPositionCalls(characterInterface.db);
    BAHAMUT_REQUIRE(oldMove.Succeeded(), "cross-zone registration application should stage old position");
    BAHAMUT_REQUIRE(!oldEnd.Succeeded(), "cross-zone registration application should retain failed old save");
    BAHAMUT_REQUIRE((!failedCalls.empty() && failedCalls.back().destinationZoneId == destinationZoneId && failedCalls.back().destinationSpawnType == destinationSpawnType && failedCalls.back().currentZoneId == 23001), "cross-zone registration application should retain destination snapshot");

    const std::optional<bahamut::protocol::SubPacket> newLogin =
        BuildLanguageCodePacket(0x100, 1);
    const std::optional<std::vector<std::uint8_t>> newLoginBytes =
        newLogin.has_value() ? MakeStream({ *newLogin }) : std::nullopt;
    BAHAMUT_REQUIRE(newLoginBytes.has_value(), "cross-zone registration application should build login stream");

    bahamut::map::MapRuntimeResult newBegin =
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true });
    const bahamut::map::MapSession* appliedSession = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(newBegin.Succeeded(), "cross-zone registration application should admit replacement session");
    BAHAMUT_REQUIRE((appliedSession != nullptr && appliedSession->character.has_value() && appliedSession->zoneId == destinationZoneId && appliedSession->character->destinationZoneId == destinationZoneId && appliedSession->character->destinationSpawnType == destinationSpawnType && appliedSession->character->currentZoneId == 23001 && appliedSession->character->position.x == 70.0), "cross-zone registration application should apply destination to session");

    const bahamut::map::MapRuntimeResult loginResult =
        RunControlThenClientStream(runtime, std::move(newBegin), *newLoginBytes);
    const bahamut::map::MapSession*      loggedInSession = runtime.Sessions().GetSession(0x100);
    const std::vector<SavedPositionCall> loginCalls      = SavedPositionCalls(characterInterface.db);

    BAHAMUT_REQUIRE(loginResult.Succeeded(), "cross-zone registration application should process replacement login");
    BAHAMUT_REQUIRE((loginResult.zoneInPlans.size() == 1 && loginResult.zoneInPlans[0].kind == bahamut::map::ZoneInKind::Login && loginResult.zoneInPlans[0].zoneId == destinationZoneId), "cross-zone registration application should plan applied destination");
    BAHAMUT_REQUIRE((loggedInSession != nullptr && loggedInSession->zoneId == destinationZoneId && loggedInSession->character.has_value() && loggedInSession->character->currentZoneId == destinationZoneId && loggedInSession->character->destinationZoneId == 0), "cross-zone registration application should arrive in applied destination");
    BAHAMUT_REQUIRE((!loginCalls.empty() && loginCalls.back().currentZoneId == destinationZoneId && loginCalls.back().destinationZoneId == 0), "cross-zone registration application should persist promoted destination");
}

TEST_CASE("Map runtime jailed reconnect discards ended public position", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry({ 23001, 177 });
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);
    {
        INFO("jailed reconnect setup should login session");
        PrimeLoggedInRuntime(runtime);
    }

    const bahamut::map::SameZoneMoveRuntimeResult move =
        runtime.Movement().MovePlayerWithinZone(
            0x100,
            bahamut::map::CharacterPosition{ 70.000, 0.000, 0.000, 0.000 });
    characterInterface.db.onFailureOnce(
        std::string(bahamut::map::kSavePlayerPositionSql),
        1);
    const bahamut::map::MapRuntimeResult oldEnd =
        runtime.ProcessSessionEnd(bahamut::ipc::SessionEnd{ 0x100, MakeDestination(0) });
    BAHAMUT_REQUIRE(move.Succeeded(), "jailed reconnect should stage the ended public position");
    BAHAMUT_REQUIRE(!oldEnd.Succeeded(), "jailed reconnect should retain the failed ended save");

    characterInterface.db.onSelect(
        std::string(bahamut::map::kGetCharacterJailSql),
        { "zone_id", "position_x", "position_y", "position_z", "rotation", "spawn_type", "private_area", "private_area_type" },
        { Row{ static_cast<std::int64_t>(23001), 10.0, 20.0, 30.0, 1.0, static_cast<std::int64_t>(2), Cell{}, static_cast<std::int64_t>(0) } });
    const bahamut::map::MapRuntimeResult newBegin =
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true });
    const bahamut::map::MapSession*            session     = runtime.Sessions().GetSession(0x100);
    const std::size_t                          beforeFlush = SavedPositionCalls(characterInterface.db).size();
    const bahamut::map::MapPositionFlushResult flush       = runtime.Movement().FlushDirtyPositions();
    const std::size_t                          afterFlush  = SavedPositionCalls(characterInterface.db).size();

    BAHAMUT_REQUIRE(newBegin.Succeeded(), "jailed reconnect should admit the replacement session");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->zoneId == 177 && session->character->EffectiveZoneId() == 177 && session->character->position.x != 70.0), "jailed reconnect should preserve the saved jail destination");
    BAHAMUT_REQUIRE((flush.Succeeded() && afterFlush == beforeFlush), "jailed reconnect should discard the ended public dirty slot");
}

TEST_CASE("Map runtime reconnect sanitizes ended content position", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);
    {
        INFO("content reconnect setup should login session");
        PrimeLoggedInRuntime(runtime);
    }

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "content reconnect setup should keep character");

    session->character->currentPrivateArea     = "SimpleContentEnded";
    session->character->currentPrivateAreaType = 1;
    const bahamut::map::SameZoneMoveRuntimeResult move =
        runtime.Movement().MovePlayerWithinZone(
            0x100,
            bahamut::map::CharacterPosition{ 70.000, 0.000, 0.000, 0.000 });
    BAHAMUT_REQUIRE(move.Succeeded(), "content reconnect should stage the ended content position");

    const bahamut::map::MapRuntimeResult newBegin =
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true });
    session                                                = runtime.Sessions().GetSession(0x100);
    const std::size_t                          beforeFlush = SavedPositionCalls(characterInterface.db).size();
    const bahamut::map::MapPositionFlushResult flush       = runtime.Movement().FlushDirtyPositions();
    const std::vector<SavedPositionCall>       calls       = SavedPositionCalls(characterInterface.db);

    BAHAMUT_REQUIRE(newBegin.Succeeded(), "content reconnect should admit the replacement session");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->zoneId == 23001 && session->character->currentZoneId == 23001 && session->character->position.x == 70.0 && !session->character->currentPrivateArea.has_value() && session->character->currentPrivateAreaType == 0), "content reconnect should apply position without stale instance state");
    BAHAMUT_REQUIRE((flush.Succeeded() && calls.size() == beforeFlush + 1), "content reconnect should retain the sanitized public position");
    BAHAMUT_REQUIRE((!calls.empty() && !calls.back().currentPrivateArea.has_value() && calls.back().currentPrivateAreaType == 0), "content reconnect flush should not persist a stale private area");
}

TEST_CASE("Map runtime reconnect restores content return point", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry({ 23001, 24002 });
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);
    {
        INFO("content return reconnect setup should login session");
        PrimeLoggedInRuntime(runtime);
    }

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "content return reconnect setup should keep character");

    session->character->contentReturn = bahamut::map::CharacterContentReturn{
        24002,
        bahamut::map::CharacterPosition{ 4.5, 5.5, 6.5, 0.75 }
    };
    session->character->currentPrivateArea     = "SimpleContentEnded";
    session->character->currentPrivateAreaType = 1;
    const bahamut::map::SameZoneMoveRuntimeResult move =
        runtime.Movement().MovePlayerWithinZone(
            0x100,
            bahamut::map::CharacterPosition{ 70.000, 0.000, 0.000, 0.000 });
    BAHAMUT_REQUIRE(move.Succeeded(), "content return reconnect should stage the ended content position");

    const bahamut::map::MapRuntimeResult newBegin =
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true });
    session                                                = runtime.Sessions().GetSession(0x100);
    const std::size_t                          beforeFlush = SavedPositionCalls(characterInterface.db).size();
    const bahamut::map::MapPositionFlushResult flush       = runtime.Movement().FlushDirtyPositions();
    const std::vector<SavedPositionCall>       calls       = SavedPositionCalls(characterInterface.db);

    BAHAMUT_REQUIRE(newBegin.Succeeded(), "content return reconnect should admit the replacement session");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->zoneId == 24002 && session->character->currentZoneId == 23001 && session->character->destinationZoneId == 24002 && session->character->destinationSpawnType == bahamut::map::kContentReturnSpawnType), "content return reconnect should route to the recorded return zone");
    BAHAMUT_REQUIRE((session->character->position.x == 4.5 && session->character->position.z == 6.5 && !session->character->currentPrivateArea.has_value() && !session->character->contentReturn.has_value()), "content return reconnect should restore and consume the return point");
    BAHAMUT_REQUIRE((flush.Succeeded() && calls.size() == beforeFlush + 1), "content return reconnect should persist the restored position once");
    BAHAMUT_REQUIRE((!calls.empty() && calls.back().currentZoneId == 23001 && calls.back().destinationZoneId == 24002 && calls.back().positionX == 4.5 && calls.back().contentReturnZoneId == 0), "content return reconnect flush should clear the persisted return point");
}

TEST_CASE("Map runtime session end clears position slot without duplicate", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);
    {
        INFO("session end persistence setup should login");
        PrimeLoggedInRuntime(runtime);
    }
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "session end persistence setup should load character");

    bahamut::map::SameZoneMoveRuntimeResult move =
        runtime.Movement().MovePlayerWithinZone(0x100, bahamut::map::CharacterPosition{ 40.000, 0.000, 0.000, 0.000 });
    const bahamut::map::MapPositionFlushResult flush      = runtime.Movement().FlushDirtyPositions();
    const std::size_t                          afterFlush = SavedPositionCalls(characterInterface.db).size();
    BAHAMUT_REQUIRE((move.Succeeded() && flush.Succeeded()), "session end persistence setup flush should succeed");

    const bahamut::map::MapRuntimeResult endResult =
        runtime.ProcessSessionEnd(bahamut::ipc::SessionEnd{ 0x100, MakeDestination(0) });
    const bahamut::map::MapPositionFlushResult postEndFlush =
        runtime.Movement().FlushDirtyPositions();
    BAHAMUT_REQUIRE(endResult.Succeeded(), "acknowledged session end should succeed");
    BAHAMUT_REQUIRE(SavedPositionCalls(characterInterface.db).size() == afterFlush + 1, "session end should perform its boundary position save once");
    BAHAMUT_REQUIRE(postEndFlush.Succeeded(), "session end should clear its matching pending position");
}

TEST_CASE("Map runtime session end saves latest dirty position once", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);
    {
        INFO("session end latest setup should login");
        PrimeLoggedInRuntime(runtime);
    }
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "session end latest setup should load character");

    bahamut::map::SameZoneMoveRuntimeResult firstMove =
        runtime.Movement().MovePlayerWithinZone(0x100, bahamut::map::CharacterPosition{ 50.000, 0.000, 0.000, 0.000 });
    bahamut::map::SameZoneMoveRuntimeResult secondMove =
        runtime.Movement().MovePlayerWithinZone(0x100, bahamut::map::CharacterPosition{ 60.000, 0.000, 0.000, 0.000 });
    const std::size_t                    before = SavedPositionCalls(characterInterface.db).size();
    const bahamut::map::MapRuntimeResult endResult =
        runtime.ProcessSessionEnd(bahamut::ipc::SessionEnd{ 0x100, MakeDestination(0) });
    const std::vector<SavedPositionCall> calls = SavedPositionCalls(characterInterface.db);

    BAHAMUT_REQUIRE((firstMove.Succeeded() && secondMove.Succeeded()), "latest dirty session movement should succeed");
    BAHAMUT_REQUIRE(endResult.Succeeded(), "latest dirty session end should succeed");
    BAHAMUT_REQUIRE(calls.size() == before + 1, "latest dirty session end should save position once");
    BAHAMUT_REQUIRE(calls.back().positionX == 60.000, "latest dirty session end should save newest position");
    BAHAMUT_REQUIRE(!runtime.Sessions().Contains(0x100), "latest dirty session end should end the session");
}

TEST_CASE("Map runtime session end cleans session owned state and saves logout", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "runtime session end packets should build");

    std::optional<std::vector<std::uint8_t>> loginBytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(loginBytes.has_value(), "runtime session end streams should build");

    bahamut::map::MapRuntimeResult loginResult = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *loginBytes);
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(loginResult.Succeeded(), "runtime session end setup should login player");
    BAHAMUT_REQUIRE(runtime.Players().Contains(0x100), "runtime session end setup should add live player");
    BAHAMUT_REQUIRE(session != nullptr, "runtime session end setup should keep session");

    const std::size_t savedPositionCountAfterLogin     = SavedPositionCalls(characterInterface.db).size();
    const std::size_t savedPlayTimeCountAfterLogin     = SavedPlayTimeCalls(characterInterface.db).size();
    const std::size_t savedStatusEffectCountAfterLogin = SavedStatusEffectBatches(characterInterface.db).size();
    session->playTimeLastUpdateSeconds                 = 1;
    session->character->statusEffects.push_back({ 223129, 30000, 1, 2500, 2, 0 });
    session->currentContentGroupId = 0x3000000000000100ULL;
    session->currentParty          = bahamut::map::MapPartyState{
        0x4000000000000200ULL,
        0x100,
        { 0x100, 0x200 }
    };
    session->eventCoroutineWait = bahamut::map::MapEventCoroutineWait{
        0xABC,
        0x100,
        kEventOwnerActorId,
        2,
        "cleanupEvent"
    };
    session->directors.push_back(
        bahamut::map::MapDirectorState{
            1,
            0x400,
            23001,
            "director/cleanup",
            0,
            {},
            false,
            true,
            true,
            false,
            false,
            {},
            {} });
    session->contentGroups.push_back(
        bahamut::map::MapContentGroupState{
            0x3000000000000100ULL,
            0x100,
            0x400,
            { 0x100 },
            true });
    session->contentAreas.push_back(
        bahamut::map::MapContentAreaState{
            1,
            0x100,
            0x100,
            23001,
            1,
            0x400,
            "PrivateAreaContent",
            "content/cleanup",
            "cleanupArea",
            "director/cleanup",
            false,
            {},
            {} });

    bahamut::map::MapRuntimeResult endResult =
        runtime.ProcessSessionEnd(bahamut::ipc::SessionEnd{ 0x100, MakeDestination(0) });

    const std::vector<SavedPositionCall>      positionSaves     = SavedPositionCalls(characterInterface.db);
    const std::vector<SavedPlayTimeCall>      playTimeSaves     = SavedPlayTimeCalls(characterInterface.db);
    const std::vector<SavedStatusEffectBatch> statusEffectSaves = SavedStatusEffectBatches(characterInterface.db);
    const bahamut::map::CharacterLoadResult   reloaded =
        bahamut::map::LoadCharacterCore(0x100);

    BAHAMUT_REQUIRE(endResult.Succeeded(), "runtime session end should process");
    BAHAMUT_REQUIRE(endResult.backendSends.size() == 1, "runtime session end should preserve backend confirm send");
    BAHAMUT_REQUIRE(positionSaves.size() == savedPositionCountAfterLogin + 1, "runtime logout session end should save position once");
    BAHAMUT_REQUIRE((playTimeSaves.size() == savedPlayTimeCountAfterLogin + 1 && playTimeSaves[savedPlayTimeCountAfterLogin].characterId == 0x100), "runtime logout session end should save playtime for character");
    BAHAMUT_REQUIRE(playTimeSaves[savedPlayTimeCountAfterLogin].playTime > 0, "runtime logout session end should add elapsed playtime");
    BAHAMUT_REQUIRE(positionSaves[savedPositionCountAfterLogin].currentZoneId == 23001, "runtime logout save should preserve current zone");
    BAHAMUT_REQUIRE((reloaded.Succeeded() && reloaded.character.has_value() && reloaded.character->playTime == playTimeSaves[savedPlayTimeCountAfterLogin].playTime), "runtime logout position save should persist updated playtime state");
    BAHAMUT_REQUIRE(positionSaves[savedPositionCountAfterLogin].destinationZoneId == 0, "runtime logout save should clear destination zone");
    BAHAMUT_REQUIRE(positionSaves[savedPositionCountAfterLogin].destinationSpawnType == 0, "runtime logout save should clear destination spawn type");
    BAHAMUT_REQUIRE((statusEffectSaves.size() == savedStatusEffectCountAfterLogin + 1 && statusEffectSaves[savedStatusEffectCountAfterLogin].characterId == 0x100), "runtime logout session end should save status effects for character");
    BAHAMUT_REQUIRE((statusEffectSaves[savedStatusEffectCountAfterLogin].effects.size() == 1 && statusEffectSaves[savedStatusEffectCountAfterLogin].effects[0].statusId == 223129), "runtime logout session end should persist modeled status effect snapshot");
    BAHAMUT_REQUIRE(!runtime.Sessions().Contains(0x100), "runtime session end should remove map session");
    BAHAMUT_REQUIRE(!runtime.Players().Contains(0x100), "runtime session end should remove live player");
    BAHAMUT_REQUIRE(runtime.Players().ZonePlayerCount(23001) == 0, "runtime session end should clear zone player index");
}

TEST_CASE("Map runtime session end purges parked event coroutine", "[map][map-runtime-session]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.eventCoroutineId      = 0xAC0;
    luaRuntime.eventCoroutineActorId = 0x100;

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x200, kEventOwnerActorId, 0x410, 0x510, 3, "noticeEvent", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> eventUpdate =
        BuildEventUpdatePacket(0x100, 0x200, 0x411, 0x511, 0x611, 3, { 0x0F });
    BAHAMUT_REQUIRE((eventStart.has_value() && eventUpdate.has_value()), "session-end park purge packets should build");

    bahamut::map::MapRuntimeResult  startResult = ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapSession* waitingSession =
        runtime.Sessions().GetSession(0x100);
    const bool retainedWait = waitingSession != nullptr && waitingSession->eventCoroutineWait.has_value() && waitingSession->eventCoroutineWait->coroutineId == 0xAC0;

    bahamut::map::MapRuntimeResult endResult =
        runtime.ProcessSessionEnd(bahamut::ipc::SessionEnd{ 0x100, MakeDestination(0) });

    bahamut::map::MapRuntimeResult updateResult = ProcessClientPacket(runtime, *eventUpdate);

    BAHAMUT_REQUIRE(startResult.Succeeded(), "session-end park purge should process EventStart");
    BAHAMUT_REQUIRE(retainedWait, "session-end park purge should retain wait before teardown");
    BAHAMUT_REQUIRE(endResult.Succeeded(), "session-end park purge should process SessionEnd");
    BAHAMUT_REQUIRE(!runtime.Sessions().Contains(0x100), "session-end park purge should erase the map session");
    BAHAMUT_REQUIRE(!updateResult.Succeeded(), "session-end park purge should reject a post-teardown EventUpdate");
    BAHAMUT_REQUIRE((updateResult.error == bahamut::map::MapRuntimeError::PacketProcessorFailed && updateResult.packetError == bahamut::map::MapPacketProcessorError::MissingSession), "session-end park purge should report the post-teardown EventUpdate as a missing session");
    BAHAMUT_REQUIRE(luaRuntime.eventResumeCalls.empty(), "session-end park purge should never resume the discarded coroutine");
}

TEST_CASE("Map runtime session replacement purges parked event coroutine", "[map][map-runtime-session]")
{
    PrimedMapRuntime<FakeMapLuaRuntime> primed(MakeCharacter());
    auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "session replacement park purge should find its session");
    const std::uint64_t firstGeneration = session->registrationGeneration;
    session->eventCoroutineWait         = bahamut::map::MapEventCoroutineWait{
        0xAC1,
        0x100,
        kEventOwnerActorId,
        2,
        "replacementEvent"
    };

    const bahamut::map::MapRuntimeResult replaceResult =
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true });
    session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(replaceResult.Succeeded(), "session replacement should accept a repeated begin");
    BAHAMUT_REQUIRE((session != nullptr && !session->eventCoroutineWait.has_value()), "session replacement should discard the old parked wait");
    BAHAMUT_REQUIRE((session != nullptr && session->registrationGeneration != 0 && session->registrationGeneration != firstGeneration), "session replacement should assign a fresh registration generation");
    BAHAMUT_REQUIRE((luaRuntime.releasedCoroutines.size() == 1 && luaRuntime.releasedCoroutines[0] == 0xAC1), "session replacement should release the old coroutine exactly once");
    BAHAMUT_REQUIRE(luaRuntime.eventResumeCalls.empty(), "session replacement should never resume the discarded coroutine");
}

TEST_CASE("Map replacement cannot inherit a suspended result", "[map][session][ipc][map-runtime-session]")
{
    using namespace bahamut::map;
    PrimedMapRuntime<FakeMapLuaRuntime> primed(MakeCharacter());
    auto& [characterFixture, zones, lua, runtime] = primed;
    auto* session                                 = runtime.Sessions().GetSession(0x100);
    REQUIRE(session);
    bahamut::ipc::PeerNonce nonce{};
    nonce[0] = 1;
    const bahamut::ipc::IpcScope oldScope{ bahamut::ipc::MessageScope::Session, 0x100, 77, 1, nonce };
    const bahamut::ipc::IpcScope currentScope{ bahamut::ipc::MessageScope::Session, 0x100, 77, 2, nonce };
    session->worldRegistrationGeneration = 77;
    session->ipcScope                    = oldScope;
    MapEventCoroutineWait wait;
    wait.coroutineId                  = 0xAC1;
    wait.actorId                      = 0x100;
    wait.eventOwner                   = kEventOwnerActorId;
    wait.waitKind                     = MapCoroutineWaitKind::Time;
    session->backgroundCoroutineWait  = wait;
    session->backgroundCoroutineScope = oldScope;
    MapRuntimeResult suspended;
    suspended.scope   = oldScope;
    const auto packet = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::Pong), 0x100, {});
    REQUIRE(packet);
    suspended.clientSends.push_back(*packet);
    AppendMapBackendSend(suspended, oldScope, bahamut::ipc::TradeCancel{ 0x100, 77 });
    REQUIRE(runtime.ProcessSessionBegin({ 0x100, true, 0, 77 }, currentScope).error == MapRuntimeError::None);
    session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session);
    CHECK_FALSE(session->backgroundCoroutineWait);
    CHECK(std::count(lua.releasedCoroutines.begin(), lua.releasedCoroutines.end(), wait.coroutineId) == 1);
    runtime.AppendPendingSessionSends(0x100, std::move(suspended.clientSends), suspended.scope);
    runtime.QueuePendingBackendSends(0x100, suspended);
    const auto rejected = runtime.ProcessDrainPendingSends(0x100);
    CHECK(rejected.clientSends.empty());
    CHECK(rejected.scopedBackendSends.empty());
    CHECK(suspended.scopedBackendSends[0].scope == oldScope);
    CHECK(runtime.ResumeLuaTime(0x100, 1.0).clientSends.empty());
    CHECK(lua.eventResumeCalls.empty());

    session->backgroundCoroutineWait  = wait;
    session->backgroundCoroutineScope = currentScope;
    MapLuaRuntimeStatus resumed;
    resumed.executed = true;
    lua.eventResumeStatuses.push_back(resumed);
    const auto accepted = runtime.ResumeLuaTime(0x100, 1.0);
    CHECK(accepted.scope == currentScope);
    CHECK(lua.eventResumeCalls.size() == 1);
    runtime.AppendPendingSessionSends(0x100, { *packet }, currentScope);
    const auto drained = runtime.ProcessDrainPendingSends(0x100);
    CHECK(drained.scope == currentScope);
    CHECK(drained.clientSends.size() == 1);
}

TEST_CASE("Map runtime session end saves zone transfer destination", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    bahamut::ipc::ZoneTransferDestination       destination =
        MakeDestination(24002);
    destination.destinationSpawnType = 3;
    destination.destinationX         = 101.500F;
    destination.destinationY         = 202.250F;
    destination.destinationZ         = -303.750F;
    destination.destinationRot       = 1.750F;

    BAHAMUT_REQUIRE(login.has_value(), "runtime transfer end packets should build");

    std::optional<std::vector<std::uint8_t>> loginBytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(loginBytes.has_value(), "runtime transfer end streams should build");

    bahamut::map::MapRuntimeResult loginResult = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *loginBytes);
    BAHAMUT_REQUIRE(loginResult.Succeeded(), "runtime transfer end setup should login player");

    const std::size_t         savedPositionCountAfterLogin = SavedPositionCalls(characterInterface.db).size();
    const std::size_t         savedPlayTimeCountAfterLogin = SavedPlayTimeCalls(characterInterface.db).size();
    bahamut::map::MapSession* session                      = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(session != nullptr, "runtime transfer end setup should keep session");

    std::vector<bahamut::protocol::SubPacket> pendingSeed;
    pendingSeed.push_back(*login);
    runtime.AppendPendingSessionSends(0x100, std::move(pendingSeed));
    const bool seededPendingSends = runtime.HasPendingSessionSends(0x100);

    session->playTimeLastUpdateSeconds = 1;
    bahamut::map::MapRuntimeResult endResult =
        runtime.ProcessSessionEnd(bahamut::ipc::SessionEnd{ 0x100, destination });

    const std::vector<SavedPositionCall> positionSaves = SavedPositionCalls(characterInterface.db);
    const std::vector<SavedPlayTimeCall> playTimeSaves = SavedPlayTimeCalls(characterInterface.db);

    BAHAMUT_REQUIRE(endResult.Succeeded(), "runtime transfer session end should process");
    BAHAMUT_REQUIRE(endResult.backendSends.size() == 1, "runtime transfer session end should send confirm");
    BAHAMUT_REQUIRE(positionSaves.size() == savedPositionCountAfterLogin + 1, "runtime transfer session end should save position once");
    BAHAMUT_REQUIRE((playTimeSaves.size() == savedPlayTimeCountAfterLogin + 1 && playTimeSaves[savedPlayTimeCountAfterLogin].characterId == 0x100), "runtime transfer session end should save playtime once");
    BAHAMUT_REQUIRE(playTimeSaves[savedPlayTimeCountAfterLogin].playTime > 0, "runtime transfer session end should add elapsed playtime");
    BAHAMUT_REQUIRE(positionSaves[savedPositionCountAfterLogin].currentZoneId == 23001, "runtime transfer save should keep current map zone");
    BAHAMUT_REQUIRE(positionSaves[savedPositionCountAfterLogin].destinationZoneId == 24002, "runtime transfer save should persist destination zone");
    BAHAMUT_REQUIRE(positionSaves[savedPositionCountAfterLogin].destinationSpawnType == 3, "runtime transfer save should persist destination spawn type");
    BAHAMUT_REQUIRE(positionSaves[savedPositionCountAfterLogin].positionX == 101.500, "runtime transfer save should persist destination x");
    BAHAMUT_REQUIRE(positionSaves[savedPositionCountAfterLogin].positionY == 202.250, "runtime transfer save should persist destination y");
    BAHAMUT_REQUIRE(positionSaves[savedPositionCountAfterLogin].positionZ == -303.750, "runtime transfer save should persist destination z");
    BAHAMUT_REQUIRE(positionSaves[savedPositionCountAfterLogin].rotation == 1.75, "runtime transfer save should persist destination rotation");
    BAHAMUT_REQUIRE(!runtime.Sessions().Contains(0x100), "runtime transfer session end should remove map session");
    BAHAMUT_REQUIRE(!runtime.Players().Contains(0x100), "runtime transfer session end should remove live player");
    BAHAMUT_REQUIRE(seededPendingSends, "seeding should populate the pending tick-send bucket");
    BAHAMUT_REQUIRE(!runtime.HasPendingSessionSends(0x100), "runtime transfer session end should drop pending tick sends");
}

TEST_CASE("Map runtime session end save failure still cleans live player", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "runtime failed end-save packets should build");

    std::optional<std::vector<std::uint8_t>> loginBytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(loginBytes.has_value(), "runtime failed end-save streams should build");

    bahamut::map::MapRuntimeResult loginResult = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *loginBytes);
    BAHAMUT_REQUIRE(loginResult.Succeeded(), "runtime failed end-save setup should login player");
    BAHAMUT_REQUIRE(runtime.Players().Contains(0x100), "runtime failed end-save setup should add live player");

    const std::size_t savedPositionCountAfterLogin = SavedPositionCalls(characterInterface.db).size();
    characterInterface.db.onFailure(std::string(bahamut::map::kSavePlayerPositionSql), 1);
    bahamut::map::MapRuntimeResult endResult =
        runtime.ProcessSessionEnd(bahamut::ipc::SessionEnd{ 0x100, MakeDestination(0) });

    BAHAMUT_REQUIRE(!endResult.Succeeded(), "runtime failed end-save should fail result");
    BAHAMUT_REQUIRE(endResult.error == bahamut::map::MapRuntimeError::CharacterSaveFailed, "runtime failed end-save should report character save failure");
    BAHAMUT_REQUIRE(endResult.characterRepositoryError == bahamut::map::CharacterRepositoryError::QueryFailed, "runtime failed end-save should preserve repository error");
    BAHAMUT_REQUIRE(SavedPositionCalls(characterInterface.db).size() == savedPositionCountAfterLogin + 1, "runtime failed end-save should attempt one save");
    BAHAMUT_REQUIRE(!runtime.Sessions().Contains(0x100), "runtime failed end-save should remove map session");
    BAHAMUT_REQUIRE(!runtime.Players().Contains(0x100), "runtime failed end-save should still remove live player");
}

TEST_CASE("Map runtime session end play time save failure reports character save", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "runtime failed playtime-save packets should build");

    std::optional<std::vector<std::uint8_t>> loginBytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(loginBytes.has_value(), "runtime failed playtime-save streams should build");

    bahamut::map::MapRuntimeResult loginResult = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *loginBytes);
    BAHAMUT_REQUIRE(loginResult.Succeeded(), "runtime failed playtime-save setup should login player");
    BAHAMUT_REQUIRE(runtime.Players().Contains(0x100), "runtime failed playtime-save setup should add live player");

    const std::size_t savedPositionCountAfterLogin = SavedPositionCalls(characterInterface.db).size();
    const std::size_t savedPlayTimeCountAfterLogin = SavedPlayTimeCalls(characterInterface.db).size();
    characterInterface.db.onFailure(std::string(bahamut::map::kSavePlayerPlayTimeSql), 1);
    bahamut::map::MapRuntimeResult endResult =
        runtime.ProcessSessionEnd(bahamut::ipc::SessionEnd{ 0x100, MakeDestination(0) });

    BAHAMUT_REQUIRE(!endResult.Succeeded(), "runtime failed playtime-save should fail result");
    BAHAMUT_REQUIRE(endResult.error == bahamut::map::MapRuntimeError::CharacterSaveFailed, "runtime failed playtime-save should report character save failure");
    BAHAMUT_REQUIRE(endResult.characterRepositoryError == bahamut::map::CharacterRepositoryError::QueryFailed, "runtime failed playtime-save should preserve repository error");
    BAHAMUT_REQUIRE(SavedPlayTimeCalls(characterInterface.db).size() == savedPlayTimeCountAfterLogin + 1, "runtime failed playtime-save should attempt one playtime save");
    BAHAMUT_REQUIRE(SavedPositionCalls(characterInterface.db).size() == savedPositionCountAfterLogin, "runtime failed playtime-save should stop before position save");
    BAHAMUT_REQUIRE(!runtime.Sessions().Contains(0x100), "runtime failed playtime-save should remove map session");
    BAHAMUT_REQUIRE(!runtime.Players().Contains(0x100), "runtime failed playtime-save should still remove live player");
}

TEST_CASE("Map runtime session end status save failure reports character save", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "runtime failed status-save packets should build");

    std::optional<std::vector<std::uint8_t>> loginBytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(loginBytes.has_value(), "runtime failed status-save streams should build");

    bahamut::map::MapRuntimeResult loginResult = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *loginBytes);
    BAHAMUT_REQUIRE(loginResult.Succeeded(), "runtime failed status-save setup should login player");

    const std::size_t savedPositionCountAfterLogin     = SavedPositionCalls(characterInterface.db).size();
    const std::size_t savedStatusEffectCountAfterLogin = SavedStatusEffectBatches(characterInterface.db).size();
    characterInterface.db.onFailure(std::string(kExpectedNormalStatusDeleteSql), 1);
    bahamut::map::MapRuntimeResult endResult =
        runtime.ProcessSessionEnd(bahamut::ipc::SessionEnd{ 0x100, MakeDestination(0) });

    BAHAMUT_REQUIRE(!endResult.Succeeded(), "runtime failed status-save should fail result");
    BAHAMUT_REQUIRE(endResult.error == bahamut::map::MapRuntimeError::CharacterSaveFailed, "runtime failed status-save should report character save failure");
    BAHAMUT_REQUIRE(endResult.characterRepositoryError == bahamut::map::CharacterRepositoryError::QueryFailed, "runtime failed status-save should preserve repository error");
    BAHAMUT_REQUIRE(SavedPositionCalls(characterInterface.db).size() == savedPositionCountAfterLogin + 1, "runtime failed status-save should save position before status effects");
    BAHAMUT_REQUIRE(SavedStatusEffectBatches(characterInterface.db).size() == savedStatusEffectCountAfterLogin + 1, "runtime failed status-save should attempt status effect save");
    BAHAMUT_REQUIRE(!runtime.Sessions().Contains(0x100), "runtime failed status-save should remove map session");
}

TEST_CASE("Map runtime spawns retainer meeting group", "[map][map-runtime-session]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.position                    = bahamut::map::CharacterPosition{ 10.000, 5.000, 0.000, 0.000 };
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    RegisterRetainerFixture(characterInterface.db);
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::ScriptActorLookupEntry bell =
        MakeRetainerBellActor(bahamut::map::CharacterPosition{ 0.000, 2.000, 0.000, 0.000 });
    bahamut::map::EventRuntimeResult result =
        runtime.SpawnRetainer(0x100, bell, 1);

    const bahamut::map::MapSession*                                                      session         = runtime.Sessions().GetSession(0x100);
    const std::uint32_t                                                                  retainerActorId = bahamut::map::MakeNpcActorId(23001, 0);
    const std::vector<bahamut::tests::harness::CharacterInterfaceDatabase::RecordedCall> retainerCalls =
        characterInterface.db.callsMatching(bahamut::map::kGetPlayerRetainerSql);

    BAHAMUT_REQUIRE(result.Succeeded(), "retainer spawn runtime should succeed");
    BAHAMUT_REQUIRE(retainerCalls.size() == 1, "retainer spawn should query player retainer once");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(retainerCalls[0].params.at(0)) == 0x100, "retainer spawn should query player retainer by character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(retainerCalls[0].params.at(1)) == 0, "retainer spawn should query selected one-based retainer index");
    BAHAMUT_REQUIRE(result.clientSends.size() == 4 + 12, "retainer spawn should send group roster then actor packets");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::GroupHeader), "retainer spawn should send group header");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[1], bahamut::protocol::MapServerOpcode::GroupMembersBegin), "retainer spawn should send group members begin");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[2], bahamut::protocol::MapServerOpcode::GroupMembersX08), "retainer spawn should send two member rows");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[3], bahamut::protocol::MapServerOpcode::GroupMembersEnd), "retainer spawn should send group end");
    BAHAMUT_REQUIRE(ReadUInt64At(result.clientSends[0].payload, 0x18) == bahamut::map::kRetainerMeetingRelationGroupId, "retainer spawn header should use hard-coded group id");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[0].payload, 0x30) == bahamut::protocol::game::support::GROUP_TYPE_RETAINER_MEETING_RELATION, "retainer spawn header should use retainer meeting type");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[2].payload, 0x10) == 0x100, "retainer spawn should write player member actor");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[2].payload, 0x18) == bahamut::map::kRetainerMeetingRelationMemberFlags, "retainer spawn should write player member flags");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[2].payload, 0x40) == retainerActorId, "retainer spawn should write retainer member actor");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[2].payload, 0x48) == bahamut::map::kRetainerMeetingRelationMemberFlags, "retainer spawn should write retainer member flags");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.clientSends[2], 0x1E, "Aldric"), "retainer spawn should write player display name");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.clientSends[2], 0x4E, "Bellkeep"), "retainer spawn should write retainer display name");
    BAHAMUT_REQUIRE((session != nullptr && session->currentSpawnedRetainer.has_value() && session->currentSpawnedRetainer->retainerId == 700), "retainer spawn should store current spawned retainer");
    BAHAMUT_REQUIRE(session->currentSpawnedRetainer->actorId == retainerActorId, "retainer spawn should store retainer actor id");
    BAHAMUT_REQUIRE(session->currentSpawnedRetainer->actorClassId == 3001101, "retainer spawn should store retainer actor class id");
    BAHAMUT_REQUIRE(session->currentSpawnedRetainer->customDisplayName == "Bellkeep", "retainer spawn should store retainer display name");
    BAHAMUT_REQUIRE((session->currentRetainerMeetingGroup.has_value() && session->currentRetainerMeetingGroup->groupId == bahamut::map::kRetainerMeetingRelationGroupId), "retainer spawn should store current retainer meeting group");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[4], bahamut::protocol::MapServerOpcode::AddActor), "retainer spawn should add the actor right after the roster");
    BAHAMUT_REQUIRE(result.clientSends[4].header.sourceId == retainerActorId, "retainer spawn actor packets should target the retainer actor");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[14], bahamut::protocol::MapServerOpcode::ActorInstantiate), "retainer spawn should instantiate the retainer actor");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[15], bahamut::protocol::MapServerOpcode::SetActorProperty), "retainer spawn should end with the init properties");
    BAHAMUT_REQUIRE(session->sentRetainerSpawn, "retainer spawn should mark the actor presentation as sent");
    BAHAMUT_REQUIRE((session->currentSpawnedRetainer->position.x == -1.0 && session->currentSpawnedRetainer->position.y == 5.0 && session->currentSpawnedRetainer->position.z == 0.0), "retainer spawn should store placement result");
}

TEST_CASE("Map runtime rejects a retainer spawn at zero distance", "[map][map-runtime-session]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.position                    = bahamut::map::CharacterPosition{ 0.000, 5.000, 0.000, 0.000 };
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    RegisterRetainerFixture(characterInterface.db);
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::ScriptActorLookupEntry bell =
        MakeRetainerBellActor(bahamut::map::CharacterPosition{ 0.000, 2.000, 0.000, 0.000 });
    bahamut::map::EventRuntimeResult result =
        runtime.SpawnRetainer(0x100, bell, 1);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "zero-distance retainer spawn should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::RetainerPlacementFailed, "zero-distance retainer spawn should report placement failure");
    BAHAMUT_REQUIRE(result.retainerPlacementError == bahamut::map::RetainerMeetingPlacementError::ZeroDistance, "zero-distance retainer spawn should preserve named placement error");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "zero-distance retainer spawn should not send packets");
    BAHAMUT_REQUIRE((session != nullptr && !session->currentSpawnedRetainer.has_value()), "zero-distance retainer spawn should not store retainer state");
}

TEST_CASE("Map runtime despawn retainer clears meeting group", "[map][map-runtime-session]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.position                    = bahamut::map::CharacterPosition{ 10.000, 5.000, 0.000, 0.000 };
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    RegisterRetainerFixture(characterInterface.db);
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::ScriptActorLookupEntry bell =
        MakeRetainerBellActor(bahamut::map::CharacterPosition{ 0.000, 2.000, 0.000, 0.000 });
    bahamut::map::EventRuntimeResult spawn =
        runtime.SpawnRetainer(0x100, bell, 1);
    BAHAMUT_REQUIRE(spawn.Succeeded(), "retainer despawn setup should spawn");

    bahamut::map::EventRuntimeResult despawn = runtime.DespawnRetainer(0x100);
    const bahamut::map::MapSession*  session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(despawn.Succeeded(), "retainer despawn should succeed");
    BAHAMUT_REQUIRE(despawn.clientSends.size() == 2, "retainer despawn should send delete group then remove actor");
    BAHAMUT_REQUIRE(HasOpcode(despawn.clientSends[0], bahamut::protocol::MapServerOpcode::DeleteGroup), "retainer despawn should send DeleteGroup first");
    BAHAMUT_REQUIRE(HasOpcode(despawn.clientSends[1], bahamut::protocol::MapServerOpcode::RemoveActor), "retainer despawn should send RemoveActor after DeleteGroup");
    BAHAMUT_REQUIRE(despawn.clientSends[1].header.sourceId == bahamut::map::MakeNpcActorId(23001, 0), "retainer despawn should remove the spawned retainer actor");
    BAHAMUT_REQUIRE(ReadUInt64At(despawn.clientSends[0].payload, 0x08) == bahamut::map::kRetainerMeetingRelationGroupId, "retainer despawn should delete retainer meeting group");
    BAHAMUT_REQUIRE((session != nullptr && !session->currentSpawnedRetainer.has_value()), "retainer despawn should clear current retainer");
    BAHAMUT_REQUIRE(!session->currentRetainerMeetingGroup.has_value(), "retainer despawn should clear retainer meeting group");
    BAHAMUT_REQUIRE(!session->sentRetainerSpawn, "retainer despawn should clear sent-retainer-spawn flag");
}

TEST_CASE("Map runtime despawn retainer without a current retainer is a no-op", "[map][map-runtime-session]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::EventRuntimeResult despawn = runtime.DespawnRetainer(0x100);

    BAHAMUT_REQUIRE(despawn.Succeeded(), "empty retainer despawn should succeed");
    BAHAMUT_REQUIRE(despawn.clientSends.empty(), "empty retainer despawn should not send packets");
}

TEST_CASE("Map runtime spawn retainer sends actor before menu", "[map][map-runtime-session]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.position                    = bahamut::map::CharacterPosition{ 10.000, 5.000, 0.000, 0.000 };
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    RegisterRetainerFixture(characterInterface.db);
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::ScriptActorLookupEntry bell =
        MakeRetainerBellActor(bahamut::map::CharacterPosition{ 0.000, 2.000, 0.000, 0.000 });
    bahamut::map::EventRuntimeResult result =
        runtime.SpawnRetainer(0x100, bell, 1);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((result.Succeeded() && result.clientSends.size() == 16), "retainer spawn sequence setup should send roster and actor packets");

    const std::array<bahamut::protocol::MapServerOpcode, 6> expectedOrder = {
        bahamut::protocol::MapServerOpcode::GroupHeader,
        bahamut::protocol::MapServerOpcode::GroupMembersBegin,
        bahamut::protocol::MapServerOpcode::GroupMembersX08,
        bahamut::protocol::MapServerOpcode::GroupMembersEnd,
        bahamut::protocol::MapServerOpcode::AddActor,
        bahamut::protocol::MapServerOpcode::SetActorSpeed
    };
    bool orderMatches = true;
    for (std::size_t index = 0; index < expectedOrder.size(); ++index)
    {
        orderMatches = orderMatches && HasOpcode(result.clientSends[index], expectedOrder[index]);
    }

    const std::uint32_t retainerActorId            = bahamut::map::MakeNpcActorId(23001, 0);
    bool                actorPacketsTargetRetainer = true;
    for (std::size_t index = 4; index < result.clientSends.size(); ++index)
    {
        actorPacketsTargetRetainer = actorPacketsTargetRetainer && result.clientSends[index].header.sourceId == retainerActorId;
    }

    BAHAMUT_REQUIRE(orderMatches, "retainer spawn should send the meeting roster before the actor packets");
    BAHAMUT_REQUIRE(actorPacketsTargetRetainer, "retainer spawn actor packets should all address the retainer actor");
    BAHAMUT_REQUIRE((HasOpcode(result.clientSends[14], bahamut::protocol::MapServerOpcode::ActorInstantiate) && HasOpcode(result.clientSends[15], bahamut::protocol::MapServerOpcode::SetActorProperty)), "retainer spawn should finish with ActorInstantiate and the init properties");
    BAHAMUT_REQUIRE((session != nullptr && session->sentRetainerSpawn), "retainer spawn should mark the actor presentation as sent");
}

TEST_CASE("Map runtime rejects retainer spawn missing repository row", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    RegisterMissingRetainerFixture(characterInterface.db);
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::ScriptActorLookupEntry bell =
        MakeRetainerBellActor(bahamut::map::CharacterPosition{ 0.000, 2.000, 0.000, 0.000 });
    bahamut::map::EventRuntimeResult result =
        runtime.SpawnRetainer(0x100, bell, 1);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "missing retainer row should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::RetainerRepositoryFailed, "missing retainer row should report repository failure");
    BAHAMUT_REQUIRE(result.retainerRepositoryError == bahamut::map::RetainerRepositoryError::NotFound, "missing retainer row should preserve not-found error");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "missing retainer row should not send packets");
    BAHAMUT_REQUIRE((session != nullptr && !session->currentSpawnedRetainer.has_value()), "missing retainer row should not store retainer state");
}

TEST_CASE("Map runtime rejects retainer spawn missing actor class", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    RegisterInvalidRetainerFixture(characterInterface.db);
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::ScriptActorLookupEntry bell =
        MakeRetainerBellActor(bahamut::map::CharacterPosition{ 0.000, 2.000, 0.000, 0.000 });
    bahamut::map::EventRuntimeResult result =
        runtime.SpawnRetainer(0x100, bell, 1);

    BAHAMUT_REQUIRE(!result.Succeeded(), "missing retainer actor class should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::RetainerRepositoryFailed, "missing retainer actor class should report repository failure");
    BAHAMUT_REQUIRE(result.retainerRepositoryError == bahamut::map::RetainerRepositoryError::InvalidRow, "missing retainer actor class should preserve invalid-row error");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "missing retainer actor class should not send packets");
}

TEST_CASE("Map runtime rejects retainer spawn missing bell actor", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::ScriptActorLookupEntry bell;
    bahamut::map::EventRuntimeResult     result =
        runtime.SpawnRetainer(0x100, bell, 1);

    BAHAMUT_REQUIRE(!result.Succeeded(), "missing retainer bell actor should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::EventRuntimeError::MissingEventTarget, "missing retainer bell actor should report missing event target");
    BAHAMUT_REQUIRE(characterInterface.db.callsMatching(bahamut::map::kGetPlayerRetainerSql).empty(), "missing retainer bell actor should not query retainers");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "missing retainer bell actor should not send packets");
}

TEST_CASE("Map runtime applies Lua spawn retainer action", "[map][map-runtime-session]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.position                    = bahamut::map::CharacterPosition{ 10.000, 5.000, 0.000, 0.000 };
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    RegisterRetainerFixture(characterInterface.db);
    FakeMapLuaRuntime luaRuntime;
    luaRuntime.eventRuntimeActions.push_back(
        bahamut::map::MapLuaRuntimeAction{
            bahamut::map::MapLuaRuntimeActionKind::SpawnRetainer });

    bahamut::map::ZoneRegistry                          zoneRegistry = MakeZoneRegistry();
    const std::array<bahamut::map::ScriptActorSpawn, 1> spawns       = {
        MakeRetainerBellSpawn(bahamut::map::CharacterPosition{ 0.000, 2.000, 0.000, 0.000 })
    };
    bahamut::map::ScriptActorLookupBuildResult lookupBuild =
        bahamut::map::BuildScriptActorLookup(spawns, zoneRegistry);
    BAHAMUT_REQUIRE(lookupBuild.Succeeded(), "Lua retainer spawn lookup should build");

    const std::uint32_t bellActorId                 = lookupBuild.lookup.Entries()[0].actorId;
    luaRuntime.eventRuntimeActions[0].actorId       = bellActorId;
    luaRuntime.eventRuntimeActions[0].retainerIndex = 1;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    runtime.SetRetainerRuntime(lookupBuild.lookup);
    PrimeLoggedInRuntime(runtime);

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, bellActorId, bellActorId, 0x410, 0x510, 3, "talkDefault", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "Lua retainer spawn EventStart should build");

    bahamut::map::MapRuntimeResult  result  = ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    const std::vector<bahamut::tests::harness::CharacterInterfaceDatabase::RecordedCall> retainerCalls =
        characterInterface.db.callsMatching(bahamut::map::kGetPlayerRetainerSql);

    BAHAMUT_REQUIRE(result.Succeeded(), "Lua SpawnRetainer action should apply");
    BAHAMUT_REQUIRE(retainerCalls.size() == 1, "Lua SpawnRetainer should load the selected player retainer once");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(retainerCalls[0].params.at(0)) == 0x100, "Lua SpawnRetainer should load the selected player retainer");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(retainerCalls[0].params.at(1)) == 0, "Lua SpawnRetainer should preserve the selected retainer index");
    BAHAMUT_REQUIRE(ContainsOpcode(result, bahamut::protocol::MapServerOpcode::GroupHeader), "Lua SpawnRetainer should send retainer meeting group header");
    BAHAMUT_REQUIRE(ContainsOpcode(result, bahamut::protocol::MapServerOpcode::GroupMembersX08), "Lua SpawnRetainer should send retainer meeting members");
    BAHAMUT_REQUIRE((session != nullptr && session->currentSpawnedRetainer.has_value()), "Lua SpawnRetainer should store current spawned retainer");
    BAHAMUT_REQUIRE(session->currentSpawnedRetainer->customDisplayName == "Bellkeep", "Lua SpawnRetainer should store retainer display name");
}

TEST_CASE("Map runtime rejects Lua spawn retainer without runtime contract", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.eventRuntimeActions.push_back(
        bahamut::map::MapLuaRuntimeAction{
            bahamut::map::MapLuaRuntimeActionKind::SpawnRetainer });

    bahamut::map::ZoneRegistry zoneRegistry         = MakeZoneRegistry();
    const std::uint32_t        bellActorId          = bahamut::map::MakeNpcActorId(23001, 1);
    luaRuntime.eventRuntimeActions[0].actorId       = bellActorId;
    luaRuntime.eventRuntimeActions[0].retainerIndex = 1;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, bellActorId, bellActorId, 0x410, 0x510, 3, "talkDefault", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "Lua retainer spawn missing contract EventStart should build");

    bahamut::map::MapRuntimeResult result = ProcessClientPacket(runtime, *eventStart);

    BAHAMUT_REQUIRE(!result.Succeeded(), "Lua SpawnRetainer should require a retainer runtime contract");
    BAHAMUT_REQUIRE(result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed, "Lua SpawnRetainer missing contract should fail through Lua runtime");
    BAHAMUT_REQUIRE(result.luaRuntimeStatus.error == bahamut::map::MapLuaRuntimeError::ActionFailed, "Lua SpawnRetainer missing contract should preserve action failure");
    BAHAMUT_REQUIRE(result.luaRuntimeStatus.message.rfind("failed to apply Lua runtime action SpawnRetainer", 0) == 0, "Lua SpawnRetainer missing contract should name the blocked action");
    BAHAMUT_REQUIRE(characterInterface.db.callsMatching(bahamut::map::kGetPlayerRetainerSql).empty(), "Lua SpawnRetainer missing contract should not query retainers");
}

TEST_CASE("Map runtime rejects Lua spawn retainer unknown bell actor", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.eventRuntimeActions.push_back(
        bahamut::map::MapLuaRuntimeAction{
            bahamut::map::MapLuaRuntimeActionKind::SpawnRetainer });

    bahamut::map::ZoneRegistry                          zoneRegistry = MakeZoneRegistry();
    const std::array<bahamut::map::ScriptActorSpawn, 1> spawns       = {
        MakeRetainerBellSpawn(bahamut::map::CharacterPosition{ 0.000, 2.000, 0.000, 0.000 })
    };
    bahamut::map::ScriptActorLookupBuildResult lookupBuild =
        bahamut::map::BuildScriptActorLookup(spawns, zoneRegistry);
    BAHAMUT_REQUIRE(lookupBuild.Succeeded(), "Lua retainer unknown-bell lookup should build");

    const std::uint32_t ownerActorId                = lookupBuild.lookup.Entries()[0].actorId;
    luaRuntime.eventRuntimeActions[0].actorId       = bahamut::map::MakeNpcActorId(23001, 77);
    luaRuntime.eventRuntimeActions[0].retainerIndex = 1;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    runtime.SetRetainerRuntime(lookupBuild.lookup);
    PrimeLoggedInRuntime(runtime);

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, ownerActorId, ownerActorId, 0x410, 0x510, 3, "talkDefault", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "Lua retainer unknown-bell EventStart should build");

    bahamut::map::MapRuntimeResult result = ProcessClientPacket(runtime, *eventStart);

    BAHAMUT_REQUIRE(!result.Succeeded(), "Lua SpawnRetainer should reject unknown bell actor");
    BAHAMUT_REQUIRE(result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed, "Lua SpawnRetainer unknown bell should fail through Lua runtime");
    BAHAMUT_REQUIRE(result.luaRuntimeStatus.message.rfind("failed to apply Lua runtime action SpawnRetainer", 0) == 0, "Lua SpawnRetainer unknown bell should name the blocked action");
    BAHAMUT_REQUIRE(characterInterface.db.callsMatching(bahamut::map::kGetPlayerRetainerSql).empty(), "Lua SpawnRetainer unknown bell should not query retainers");
}

TEST_CASE("Map runtime applies Lua despawn retainer action", "[map][map-runtime-session]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.position                    = bahamut::map::CharacterPosition{ 10.000, 5.000, 0.000, 0.000 };
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    RegisterRetainerFixture(characterInterface.db);
    FakeMapLuaRuntime luaRuntime;
    luaRuntime.eventRuntimeActions.push_back(
        bahamut::map::MapLuaRuntimeAction{
            bahamut::map::MapLuaRuntimeActionKind::DespawnRetainer });

    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::ScriptActorLookupEntry bell =
        MakeRetainerBellActor(bahamut::map::CharacterPosition{ 0.000, 2.000, 0.000, 0.000 });
    bahamut::map::EventRuntimeResult spawn =
        runtime.SpawnRetainer(0x100, bell, 1);
    BAHAMUT_REQUIRE(spawn.Succeeded(), "Lua retainer despawn setup should spawn");

    const std::uint32_t                         ownerActorId = bahamut::map::MakeNpcActorId(23001, 1);
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, ownerActorId, ownerActorId, 0x410, 0x510, 3, "talkDefault", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "Lua retainer despawn EventStart should build");

    bahamut::map::MapRuntimeResult  result  = ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "Lua DespawnRetainer action should apply");
    BAHAMUT_REQUIRE(ContainsOpcode(result, bahamut::protocol::MapServerOpcode::DeleteGroup), "Lua DespawnRetainer should send delete group");
    BAHAMUT_REQUIRE((session != nullptr && !session->currentSpawnedRetainer.has_value()), "Lua DespawnRetainer should clear current retainer");
    BAHAMUT_REQUIRE((session != nullptr && !session->currentRetainerMeetingGroup.has_value()), "Lua DespawnRetainer should clear current retainer meeting group");
}

TEST_CASE("Map runtime applies Lua refresh retainer roster action", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.eventRuntimeActions.push_back(
        bahamut::map::MapLuaRuntimeAction{
            bahamut::map::MapLuaRuntimeActionKind::RefreshRetainerRoster });

    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);

    const std::uint32_t                         ownerActorId = bahamut::map::MakeNpcActorId(23001, 1);
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, ownerActorId, ownerActorId, 0x410, 0x510, 3, "talkDefault", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "Lua roster refresh EventStart should build");

    bahamut::map::MapRuntimeResult result = ProcessClientPacket(runtime, *eventStart);
    const auto*                    sent   = result.backendSends.size() == 1 ? std::get_if<bahamut::ipc::RetainerRosterChanged>(&result.backendSends[0]) : nullptr;

    BAHAMUT_REQUIRE(result.Succeeded(), "Lua RefreshRetainerRoster action should apply");
    BAHAMUT_REQUIRE((sent != nullptr && sent->sessionId == 0x100), "Lua RefreshRetainerRoster should ask world to reload the session roster");
}

// Installed stats, the serialized stat block, the combat entity and the
// session budget must all follow one bounded allocation.
static void CheckProjectionFollowsBoundedAllocation(
    bahamut::map::MapRuntime&                         runtime,
    const bahamut::map::CharacterAttributeAllocation& expected,
    std::uint32_t                                     expectedBudget)
{
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "allocation projection session should exist");
    const bahamut::map::CharacterCore&                live  = *session->character;
    const bahamut::map::CharacterAttributeAllocation& spent = live.attributeAllocation;
    BAHAMUT_REQUIRE((spent.strength == expected.strength && spent.vitality == expected.vitality && spent.dexterity == expected.dexterity && spent.intelligence == expected.intelligence && spent.mind == expected.mind && spent.piety == expected.piety), "live allocation should be the bounded allocation");
    BAHAMUT_REQUIRE(session->bonusPointBudget == expectedBudget, "bonus point budget should follow the active class level");

    // Oracle: the same character rebuilt from the expected bounded allocation.
    bahamut::map::CharacterCore rebuilt = live;
    rebuilt.attributeAllocation         = expected;
    BAHAMUT_REQUIRE(bahamut::map::RecalculatePlayerParameters(rebuilt), "bounded character should rebuild");
    const bahamut::map::CharacterParameters& want = rebuilt.parameters;
    const bahamut::map::CharacterParameters& got  = live.parameters;
    BAHAMUT_REQUIRE((got.strength == want.strength && got.vitality == want.vitality && got.dexterity == want.dexterity && got.intelligence == want.intelligence && got.mind == want.mind && got.piety == want.piety), "installed attributes should come from the bounded allocation");
    BAHAMUT_REQUIRE(got.attack == want.attack, "installed attack should come from the bounded allocation");

    std::vector<bahamut::protocol::SubPacket> sends;
    BAHAMUT_REQUIRE(runtime.AppendPlayerStatProperties(sends, live.id), "stat block should serialize");
    // The HP/MP/TP state packet comes first; the attributes ride a later packet.
    const bahamut::protocol::SubPacket* attributePacket = nullptr;
    for (const bahamut::protocol::SubPacket& packet : sends)
    {
        if (FindProperty(packet, "charaWork.battleTemp.generalParameter[3]").has_value())
        {
            attributePacket = &packet;
            break;
        }
    }
    BAHAMUT_REQUIRE(attributePacket != nullptr, "stat block should emit an attribute packet");
    const std::array<std::uint16_t, 6> wire = { want.strength, want.vitality, want.dexterity, want.intelligence, want.mind, want.piety };
    for (std::size_t index = 0; index < wire.size(); ++index)
    {
        const std::optional<PropertyView> property =
            FindProperty(*attributePacket, "charaWork.battleTemp.generalParameter[" + std::to_string(3 + index) + "]");
        BAHAMUT_REQUIRE(property.has_value(), "stat block should carry each attribute");
        BAHAMUT_REQUIRE(ReadUInt16At(attributePacket->payload, property->valueOffset) == wire[index], "serialized attribute should come from the bounded allocation");
    }

    BAHAMUT_REQUIRE((session->strength == want.strength && session->vitality == want.vitality && session->dexterity == want.dexterity && session->intelligence == want.intelligence && session->mind == want.mind && session->piety == want.piety), "combat attributes should come from the bounded allocation");
    BAHAMUT_REQUIRE(session->attack == want.attack, "combat attack should come from the bounded allocation");
}

static void SeedLoadedAllocation(
    bahamut::tests::harness::CharacterInterfaceDatabase& db,
    const bahamut::map::CharacterAttributeAllocation&    allocation)
{
    db.onSelect(
        std::string(bahamut::map::kGetCharacterAttributeAllocationSql),
        { "strength_spent", "vitality_spent", "dexterity_spent", "intelligence_spent", "mind_spent", "piety_spent" },
        { Row{ std::to_string(allocation.strength),
               std::to_string(allocation.vitality),
               std::to_string(allocation.dexterity),
               std::to_string(allocation.intelligence),
               std::to_string(allocation.mind),
               std::to_string(allocation.piety) } });
}

// The GM level change must bound the allocation before it rebuilds stats.
static void CheckGmLevelChangeBoundsAllocationBeforeProjection(
    std::uint16_t                                     newLevel,
    const bahamut::map::CharacterAttributeAllocation& spent,
    const bahamut::map::CharacterAttributeAllocation& expected,
    std::uint32_t                                     expectedBudget)
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry({ 23001 });
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.eventHookExecuted = true;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetLevelGrowth(MakeTestLevelGrowth());
    PrimeLoggedInRuntime(runtime);

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "allocation clamp session should exist");
    session->character->classLevels.thm           = 50;
    session->character->parameters.mainSkillLevel = 50;
    session->character->attributeAllocation       = spent;

    bahamut::map::MapLuaRuntimeAction level;
    level.kind                     = bahamut::map::MapLuaRuntimeActionKind::WorldManagerSetPlayerLevel;
    level.actorId                  = 0x100;
    level.playerLevel              = newLevel;
    luaRuntime.eventRuntimeActions = { level };

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x100, kEventOwnerActorId, 0x400, 0x500, 2, "moderate", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "allocation clamp event packet should build");
    bahamut::map::MapRuntimeResult result = ProcessClientPacket(runtime, *eventStart);
    BAHAMUT_REQUIRE(result.Succeeded(), "allocation clamp level change should process");

    CheckProjectionFollowsBoundedAllocation(runtime, expected, expectedBudget);
}

TEST_CASE("Map runtime GM level change bounds allocation before stats", "[map][map-runtime-session]")
{
    bahamut::map::CharacterAttributeAllocation spent;
    spent.strength     = 20;
    spent.intelligence = 20;
    // Level 10 allows a cap of 3 per attribute and a budget of 5. The cap
    // leaves STR3/INT3, and the budget trim then takes the first of the
    // equal largest stats, STR, so the bounded allocation is STR2/INT3.
    bahamut::map::CharacterAttributeAllocation expected;
    expected.strength     = 2;
    expected.intelligence = 3;
    CheckGmLevelChangeBoundsAllocationBeforeProjection(10, spent, expected, 5);
}

TEST_CASE("Map runtime GM level change below ten clears allocation before stats", "[map][map-runtime-session]")
{
    bahamut::map::CharacterAttributeAllocation spent;
    spent.strength     = 5;
    spent.intelligence = 5;
    // Levels below 10 have no allocation policy, so no spent points apply.
    CheckGmLevelChangeBoundsAllocationBeforeProjection(9, spent, {}, 0);
}

TEST_CASE("Map runtime main hand class switch bounds loaded allocation before stats", "[map][map-runtime-session]")
{
    // Gladiator 30 allows STR13; the switch target, Thaumaturge 10, allows STR3.
    bahamut::map::CharacterAttributeAllocation loaded;
    loaded.strength = 20;

    bahamut::map::CharacterCore character = MakeCharacterWithItemPackage();
    character.parameters.mainSkill        = bahamut::ClassId::Gla;
    character.parameters.mainSkillLevel   = 30;
    character.classLevels.gla             = 30;
    character.classLevels.thm             = 10;
    character.playTime                    = 1;
    character.hotbar.classId              = bahamut::ClassId::Gla;
    character.activeEquipment.classId     = bahamut::ClassId::Gla;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    SeedLoadedAllocation(characterInterface.db, loaded);

    bahamut::map::MapLuaItemEntry weapon;
    weapon.itemId             = 6001;
    weapon.name               = "Test Staff";
    weapon.category           = "Staff";
    weapon.maxStack           = 1;
    weapon.mainSkill          = static_cast<std::uint8_t>(bahamut::ClassId::Thm);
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

    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ 23001 });
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.eventHookExecuted = true;
    luaRuntime.itemData          = weapon;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetLevelGrowth(MakeTestLevelGrowth());
    PrimeLoggedInRuntime(runtime);

    bahamut::map::CharacterAttributeAllocation gladiator;
    gladiator.strength = 13;
    CheckProjectionFollowsBoundedAllocation(runtime, gladiator, 25);

    bahamut::map::MapLuaRuntimeAction equip;
    equip.kind                     = bahamut::map::MapLuaRuntimeActionKind::PlayerChangeEquipment;
    equip.inventorySlot            = 0;
    equip.hasSourceItem            = true;
    equip.sourceItemPackageId      = bahamut::map::kCharacterItemPackageNormal;
    equip.sourceItemSlot           = 0;
    luaRuntime.eventRuntimeActions = { equip };

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x100, kEventOwnerActorId, 0x400, 0x500, 2, "moderate", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "class switch event packet should build");
    bahamut::map::MapRuntimeResult result = ProcessClientPacket(runtime, *eventStart);
    BAHAMUT_REQUIRE(result.Succeeded(), "main-hand class switch should process");

    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->parameters.mainSkill == bahamut::ClassId::Thm), "main-hand weapon should switch the class to Thaumaturge");
    bahamut::map::CharacterAttributeAllocation thaumaturge;
    thaumaturge.strength = 3;
    CheckProjectionFollowsBoundedAllocation(runtime, thaumaturge, 5);
}

TEST_CASE("Map runtime login below ten clears loaded allocation before stats", "[map][map-runtime-session]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.parameters.mainSkillLevel   = 9;
    character.classLevels.thm             = 9;
    bahamut::map::CharacterAttributeAllocation loaded;
    loaded.strength     = 5;
    loaded.intelligence = 5;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    SeedLoadedAllocation(characterInterface.db, loaded);

    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry({ 23001 });
    FakeMapLuaRuntime              luaRuntime;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetLevelGrowth(MakeTestLevelGrowth());
    PrimeLoggedInRuntime(runtime);

    // Levels below 10 have no allocation policy, so no spent points apply.
    CheckProjectionFollowsBoundedAllocation(runtime, {}, 0);
}

TEST_CASE("Map runtime moderation actions route and persist across sessions", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry({ 23001, 177 });
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.eventHookExecuted = true;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);
    PrimeSecondSession(characterInterface.db, runtime, 0x200);

    // Page the target's exp group once so the rewind below has a cursor to move.
    std::optional<bahamut::protocol::SubPacket> expRequest =
        BuildActorWorkUpdatePacket(0x200, 0x200, "charaWork/exp");
    BAHAMUT_REQUIRE(expRequest.has_value(), "exp paging request should build");
    bahamut::map::MapRuntimeResult expResult = ProcessClientPacket(runtime, *expRequest);
    static_cast<void>(runtime.DrainPendingSessionSends(0x200));
    const bahamut::map::MapSession* pagedTarget = runtime.Sessions().GetSession(0x200);
    BAHAMUT_REQUIRE(expResult.Succeeded(), "exp paging request should process");
    BAHAMUT_REQUIRE((pagedTarget != nullptr && pagedTarget->charaExperienceStep == 0 && pagedTarget->charaExperiencePosition == bahamut::map::kCharaExperienceChunkSize), "exp paging request should advance the target's paging cursor");

    bahamut::map::MapLuaRuntimeAction jail;
    jail.kind    = bahamut::map::MapLuaRuntimeActionKind::WorldManagerJailPlayer;
    jail.actorId = 0x200;
    bahamut::map::MapLuaRuntimeAction level;
    level.kind        = bahamut::map::MapLuaRuntimeActionKind::WorldManagerSetPlayerLevel;
    level.actorId     = 0x200;
    level.playerLevel = 42;
    bahamut::map::MapLuaRuntimeAction immortal;
    immortal.kind                  = bahamut::map::MapLuaRuntimeActionKind::WorldManagerToggleImmortal;
    immortal.actorId               = 0x200;
    luaRuntime.eventRuntimeActions = { jail, level, immortal };

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x100, kEventOwnerActorId, 0x400, 0x500, 2, "moderate", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "moderation event packet should build");
    bahamut::map::MapRuntimeResult result = ProcessClientPacket(runtime, *eventStart);
    bahamut::map::MapSession*      target = runtime.Sessions().GetSession(0x200);
    {
        INFO("moderation result error=" << static_cast<int>(result.error)
                                        << " (" << bahamut::map::ToString(result.error) << ")"
                                        << " events=" << result.events.size()
                                        << " lua=" << static_cast<int>(result.luaRuntimeStatus.error)
                                        << " message=" << result.luaRuntimeStatus.message);
        BAHAMUT_REQUIRE(result.Succeeded(), "moderation actions should process");
    }
    BAHAMUT_REQUIRE((target != nullptr && target->character.has_value()), "moderation target should remain connected");
    const std::vector<bahamut::protocol::SubPacket> routed            = runtime.DrainPendingSessionSends(0x200);
    const bool                                      allRoutedToTarget = std::all_of(
        routed.begin(), routed.end(), [](const bahamut::protocol::SubPacket& packet)
        {
            return packet.header.targetId == 0x200;
        });
    const bool callerDidNotReceiveTargetPackets = std::all_of(
        result.clientSends.begin(), result.clientSends.end(), [](const bahamut::protocol::SubPacket& packet)
        {
            return packet.header.targetId != 0x200;
        });
    const bool hasSetLevelProperty = std::any_of(
        routed.begin(), routed.end(), [](const bahamut::protocol::SubPacket& packet)
        {
            return HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorProperty);
        });
    // A level change pushes the C# pairing on stateForAll (the indexed
    // skillLevel scalar plus state_mainSkillLevel) and re-pushes the whole
    // charaWork/exp group behind it.
    const bahamut::protocol::SubPacket*              levelStatePacket = nullptr;
    const bahamut::protocol::SubPacket*              skillPointPacket = nullptr;
    std::vector<const bahamut::protocol::SubPacket*> expPages;
    for (const bahamut::protocol::SubPacket& packet : routed)
    {
        if (!HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorProperty))
        {
            continue;
        }
        if (FindProperty(packet, "charaWork.battleSave.skillLevel").has_value() ||
            FindProperty(packet, "charaWork.battleSave.skillLevelCap").has_value())
        {
            expPages.push_back(&packet);
        }
        else if (FindProperty(packet, "charaWork.parameterSave.state_mainSkillLevel").has_value())
        {
            levelStatePacket = &packet;
        }
        else if (FindProperty(packet, "charaWork.battleSave.skillPoint[21]").has_value())
        {
            skillPointPacket = &packet;
        }
    }
    const std::optional<PropertyView> mainSkillLevel =
        levelStatePacket != nullptr
            ? FindProperty(*levelStatePacket, "charaWork.parameterSave.state_mainSkillLevel")
            : std::nullopt;
    const std::optional<PropertyView> scalarSkillLevel =
        levelStatePacket != nullptr
            ? FindProperty(*levelStatePacket, "charaWork.battleSave.skillLevel[21]")
            : std::nullopt;
    const std::optional<PropertyView> skillPoint =
        skillPointPacket != nullptr
            ? FindProperty(*skillPointPacket, "charaWork.battleSave.skillPoint[21]")
            : std::nullopt;
    // Level 42 is four fifths of the way from base 9 at level 38 to base 10 at level 43.
    const auto potencialPackets = std::count_if(
        routed.begin(), routed.end(), [](const bahamut::protocol::SubPacket& packet)
        {
            const std::optional<PropertyView> potencial = FindProperty(packet, "charaWork.battleSave.potencial");
            return potencial.has_value() &&
                   PayloadMatchesString(packet, potencial->valueOffset + potencial->size + 1, "charaWork/potencial") &&
                   ReadUInt32At(packet.payload, potencial->valueOffset) == std::bit_cast<std::uint32_t>(9.8F);
        });
    // Byte 2 * (classId - 1) of the first page is THM's slot in the skillLevel array.
    constexpr std::size_t            kThmLevelOffset     = 6 + 2 * 21;
    const std::optional<std::size_t> enabledMessageIndex = FindOpcodeIndex(
        result.clientSends,
        bahamut::protocol::MapServerOpcode::SendMessage);
    BAHAMUT_REQUIRE((allRoutedToTarget && !routed.empty()), "jail and property packets should queue to target");
    BAHAMUT_REQUIRE(hasSetLevelProperty, "setplayerlevel should route a property packet to the target");
    BAHAMUT_REQUIRE(callerDidNotReceiveTargetPackets, "target packets should not be sent to caller");
    BAHAMUT_REQUIRE(enabledMessageIndex.has_value(), "immortal should confirm the enabled state to the caller");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.clientSends[*enabledMessageIndex], 0, "[immortal] "), "immortal enabled confirmation should use the command sender");
    BAHAMUT_REQUIRE(PayloadMatchesString(result.clientSends[*enabledMessageIndex], bahamut::protocol::map::kSendMessageTextOffset, "Immortality enabled for Aldric."), "immortal should report the enabled state and resolved target");
    BAHAMUT_REQUIRE((target->character->currentZoneId == 177 && target->character->destinationZoneId == 0), "jail should complete the target transfer to zone 177");
    BAHAMUT_REQUIRE((target->character->jailOrigin.has_value() && target->character->jailOrigin->zoneId == 23001), "jail should preserve exact origin");
    BAHAMUT_REQUIRE(target->character->parameters.mainSkillLevel == 42, "setplayerlevel should update target active class");
    BAHAMUT_REQUIRE(target->character->classLevels.thm == 42, "setplayerlevel should update target class level");
    BAHAMUT_REQUIRE((!target->actorModifiers.empty() && target->actorModifiers.back().modifierId == 114 && target->actorModifiers.back().value != 0), "immortal should enable modifier 114");
    BAHAMUT_REQUIRE(characterInterface.db.callsMatching(bahamut::map::kSaveCharacterJailSql).size() == 1, "jail should persist one origin row");
    BAHAMUT_REQUIRE(characterInterface.db.callsMatching(bahamut::map::kSaveCharacterClassLevelsSql).size() == 1, "setplayerlevel should persist class levels");
    BAHAMUT_REQUIRE(characterInterface.db.callsMatching(bahamut::map::kSavePlayerClassJobSql).empty(), "setplayerlevel should not persist a derived active level snapshot");
    BAHAMUT_REQUIRE((mainSkillLevel.has_value() && ReadUInt16At(levelStatePacket->payload, mainSkillLevel->valueOffset) == 42), "setplayerlevel stateForAll should carry the new state_mainSkillLevel");
    BAHAMUT_REQUIRE((mainSkillLevel.has_value() && PayloadMatchesString(*levelStatePacket, mainSkillLevel->valueOffset + mainSkillLevel->size + 1, "charaWork/stateForAll")), "setplayerlevel level property should target charaWork/stateForAll");
    BAHAMUT_REQUIRE((scalarSkillLevel.has_value() && ReadUInt16At(levelStatePacket->payload, scalarSkillLevel->valueOffset) == 42), "setplayerlevel should send the scalar skillLevel C# pairs with state_mainSkillLevel");
    BAHAMUT_REQUIRE(potencialPackets >= 1, "setplayerlevel should resend potencial for the new level");
    BAHAMUT_REQUIRE(expPages.size() == bahamut::map::kCharaExperiencePageCount, "setplayerlevel should re-push the whole charaWork/exp group");
    BAHAMUT_REQUIRE((!expPages.empty() && ReadUInt16At(expPages[0]->payload, kThmLevelOffset) == 42), "setplayerlevel exp group should carry the new level in the class slot");
    BAHAMUT_REQUIRE((skillPoint.has_value() && ReadUInt32At(skillPointPacket->payload, skillPoint->valueOffset) == 0), "setplayerlevel should zero the class experience the bar draws");
    BAHAMUT_REQUIRE((skillPoint.has_value() && PayloadMatchesString(*skillPointPacket, skillPoint->valueOffset + skillPoint->size + 1, "charaWork/battleStateForSelf")), "setplayerlevel skillPoint should target charaWork/battleStateForSelf");
    BAHAMUT_REQUIRE((SavedClassExperienceCalls(characterInterface.db).size() == 1 && SavedClassExperienceCalls(characterInterface.db)[0].thm == 0), "setplayerlevel should persist the zeroed class experience");
    BAHAMUT_REQUIRE((target->charaExperienceStep == 0 && target->charaExperiencePosition == 0), "setplayerlevel should rewind the client's exp paging cursor");

    luaRuntime.eventRuntimeActions                        = { immortal };
    bahamut::map::MapRuntimeResult mortalResult           = ProcessClientPacket(runtime, *eventStart);
    target                                                = runtime.Sessions().GetSession(0x200);
    const std::optional<std::size_t> disabledMessageIndex = FindOpcodeIndex(
        mortalResult.clientSends,
        bahamut::protocol::MapServerOpcode::SendMessage);
    BAHAMUT_REQUIRE(mortalResult.Succeeded(), "second immortal action should process");
    BAHAMUT_REQUIRE(disabledMessageIndex.has_value(), "immortal should confirm the disabled state to the caller");
    BAHAMUT_REQUIRE(PayloadMatchesString(mortalResult.clientSends[*disabledMessageIndex], bahamut::protocol::map::kSendMessageTextOffset, "Immortality disabled for Aldric."), "immortal should report the disabled state and resolved target");
    BAHAMUT_REQUIRE((target != nullptr && target->actorModifiers.empty()), "second immortal action should remove modifier 114");

    luaRuntime.eventRuntimeActions = {};
    bahamut::map::MapLuaRuntimeAction pardon;
    pardon.kind                                                  = bahamut::map::MapLuaRuntimeActionKind::WorldManagerPardonPlayer;
    pardon.actorId                                               = 0x200;
    luaRuntime.eventRuntimeActions                               = { pardon };
    bahamut::map::MapRuntimeResult pardonResult                  = ProcessClientPacket(runtime, *eventStart);
    target                                                       = runtime.Sessions().GetSession(0x200);
    const std::vector<bahamut::protocol::SubPacket> pardonRouted = runtime.DrainPendingSessionSends(0x200);
    BAHAMUT_REQUIRE(pardonResult.Succeeded(), "pardon should process after jail");
    BAHAMUT_REQUIRE((target != nullptr && target->character.has_value() && target->character->currentZoneId == 23001 && target->character->destinationZoneId == 0), "pardon should restore exact origin zone");
    BAHAMUT_REQUIRE((target != nullptr && !target->character->jailOrigin.has_value()), "pardon should clear in-memory jail origin");
    BAHAMUT_REQUIRE(characterInterface.db.callsMatching(bahamut::map::kDeleteCharacterJailSql).size() == 1, "pardon should delete the saved jail row");
    BAHAMUT_REQUIRE((!pardonRouted.empty() && std::all_of(pardonRouted.begin(), pardonRouted.end(), [](const bahamut::protocol::SubPacket& packet)
                                                          {
                                                              return packet.header.targetId == 0x200;
                                                          })),
                    "pardon packets should queue only to the target");
    BAHAMUT_REQUIRE(std::all_of(pardonResult.clientSends.begin(), pardonResult.clientSends.end(), [](const bahamut::protocol::SubPacket& packet)
                                {
                                    return packet.header.targetId != 0x200;
                                }),
                    "pardon packets should not be sent to caller");
}

TEST_CASE("Map runtime jail state forces login to jail", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    characterInterface.db.onSelect(
        std::string(bahamut::map::kGetCharacterJailSql),
        { "zone_id", "position_x", "position_y", "position_z", "rotation", "spawn_type", "private_area", "private_area_type" },
        { Row{ static_cast<std::int64_t>(23001), 10.0, 20.0, 30.0, 1.0, static_cast<std::int64_t>(2), Cell{}, static_cast<std::int64_t>(0) } });
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry({ 23001, 177 });
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    bahamut::map::MapRuntimeResult result =
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true });
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(result.Succeeded(), "jailed session begin should succeed");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "jailed session begin should keep the character");
    BAHAMUT_REQUIRE((session != nullptr && session->zoneId == 177 && session->character->EffectiveZoneId() == 177), "saved jail state should force login routing to zone 177");
    BAHAMUT_REQUIRE((session != nullptr && session->character->jailOrigin.has_value() && session->character->jailOrigin->zoneId == 23001), "saved jail state should preserve the pardon origin");
}

TEST_CASE("Map runtime jail load failure rejects session begin", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    characterInterface.db.onFailure(std::string(bahamut::map::kGetCharacterJailSql), 0);
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry({ 23001, 177 });
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    bahamut::map::MapRuntimeResult result =
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true });
    BAHAMUT_REQUIRE(!result.Succeeded(), "jail query failure should reject session begin");
    BAHAMUT_REQUIRE(runtime.Sessions().GetSession(0x100) == nullptr, "jail query failure should not admit a session");
}

TEST_CASE("Map runtime pardon delete failure returns target to jail", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    characterInterface.db.onFailure(std::string(bahamut::map::kDeleteCharacterJailSql), 0);
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ 23001, 177 });
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.eventHookExecuted = true;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);
    PrimeSecondSession(characterInterface.db, runtime, 0x200);

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x100, kEventOwnerActorId, 0x400, 0x500, 2, "pardon", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "pardon delete failure event packet should build");

    bahamut::map::MapLuaRuntimeAction jail;
    jail.kind                                 = bahamut::map::MapLuaRuntimeActionKind::WorldManagerJailPlayer;
    jail.actorId                              = 0x200;
    luaRuntime.eventRuntimeActions            = { jail };
    bahamut::map::MapRuntimeResult jailResult = ProcessClientPacket(runtime, *eventStart);
    BAHAMUT_REQUIRE(jailResult.Succeeded(), "pardon delete failure setup should jail the target");
    static_cast<void>(runtime.DrainPendingSessionSends(0x200));

    const bahamut::map::SameZoneMoveRuntimeResult priorMove =
        runtime.Movement().MovePlayerWithinZone(
            0x200,
            bahamut::map::CharacterPosition{ 70.000, 0.000, 0.000, 0.000 });
    BAHAMUT_REQUIRE(priorMove.Succeeded(), "pardon delete rollback should retain the pre-transfer position");
    const std::size_t positionCallsBeforePardon =
        SavedPositionCalls(characterInterface.db).size();
    // The pardon transfer save succeeds; the direct rollback save fails. The
    // subsequent flush must then retry the original pre-transfer snapshot.
    characterInterface.db.onUpdateOnce(
        std::string(bahamut::map::kSavePlayerPositionSql),
        1);
    characterInterface.db.onFailureOnce(
        std::string(bahamut::map::kSavePlayerPositionSql),
        1);

    bahamut::map::MapLuaRuntimeAction pardon;
    pardon.kind                                             = bahamut::map::MapLuaRuntimeActionKind::WorldManagerPardonPlayer;
    pardon.actorId                                          = 0x200;
    luaRuntime.eventRuntimeActions                          = { pardon };
    bahamut::map::MapRuntimeResult                  result  = ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapSession*                 session = runtime.Sessions().GetSession(0x200);
    const std::vector<bahamut::protocol::SubPacket> routed  = runtime.DrainPendingSessionSends(0x200);
    const std::size_t                               deleteCalls =
        characterInterface.db.callsMatching(bahamut::map::kDeleteCharacterJailSql).size();
    const bahamut::map::MapPositionFlushResult postRollbackFlush =
        runtime.Movement().FlushDirtyPositions();
    const std::vector<SavedPositionCall> positionCalls =
        SavedPositionCalls(characterInterface.db);
    const bool hasOriginSetMap = std::any_of(
        routed.begin(), routed.end(), [](const bahamut::protocol::SubPacket& packet)
        {
            return HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetMap) &&
                   ReadUInt32At(packet.payload, 0x04) == 23001;
        });
    BAHAMUT_REQUIRE(!result.Succeeded(), "pardon delete failure should fail the action");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->currentZoneId == 177 && session->character->jailOrigin.has_value()), "pardon delete failure should return the target to jail");
    BAHAMUT_REQUIRE(deleteCalls == 1, "pardon delete failure should attempt one saved delete");
    BAHAMUT_REQUIRE(routed.empty(), "pardon delete failure should leave the target send queue unchanged");
    BAHAMUT_REQUIRE(!hasOriginSetMap, "pardon delete failure should discard the failed pardon transfer packets");
    BAHAMUT_REQUIRE(postRollbackFlush.Succeeded(), "pardon delete rollback should retry the original dirty position");
    BAHAMUT_REQUIRE(positionCalls.size() == positionCallsBeforePardon + 3, "pardon delete rollback should account for transfer, rollback, and retry saves");
    BAHAMUT_REQUIRE((!positionCalls.empty() && positionCalls.back().positionX == 70.000), "pardon delete rollback retry should not persist the rejected destination");
}

TEST_CASE("Map runtime pardon delete failure retains clean rollback for retry", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    characterInterface.db.onFailure(std::string(bahamut::map::kDeleteCharacterJailSql), 0);
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ 23001, 177 });
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.eventHookExecuted = true;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);
    PrimeSecondSession(characterInterface.db, runtime, 0x200);

    const std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x100, kEventOwnerActorId, 0x400, 0x500, 2, "pardon", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "clean pardon rollback event packet should build");

    bahamut::map::MapLuaRuntimeAction jail;
    jail.kind                      = bahamut::map::MapLuaRuntimeActionKind::WorldManagerJailPlayer;
    jail.actorId                   = 0x200;
    luaRuntime.eventRuntimeActions = { jail };
    BAHAMUT_REQUIRE(ProcessClientPacket(runtime, *eventStart).Succeeded(), "clean pardon rollback setup should jail the target");
    static_cast<void>(runtime.DrainPendingSessionSends(0x200));

    const std::size_t positionCallsBeforePardon =
        SavedPositionCalls(characterInterface.db).size();
    characterInterface.db.onUpdateOnce(
        std::string(bahamut::map::kSavePlayerPositionSql),
        1);
    characterInterface.db.onFailureOnce(
        std::string(bahamut::map::kSavePlayerPositionSql),
        1);

    bahamut::map::MapLuaRuntimeAction pardon;
    pardon.kind                                        = bahamut::map::MapLuaRuntimeActionKind::WorldManagerPardonPlayer;
    pardon.actorId                                     = 0x200;
    luaRuntime.eventRuntimeActions                     = { pardon };
    const bahamut::map::MapRuntimeResult       result  = ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapSession*            session = runtime.Sessions().GetSession(0x200);
    const bahamut::map::MapPositionFlushResult retry   = runtime.Movement().FlushDirtyPositions();
    const std::vector<SavedPositionCall>       positionCalls =
        SavedPositionCalls(characterInterface.db);

    BAHAMUT_REQUIRE(!result.Succeeded(), "clean pardon rollback should report the jail deletion failure");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->currentZoneId == 177 && session->character->jailOrigin.has_value()), "clean pardon rollback should restore the jailed session");
    BAHAMUT_REQUIRE(retry.Succeeded(), "clean pardon rollback should retain the failed position for retry");
    BAHAMUT_REQUIRE(positionCalls.size() == positionCallsBeforePardon + 3, "clean pardon rollback should attempt transfer, rollback, and retry saves");
    BAHAMUT_REQUIRE((!positionCalls.empty() && positionCalls.back().currentZoneId == 177 && positionCalls.back().destinationZoneId == 0), "clean pardon rollback retry should persist the jail position");
}

TEST_CASE("Map runtime pardon transfer failure restores target", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry({ 23001, 177 });
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.eventHookExecuted = true;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);
    PrimeSecondSession(characterInterface.db, runtime, 0x200);

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x100, kEventOwnerActorId, 0x400, 0x500, 2, "pardon", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "pardon transfer failure event packet should build");

    bahamut::map::MapLuaRuntimeAction jail;
    jail.kind                                 = bahamut::map::MapLuaRuntimeActionKind::WorldManagerJailPlayer;
    jail.actorId                              = 0x200;
    luaRuntime.eventRuntimeActions            = { jail };
    bahamut::map::MapRuntimeResult jailResult = ProcessClientPacket(runtime, *eventStart);
    BAHAMUT_REQUIRE(jailResult.Succeeded(), "pardon transfer failure setup should jail the target");
    static_cast<void>(runtime.DrainPendingSessionSends(0x200));

    const bahamut::map::SameZoneMoveRuntimeResult priorMove =
        runtime.Movement().MovePlayerWithinZone(0x200, bahamut::map::CharacterPosition{ 70.000, 0.000, 0.000, 0.000 });
    BAHAMUT_REQUIRE(priorMove.Succeeded(), "pardon transfer failure should stage the jailed position before rollback");

    const std::size_t saveCallIndex =
        characterInterface.db.callsMatching(bahamut::map::kSavePlayerPositionSql).size();
    characterInterface.db.onFailure(
        std::string(bahamut::map::kSavePlayerPositionSql),
        static_cast<unsigned int>(saveCallIndex));
    bahamut::map::MapLuaRuntimeAction pardon;
    pardon.kind                           = bahamut::map::MapLuaRuntimeActionKind::WorldManagerPardonPlayer;
    pardon.actorId                        = 0x200;
    luaRuntime.eventRuntimeActions        = { pardon };
    bahamut::map::MapRuntimeResult result = ProcessClientPacket(runtime, *eventStart);

    const bahamut::map::MapSession*                 session = runtime.Sessions().GetSession(0x200);
    const std::vector<bahamut::protocol::SubPacket> routed  = runtime.DrainPendingSessionSends(0x200);
    const bahamut::map::MapPositionFlushResult      postRollbackFlush =
        runtime.Movement().FlushDirtyPositions();
    const std::vector<SavedPositionCall> positionCalls = SavedPositionCalls(characterInterface.db);
    BAHAMUT_REQUIRE(!result.Succeeded(), "pardon transfer persistence failure should fail the action");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->currentZoneId == 177 && session->character->jailOrigin.has_value()), "pardon transfer persistence failure should leave the target jailed");
    BAHAMUT_REQUIRE(routed.empty(), "pardon transfer persistence failure should discard target transfer packets");
    BAHAMUT_REQUIRE(characterInterface.db.callsMatching(bahamut::map::kDeleteCharacterJailSql).empty(), "pardon transfer persistence failure should preserve saved jail state");
    BAHAMUT_REQUIRE(!postRollbackFlush.Succeeded(), "pardon transfer rollback should retain the original failed position");
    BAHAMUT_REQUIRE((!positionCalls.empty() && positionCalls.back().positionX == 70.000), "pardon transfer rollback flush should not persist the rejected destination");
}

TEST_CASE("Map runtime pardon rejects unknown origin zone", "[map][map-runtime-session]")
{
    bahamut::map::CharacterCore character = MakeCharacter(177);
    character.jailOrigin                  = bahamut::map::CharacterJailOrigin{ 99999, {}, 2, std::nullopt, 0 };
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry({ 177 });
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.eventHookExecuted = true;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);

    bahamut::map::MapLuaRuntimeAction pardon;
    pardon.kind                    = bahamut::map::MapLuaRuntimeActionKind::WorldManagerPardonPlayer;
    pardon.actorId                 = 0x100;
    luaRuntime.eventRuntimeActions = { pardon };
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x100, kEventOwnerActorId, 0x400, 0x500, 2, "pardon", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "unknown-origin pardon event packet should build");

    bahamut::map::MapRuntimeResult  result  = ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(!result.Succeeded(), "pardon should reject an unknown origin zone");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->currentZoneId == 177 && session->character->jailOrigin.has_value()), "unknown-origin pardon should leave the target jailed");
    BAHAMUT_REQUIRE(characterInterface.db.callsMatching(bahamut::map::kDeleteCharacterJailSql).empty(), "unknown-origin pardon should not delete saved jail state");
}

TEST_CASE("Map runtime jail database failure does not transfer", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    characterInterface.db.onFailure(std::string(bahamut::map::kSaveCharacterJailSql), 0);
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ 23001, 177 });
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.eventHookExecuted = true;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);
    bahamut::map::MapLuaRuntimeAction jail;
    jail.kind                      = bahamut::map::MapLuaRuntimeActionKind::WorldManagerJailPlayer;
    jail.actorId                   = 0x100;
    luaRuntime.eventRuntimeActions = { jail };
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x100, kEventOwnerActorId, 0x400, 0x500, 2, "moderate", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "jail failure event packet should build");
    bahamut::map::MapRuntimeResult  result  = ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(!result.Succeeded(), "jail save failure should fail action");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->destinationZoneId == 0 && !session->character->jailOrigin.has_value()), "jail save failure should not transfer or mutate target");
    BAHAMUT_REQUIRE(characterInterface.db.callsMatching(bahamut::map::kSaveCharacterJailSql).size() == 1, "jail save failure should issue one persistence attempt");
}

TEST_CASE("Map runtime jail transfer failure restores target", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry({ 23001, 177 });
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.eventHookExecuted = true;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);
    const bahamut::map::SameZoneMoveRuntimeResult priorMove =
        runtime.Movement().MovePlayerWithinZone(0x100, bahamut::map::CharacterPosition{ 70.000, 0.000, 0.000, 0.000 });
    BAHAMUT_REQUIRE(priorMove.Succeeded(), "jail transfer failure should stage the original position before rollback");
    characterInterface.db.onFailure(std::string(bahamut::map::kSavePlayerPositionSql), 0);

    bahamut::map::MapLuaRuntimeAction jail;
    jail.kind                      = bahamut::map::MapLuaRuntimeActionKind::WorldManagerJailPlayer;
    jail.actorId                   = 0x100;
    luaRuntime.eventRuntimeActions = { jail };
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x100, kEventOwnerActorId, 0x400, 0x500, 2, "jail", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "jail transfer failure event packet should build");

    bahamut::map::MapRuntimeResult  result  = ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    const bahamut::map::MapPlayer*  player  = runtime.Players().GetPlayer(0x100);
    const std::size_t               jailSaveCalls =
        characterInterface.db.callsMatching(bahamut::map::kSaveCharacterJailSql).size();
    const std::size_t jailDeleteCalls =
        characterInterface.db.callsMatching(bahamut::map::kDeleteCharacterJailSql).size();
    const bahamut::map::MapPositionFlushResult postRollbackFlush =
        runtime.Movement().FlushDirtyPositions();
    const std::vector<SavedPositionCall> positionCalls = SavedPositionCalls(characterInterface.db);
    BAHAMUT_REQUIRE(!result.Succeeded(), "jail transfer persistence failure should fail the action");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->currentZoneId == 23001 && session->character->destinationZoneId == 0 && !session->character->jailOrigin.has_value()), "jail transfer failure should restore the character");
    BAHAMUT_REQUIRE((player != nullptr && player->zoneId == 23001), "jail transfer failure should restore the player registry");
    BAHAMUT_REQUIRE((jailSaveCalls == 1 && jailDeleteCalls == 1), "jail transfer failure should remove its saved origin row");
    BAHAMUT_REQUIRE(!postRollbackFlush.Succeeded(), "jail rollback should retain the original failed position");
    BAHAMUT_REQUIRE((!positionCalls.empty() && positionCalls.back().positionX == 70.000), "jail rollback flush should not persist the rejected destination");
}

TEST_CASE("Map runtime jail rejects private area target", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry({ 23001, 177 });
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.eventHookExecuted = true;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);
    bahamut::map::MapSession* session      = runtime.Sessions().GetSession(0x100);
    session->character->currentPrivateArea = "innRoom";

    bahamut::map::MapLuaRuntimeAction jail;
    jail.kind                      = bahamut::map::MapLuaRuntimeActionKind::WorldManagerJailPlayer;
    jail.actorId                   = 0x100;
    luaRuntime.eventRuntimeActions = { jail };
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x100, kEventOwnerActorId, 0x400, 0x500, 2, "jail", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "private-area jail event packet should build");

    bahamut::map::MapRuntimeResult result = ProcessClientPacket(runtime, *eventStart);
    BAHAMUT_REQUIRE(!result.Succeeded(), "jail should reject a private-area target");
    BAHAMUT_REQUIRE((session->character->currentZoneId == 23001 && session->character->currentPrivateArea == "innRoom" && !session->character->jailOrigin.has_value()), "private-area rejection should preserve target state");
    BAHAMUT_REQUIRE(characterInterface.db.callsMatching(bahamut::map::kSaveCharacterJailSql).empty(), "private-area rejection should not persist jail state");
}

TEST_CASE("Map runtime set player level failure restores memory", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    characterInterface.db.onFailure(std::string(bahamut::map::kSaveCharacterClassLevelsSql), 0);
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ 23001 });
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.eventHookExecuted = true;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);
    bahamut::map::MapLuaRuntimeAction level;
    level.kind                     = bahamut::map::MapLuaRuntimeActionKind::WorldManagerSetPlayerLevel;
    level.actorId                  = 0x100;
    level.playerLevel              = 42;
    luaRuntime.eventRuntimeActions = { level };
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x100, kEventOwnerActorId, 0x400, 0x500, 2, "moderate", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "setplayerlevel failure event packet should build");
    bahamut::map::MapRuntimeResult  result  = ProcessClientPacket(runtime, *eventStart);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(!result.Succeeded(), "setplayerlevel persistence failure should fail action");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->parameters.mainSkillLevel == 17 && session->character->classLevels.thm == 17), "setplayerlevel persistence failure should restore memory");
    BAHAMUT_REQUIRE(runtime.DrainPendingSessionSends(0x100).empty(), "setplayerlevel persistence failure should not queue property packets");
}

TEST_CASE("Map runtime set player level waits for lost save reply", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry({ 23001 });
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.eventHookExecuted = true;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    session->airshipInventoryStatus = bahamut::map::AirshipInventoryStatus::CacheResyncRequired;

    bahamut::map::MapLuaRuntimeAction level;
    level.kind                     = bahamut::map::MapLuaRuntimeActionKind::WorldManagerSetPlayerLevel;
    level.actorId                  = 0x100;
    level.playerLevel              = 42;
    luaRuntime.eventRuntimeActions = { level };
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x100, kEventOwnerActorId, 0x400, 0x500, 2, "moderate", { 0x0F });
    REQUIRE(eventStart.has_value());
    const bahamut::map::MapRuntimeResult result = ProcessClientPacket(runtime, *eventStart);
    CHECK_FALSE(result.Succeeded());
    CHECK(result.luaRuntimeStatus.message == "airship inventory outcome unknown");
    CHECK(session->character->classLevels.thm == 17);
}

TEST_CASE("Map runtime routes authenticated local chat", "[map][map-runtime-session]")
{
    constexpr std::uint32_t kSender = 0x100;
    constexpr std::uint32_t kNear   = 0x200;
    constexpr std::uint32_t kFar    = 0x300;

    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(MakeCharacter()));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry({ 23001 });
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);
    {
        INFO("chat sender should log in");
        PrimeLoggedInRuntime(runtime);
    }
    {
        INFO("near chat recipient should log in");
        PrimeSecondSession(characterFixtures, runtime, kNear);
    }
    {
        INFO("far chat recipient should log in");
        PrimeSecondSession(characterFixtures, runtime, kFar);
    }

    bahamut::map::MapSession* sender = runtime.Sessions().GetSession(kSender);
    bahamut::map::MapSession* near   = runtime.Sessions().GetSession(kNear);
    bahamut::map::MapSession* far    = runtime.Sessions().GetSession(kFar);
    BAHAMUT_REQUIRE((sender != nullptr && sender->character.has_value() && near != nullptr && near->character.has_value() && far != nullptr && far->character.has_value()), "chat sessions should retain characters");

    sender->zoneInComplete        = true;
    sender->updatesLocked         = false;
    near->zoneInComplete          = true;
    near->updatesLocked           = false;
    far->zoneInComplete           = true;
    far->updatesLocked            = false;
    sender->character->position.x = 0.000;
    near->character->position.x   = 10.000;
    far->character->position.x    = 1000.000;
    BAHAMUT_REQUIRE((runtime.Players().UpdatePlayerPosition(*sender).Succeeded() && runtime.Players().UpdatePlayerPosition(*near).Succeeded() && runtime.Players().UpdatePlayerPosition(*far).Succeeded()), "chat positions should update");

    static_cast<void>(runtime.DrainPendingSessionSends(kSender));
    static_cast<void>(runtime.DrainPendingSessionSends(kNear));
    static_cast<void>(runtime.DrainPendingSessionSends(kFar));

    const std::string                           utf8Message = "h\xC3\xA9llo";
    std::optional<bahamut::protocol::SubPacket> say         = BuildPlayerChatPacket(
        kSender, bahamut::protocol::map::kMessageTypeSay, utf8Message);
    BAHAMUT_REQUIRE(say.has_value(), "say packet should build");

    bahamut::map::MapRuntimeResult            sayResult = ProcessClientPacket(runtime, *say);
    std::vector<bahamut::protocol::SubPacket> nearSay =
        runtime.DrainPendingSessionSends(kNear);
    const bool sayRouted =
        nearSay.size() == 1 &&
        HasOpcode(nearSay[0], bahamut::protocol::MapServerOpcode::SendMessage) &&
        nearSay[0].header.sourceId == kSender &&
        ReadUInt32At(nearSay[0].payload, bahamut::protocol::map::kSendMessageTypeOffset) ==
            bahamut::protocol::map::kMessageTypeSay &&
        PayloadMatchesString(nearSay[0], 0, "Aldric") &&
        PayloadMatchesString(
            nearSay[0], bahamut::protocol::map::kSendMessageTextOffset, utf8Message);
    const bool sayIsolated = runtime.DrainPendingSessionSends(kFar).empty() &&
                             runtime.DrainPendingSessionSends(kSender).empty();

    std::optional<bahamut::protocol::SubPacket> shout = BuildPlayerChatPacket(
        kSender, bahamut::protocol::map::kMessageTypeShout, "zone wide");
    BAHAMUT_REQUIRE(shout.has_value(), "shout packet should build");
    bahamut::map::MapRuntimeResult shoutResult = ProcessClientPacket(runtime, *shout);
    const bool                     shoutRouted = runtime.DrainPendingSessionSends(kNear).size() == 1 &&
                                                 runtime.DrainPendingSessionSends(kFar).size() == 1 &&
                                                 runtime.DrainPendingSessionSends(kSender).empty();

    std::optional<bahamut::protocol::SubPacket> emote = BuildPlayerChatPacket(
        kSender, bahamut::protocol::map::kMessageTypeCustomEmote, "waves.");
    BAHAMUT_REQUIRE(emote.has_value(), "custom emote packet should build");
    bahamut::map::MapRuntimeResult            emoteResult = ProcessClientPacket(runtime, *emote);
    std::vector<bahamut::protocol::SubPacket> nearEmote =
        runtime.DrainPendingSessionSends(kNear);
    const bool emoteRouted =
        nearEmote.size() == 1 &&
        HasOpcode(nearEmote[0], bahamut::protocol::MapServerOpcode::SendMessage) &&
        nearEmote[0].header.sourceId == kSender &&
        ReadUInt32At(nearEmote[0].payload, bahamut::protocol::map::kSendMessageTypeOffset) ==
            bahamut::protocol::map::kMessageTypeCustomEmote &&
        PayloadMatchesString(nearEmote[0], 0, "Aldric") &&
        PayloadMatchesString(
            nearEmote[0], bahamut::protocol::map::kSendMessageTextOffset, "waves.");
    const bool emoteIsolated = runtime.DrainPendingSessionSends(kFar).empty() &&
                               runtime.DrainPendingSessionSends(kSender).empty();

    std::optional<bahamut::protocol::SubPacket> command = BuildPlayerChatPacket(
        kSender, bahamut::protocol::map::kMessageTypeSay, "!missing");
    BAHAMUT_REQUIRE(command.has_value(), "GM command packet should build");
    bahamut::map::MapRuntimeResult commandResult   = ProcessClientPacket(runtime, *command);
    const bool                     commandConsumed = commandResult.Succeeded() &&
                                                     commandResult.clientSends.size() == 1 &&
                                                     runtime.DrainPendingSessionSends(kNear).empty() &&
                                                     runtime.DrainPendingSessionSends(kFar).empty();

    BAHAMUT_REQUIRE(sayResult.Succeeded(), "say should process");
    BAHAMUT_REQUIRE(sayRouted, "say should use the authenticated sender and preserve UTF-8");
    BAHAMUT_REQUIRE(sayIsolated, "say should use authoritative AoI and avoid duplicate echo");
    BAHAMUT_REQUIRE((shoutResult.Succeeded() && shoutRouted), "shout should reach every other loaded session in the zone once");
    BAHAMUT_REQUIRE((emoteResult.Succeeded() && emoteRouted), "custom emote should reach a nearby session with its type and text");
    BAHAMUT_REQUIRE(emoteIsolated, "custom emote should use the say radius and avoid duplicate echo");
    BAHAMUT_REQUIRE(commandConsumed, "GM-prefixed chat should be consumed without broadcast");
}

TEST_CASE("Process session link dead broadcasts disconnecting icon", "[map][map-runtime-session]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(MakeCharacter()));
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

    const bahamut::map::MapSession* sessionA = runtime.Sessions().GetSession(kSessionA);
    BAHAMUT_REQUIRE((sessionA != nullptr && sessionA->character.has_value()), "session A should be populated");
    const std::uint32_t actorIdA = sessionA->ActorId();
    // Broadcast audiences skip sessions still loading; this observer is done.
    if (bahamut::map::MapSession* observer = runtime.Sessions().GetSession(kSessionB);
        observer != nullptr)
    {
        observer->zoneInComplete = true;
    }

    bahamut::map::MapRuntimeResult setResult =
        runtime.ProcessSessionLinkDead(bahamut::ipc::SessionLinkDead{ kSessionA, true });
    BAHAMUT_REQUIRE(setResult.error == bahamut::map::MapRuntimeError::None, "marking link-dead should process");

    const bool                                sessionAUntouched = !runtime.HasPendingSessionSends(kSessionA);
    std::vector<bahamut::protocol::SubPacket> observedByB       = runtime.DrainPendingSessionSends(kSessionB);

    const bool gotIcon =
        observedByB.size() == 1 &&
        HasOpcode(observedByB[0], bahamut::protocol::MapServerOpcode::SetActorIcon) &&
        observedByB[0].header.sourceId == actorIdA;
    const bool disconnectingCode =
        gotIcon && ReadUInt32At(observedByB[0].payload, 0x00) == bahamut::protocol::map::kSetActorIconDisconnecting;

    BAHAMUT_REQUIRE(sessionAUntouched, "the marked session's own bucket should never receive the icon");
    BAHAMUT_REQUIRE(gotIcon, "the observing session should receive a SetActorIcon packet for the marked actor");
    BAHAMUT_REQUIRE(disconnectingCode, "the icon code should be Disconnecting");
}

TEST_CASE("Process session link dead clears icon", "[map][map-runtime-session]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(MakeCharacter()));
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

    const bahamut::map::MapSession* sessionA = runtime.Sessions().GetSession(kSessionA);
    BAHAMUT_REQUIRE((sessionA != nullptr && sessionA->character.has_value()), "session A should be populated");
    const std::uint32_t actorIdA = sessionA->ActorId();
    // Broadcast audiences skip sessions still loading; this observer is done.
    if (bahamut::map::MapSession* observer = runtime.Sessions().GetSession(kSessionB);
        observer != nullptr)
    {
        observer->zoneInComplete = true;
    }

    static_cast<void>(runtime.ProcessSessionLinkDead(bahamut::ipc::SessionLinkDead{ kSessionA, true }));
    static_cast<void>(runtime.DrainPendingSessionSends(kSessionB));

    bahamut::map::MapRuntimeResult clearResult =
        runtime.ProcessSessionLinkDead(bahamut::ipc::SessionLinkDead{ kSessionA, false });
    BAHAMUT_REQUIRE(clearResult.error == bahamut::map::MapRuntimeError::None, "clearing link-dead should process");

    std::vector<bahamut::protocol::SubPacket> observedByB = runtime.DrainPendingSessionSends(kSessionB);
    const bool                                gotIcon =
        observedByB.size() == 1 &&
        HasOpcode(observedByB[0], bahamut::protocol::MapServerOpcode::SetActorIcon) &&
        observedByB[0].header.sourceId == actorIdA;
    const bool noneCode =
        gotIcon && ReadUInt32At(observedByB[0].payload, 0x00) == bahamut::protocol::map::kSetActorIconNone;

    BAHAMUT_REQUIRE(gotIcon, "the observing session should receive a SetActorIcon packet on clear");
    BAHAMUT_REQUIRE(noneCode, "the icon code should be None on clear");
}

TEST_CASE("Player search profile AFK status toggles away icon", "[map][map-runtime-session]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(MakeCharacter()));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry({ 23001 });
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    constexpr std::uint32_t kSessionA = 0x100;
    constexpr std::uint32_t kSessionB = 0x200;

    PrimeLoggedInRuntime(runtime);
    PrimeSecondSession(characterFixtures, runtime, kSessionB);

    const bahamut::map::MapSession* sessionA = runtime.Sessions().GetSession(kSessionA);
    BAHAMUT_REQUIRE((sessionA != nullptr && sessionA->character.has_value()), "session A should be populated");
    const std::uint32_t actorIdA = sessionA->ActorId();
    if (bahamut::map::MapSession* observer = runtime.Sessions().GetSession(kSessionB);
        observer != nullptr)
    {
        observer->zoneInComplete = true;
    }

    const auto sendProfile = [&](std::uint8_t status)
    {
        std::vector<std::uint8_t> data(bahamut::protocol::map::kPlayerSearchProfilePayloadSize, 0);
        data[0x0E]        = status;
        const auto packet = bahamut::protocol::MakeGameMessageSubPacket(0x01DC, kSessionA, data);
        BAHAMUT_REQUIRE(packet.has_value(), "profile packet should build");
        return ProcessClientPacket(runtime, *packet);
    };
    const auto iconWord = [&](const std::vector<bahamut::protocol::SubPacket>& sends) -> std::optional<std::uint32_t>
    {
        if (sends.size() != 1 ||
            !HasOpcode(sends[0], bahamut::protocol::MapServerOpcode::SetActorIcon) ||
            sends[0].header.sourceId != actorIdA)
        {
            return std::nullopt;
        }
        return ReadUInt32At(sends[0].payload, 0x00);
    };

    bahamut::map::MapRuntimeResult awayResult = sendProfile(4);
    BAHAMUT_REQUIRE(awayResult.Succeeded(), "away profile should process");
    const auto selfAway = iconWord(awayResult.clientSends);
    const auto peerAway = iconWord(runtime.DrainPendingSessionSends(kSessionB));
    BAHAMUT_REQUIRE((selfAway.has_value() && *selfAway == bahamut::protocol::map::kSetActorIconAfk), "the player's own client should receive the away bit");
    BAHAMUT_REQUIRE((peerAway.has_value() && *peerAway == bahamut::protocol::map::kSetActorIconAfk), "the peer should receive the away bit");

    bahamut::map::MapRuntimeResult repeatResult = sendProfile(4);
    BAHAMUT_REQUIRE((repeatResult.Succeeded() && repeatResult.clientSends.empty() && runtime.DrainPendingSessionSends(kSessionB).empty()),
                    "an unchanged away state should send nothing");

    bahamut::map::MapRuntimeResult backResult = sendProfile(1);
    BAHAMUT_REQUIRE(backResult.Succeeded(), "online profile should process");
    const auto selfBack = iconWord(backResult.clientSends);
    const auto peerBack = iconWord(runtime.DrainPendingSessionSends(kSessionB));
    BAHAMUT_REQUIRE((selfBack.has_value() && *selfBack == bahamut::protocol::map::kSetActorIconNone), "the player's own client should lose the away bit");
    BAHAMUT_REQUIRE((peerBack.has_value() && *peerBack == bahamut::protocol::map::kSetActorIconNone), "the peer should lose the away bit");
}

TEST_CASE("Player net status away bit follows search status", "[map][map-runtime-session]")
{
    bahamut::map::MapSession session;
    session.searchProfile.status = bahamut::protocol::map::kPlayerSearchStatusAfk;
    CHECK((bahamut::map::PlayerNetStatus(session) & bahamut::protocol::map::kSetActorIconAfk) != 0);
    session.searchProfile.status = 1;
    CHECK((bahamut::map::PlayerNetStatus(session) & bahamut::protocol::map::kSetActorIconAfk) == 0);
    session.searchProfile.status = 0;
    CHECK((bahamut::map::PlayerNetStatus(session) & bahamut::protocol::map::kSetActorIconAfk) == 0);
}

TEST_CASE("Process session link dead unknown session is inert", "[map][map-runtime-session]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry({ 23001 });
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    constexpr std::uint32_t kSessionA = 0x100;

    {
        INFO("session A should log in");
        PrimeLoggedInRuntime(runtime);
    }

    bahamut::map::MapRuntimeResult result =
        runtime.ProcessSessionLinkDead(bahamut::ipc::SessionLinkDead{ 0xDEAD, true });

    const bool observerUntouched = !runtime.HasPendingSessionSends(kSessionA);

    BAHAMUT_REQUIRE(result.error == bahamut::map::MapRuntimeError::None, "an unknown session should not error");
    BAHAMUT_REQUIRE(observerUntouched, "a live session should accumulate no pending sends for an unknown-session mark");
}

static constexpr std::string_view kPlayerInitTargetName   = "/_init";
static constexpr std::string_view kCharaCommandTargetName = "charaWork/command";

// A property packet writes its target marker right after the last record, so
// the running-byte total minus the name length locates it.
static bool PacketTargetIs(
    const bahamut::protocol::SubPacket& packet,
    std::string_view                    target)
{
    if (!HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorProperty) ||
        packet.payload.empty() || packet.payload[0] < target.size() + 1)
    {
        return false;
    }

    const std::size_t markerOffset = packet.payload[0] - target.size();
    return markerOffset < packet.payload.size() &&
           PayloadMatchesString(packet, markerOffset + 1, target);
}

static bool AnyTargetedPacketSetsCommandAcquired(
    const std::vector<bahamut::protocol::SubPacket>& packets,
    std::uint32_t                                    commandId,
    std::string_view                                 target)
{
    const std::string name =
        "charaWork.commandAcquired[" + std::to_string(commandId - 26000) + "]";
    for (const bahamut::protocol::SubPacket& packet : packets)
    {
        if (!PacketTargetIs(packet, target))
        {
            continue;
        }

        const std::optional<PropertyView> property = FindProperty(packet, name);
        if (property.has_value() && ReadUInt8At(packet.payload, property->valueOffset) == 1)
        {
            return true;
        }
    }

    return false;
}

static bool AnyPacketSetsCommandAcquired(
    const std::vector<bahamut::protocol::SubPacket>& packets,
    std::uint32_t                                    commandId)
{
    const std::string name =
        "charaWork.commandAcquired[" + std::to_string(commandId - 26000) + "]";
    for (const bahamut::protocol::SubPacket& packet : packets)
    {
        const std::optional<PropertyView> property = FindProperty(packet, name);
        if (property.has_value() && ReadUInt8At(packet.payload, property->valueOffset) == 1)
        {
            return true;
        }
    }

    return false;
}

static bool AnyPacketSetsHotbarCommand(
    const std::vector<bahamut::protocol::SubPacket>& packets,
    std::uint32_t                                    commandId)
{
    const std::uint32_t packedCommand =
        bahamut::map::kCharacterHotbarCommandPrefix | commandId;
    for (const bahamut::protocol::SubPacket& packet : packets)
    {
        for (std::uint16_t slot = 0; slot < 30; ++slot)
        {
            const std::string name =
                "charaWork.command[" +
                std::to_string(bahamut::map::kCharacterHotbarCommandBorder + slot) + "]";
            const std::optional<PropertyView> property = FindProperty(packet, name);
            if (property.has_value() &&
                ReadUInt32At(packet.payload, property->valueOffset) == packedCommand)
            {
                return true;
            }
        }
    }

    return false;
}

static bool AnyPacketCarriesCommandResult(
    const std::vector<bahamut::protocol::SubPacket>& packets,
    std::uint16_t                                    worldMasterTextId,
    std::uint16_t                                    amount)
{
    for (const bahamut::protocol::SubPacket& packet : packets)
    {
        if (!HasOpcode(packet, bahamut::protocol::MapServerOpcode::CommandResultX01))
        {
            continue;
        }
        if (ReadUInt16At(packet.payload, bahamut::protocol::map::kCommandResultX01TextIdOffset) ==
                worldMasterTextId &&
            ReadUInt16At(packet.payload, bahamut::protocol::map::kCommandResultX01AmountOffset) ==
                amount)
        {
            return true;
        }
    }

    return false;
}

// Ids and unlock levels come from sql/actions.sql: 27150
// fast_blade lvl 1, 27142 rampart lvl 2, 27158 phalanx lvl 4, 27141 aegis_boon
// lvl 6.
static bahamut::map::CommandLevelIndex MakeGladiatorCommandLevelIndex()
{
    bahamut::map::CommandLevelIndex index;
    index.Add(bahamut::ClassId::Gla, 1, 27150);
    index.Add(bahamut::ClassId::Gla, 2, 27142);
    index.Add(bahamut::ClassId::Gla, 4, 27158);
    index.Add(bahamut::ClassId::Gla, 6, 27141);
    return index;
}

// Seventeen acquired bytes outrun what one property packet's running-byte
// budget admits, so the init group has to chunk them.
static bahamut::map::CommandLevelIndex MakeWideGladiatorCommandLevelIndex()
{
    bahamut::map::CommandLevelIndex index;
    for (std::uint32_t offset = 0; offset < 17; ++offset)
    {
        index.Add(bahamut::ClassId::Gla, static_cast<std::uint16_t>(1 + (offset % 8)), 27140 + offset);
    }
    return index;
}

static bahamut::map::CharacterCore MakeGladiator(std::uint16_t level)
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.parameters.mainSkill        = bahamut::ClassId::Gla;
    character.parameters.mainSkillLevel   = level;
    character.classLevels.thm             = 0;
    character.classLevels.gla             = level;
    character.hotbar.classId              = bahamut::ClassId::Gla;
    return character;
}

TEST_CASE("Map runtime set player level awards unlocked commands", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeGladiator(1));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction level;
    level.kind                = bahamut::map::MapLuaRuntimeActionKind::WorldManagerSetPlayerLevel;
    level.actorId             = 0x100;
    level.playerLevel         = 8;
    luaRuntime.runtimeActions = { level };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetCommandLevelIndex(MakeGladiatorCommandLevelIndex());
    runtime.BattleCommands().Register(27142, bahamut::map::BattleCommandSpec{});
    runtime.BattleCommands().Register(27158, bahamut::map::BattleCommandSpec{});
    runtime.BattleCommands().Register(27141, bahamut::map::BattleCommandSpec{});

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "setplayerlevel award stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(result.Succeeded(), "setplayerlevel award stream should process");
    BAHAMUT_REQUIRE((AnyPacketSetsHotbarCommand(result.clientSends, 27142) && AnyPacketSetsHotbarCommand(result.clientSends, 27158) && AnyPacketSetsHotbarCommand(result.clientSends, 27141)), "setplayerlevel should equip every command crossed levels unlock, Aegis Boon 27141 included");
    BAHAMUT_REQUIRE((AnyPacketSetsCommandAcquired(result.clientSends, 27142) && AnyPacketSetsCommandAcquired(result.clientSends, 27158) && AnyPacketSetsCommandAcquired(result.clientSends, 27141)), "setplayerlevel should mark every awarded command acquired");
    BAHAMUT_REQUIRE(!AnyPacketSetsHotbarCommand(result.clientSends, 27150), "setplayerlevel should not re-award a command the prior level already unlocked");
    BAHAMUT_REQUIRE(AnyPacketCarriesCommandResult(result.clientSends, 33909, 8), "setplayerlevel should print the attain row for the reached level");
    BAHAMUT_REQUIRE(AnyPacketCarriesCommandResult(result.clientSends, 33926, 27141), "setplayerlevel should print the learn row for Aegis Boon");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->hotbar.entries.size() == 3), "setplayerlevel should mirror the three awarded commands in the hotbar");
}

TEST_CASE("Map runtime set player level other hotbar save ends session", "[map][map-runtime-session]")
{
    constexpr std::uint32_t     kCommandId = 27350;
    constexpr std::uint32_t     kTargetId  = 0x200;
    bahamut::map::CharacterCore character  = MakeCharacter();
    character.hotbar.classId               = bahamut::ClassId::Thm;
    character.hotbar.entries.clear();
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry({ 23001, 177 });
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.eventHookExecuted = true;
    bahamut::map::SeededMapRuntime  runtime(zoneRegistry, luaRuntime);
    bahamut::map::CommandLevelIndex commandIndex;
    commandIndex.Add(bahamut::ClassId::Thm, 18, kCommandId);
    runtime.SetCommandLevelIndex(std::move(commandIndex));
    runtime.BattleCommands().Register(kCommandId, bahamut::map::BattleCommandSpec{});

    PrimeLoggedInRuntime(runtime);
    PrimeSecondSession(characterInterface.db, runtime, kTargetId);
    static_cast<void>(runtime.DrainPendingSessionSends(kTargetId));

    bahamut::map::MapLuaRuntimeAction level;
    level.kind                     = bahamut::map::MapLuaRuntimeActionKind::WorldManagerSetPlayerLevel;
    level.actorId                  = kTargetId;
    level.playerLevel              = 20;
    luaRuntime.eventRuntimeActions = { level };

    // The GM's target session ends once its first unlocked-command hotbar save commits.
    bool targetEnded = false;
    characterInterface.db.onNextRealQuery(
        std::string(bahamut::map::kEquipCharacterHotbarSql),
        [&]
        {
            characterInterface.db.onNextCommit([&]
                                               {
                                                   targetEnded = runtime.ProcessSessionEnd({ kTargetId }).Succeeded();
                                               });
        });

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x100, kEventOwnerActorId, 0x400, 0x500, 2, "moderate", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "level set event packet should build");
    const bahamut::map::MapRuntimeResult result = ProcessClientPacket(runtime, *eventStart);
    REQUIRE(targetEnded);
    CHECK(runtime.Sessions().GetSession(kTargetId) == nullptr);
    CHECK(result.Succeeded());
    CHECK(runtime.DrainPendingSessionSends(kTargetId).empty());
    CHECK(std::none_of(
        result.clientSends.begin(), result.clientSends.end(), [](const bahamut::protocol::SubPacket& packet)
        {
            return packet.header.targetId == kTargetId;
        }));
    CHECK(runtime.Sessions().GetSession(0x100) != nullptr);
}

TEST_CASE("Map runtime level up full hotbar still marks command acquired", "[map][map-runtime-session]")
{
    bahamut::map::CharacterCore character = MakeGladiator(1);
    character.classExperience.gla         = 500;
    for (std::uint16_t slot = 0; slot < 30; ++slot)
    {
        character.hotbar.entries.push_back(
            bahamut::map::CharacterHotbarEntry{ slot, static_cast<std::uint32_t>(10000 + slot), 0 });
    }

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction addExp;
    addExp.kind               = bahamut::map::MapLuaRuntimeActionKind::PlayerAddExp;
    addExp.expAmount          = 250;
    luaRuntime.runtimeActions = { addExp };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetLevelGrowth(MakeTestLevelGrowth());
    runtime.SetCommandLevelIndex(MakeGladiatorCommandLevelIndex());
    runtime.BattleCommands().Register(27142, bahamut::map::BattleCommandSpec{});

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "full-hotbar level-up stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);

    BAHAMUT_REQUIRE(result.Succeeded(), "full-hotbar level-up stream should process");
    BAHAMUT_REQUIRE(!AnyPacketSetsHotbarCommand(result.clientSends, 27142), "a full hotbar should push no slot update for the unlocked command");
    BAHAMUT_REQUIRE(AnyPacketSetsCommandAcquired(result.clientSends, 27142), "a learned command should be marked acquired even with no free hotbar slot");
}

struct SavedAcquiredCommandCall
{
    std::uint32_t characterId = 0;
    std::uint32_t commandId   = 0;
};

static std::vector<SavedAcquiredCommandCall> SavedAcquiredCommandCalls(
    const bahamut::tests::harness::CharacterInterfaceDatabase& dbInterface)
{
    std::vector<SavedAcquiredCommandCall> calls;
    for (const auto& call : dbInterface.callsMatching(bahamut::map::kSaveCharacterCommandSql))
    {
        SavedAcquiredCommandCall entry;
        entry.characterId = ParamAs<std::uint32_t>(call.params.at(0));
        entry.commandId   = ParamAs<std::uint32_t>(call.params.at(1));
        calls.push_back(entry);
    }
    return calls;
}

// The starter block is addressed by absolute slot, not by the hotbar border.
static bool AnyPacketSetsStarterCommandSlot(
    const std::vector<bahamut::protocol::SubPacket>& packets,
    std::size_t                                      slot,
    std::uint32_t                                    commandId)
{
    const std::string   name = "charaWork.command[" + std::to_string(slot) + "]";
    const std::uint32_t packedCommand =
        bahamut::map::kCharacterHotbarCommandPrefix | commandId;
    for (const bahamut::protocol::SubPacket& packet : packets)
    {
        const std::optional<PropertyView> property = FindProperty(packet, name);
        if (property.has_value() &&
            ReadUInt32At(packet.payload, property->valueOffset) == packedCommand)
        {
            return true;
        }
    }

    return false;
}

TEST_CASE("Map runtime learn command emits grant packets", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);

    PrimeLoggedInRuntime(runtime);

    const bahamut::map::EventRuntimeResult granted =
        runtime.LearnCommand(0x100, 0x100, static_cast<std::uint32_t>(bahamut::Command::Parley));
    const std::vector<SavedAcquiredCommandCall> firstCalls =
        SavedAcquiredCommandCalls(characterInterface.db);
    const bahamut::map::EventRuntimeResult regranted =
        runtime.LearnCommand(0x100, 0x100, static_cast<std::uint32_t>(bahamut::Command::Parley));
    const std::vector<SavedAcquiredCommandCall> secondCalls =
        SavedAcquiredCommandCalls(characterInterface.db);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(granted.Succeeded(), "runtime learn command should succeed");
    BAHAMUT_REQUIRE((firstCalls.size() == 1 && firstCalls[0].characterId == 0x100 && firstCalls[0].commandId == 29497), "runtime learn command should persist one row for the granted command");
    BAHAMUT_REQUIRE(granted.clientSends.size() == 2, "runtime learn command should send one property packet and one command result");
    BAHAMUT_REQUIRE(AnyPacketSetsStarterCommandSlot(granted.clientSends, 14, 29497), "runtime learn command should fill Parley's starter slot 14");
    BAHAMUT_REQUIRE(AnyPacketSetsCommandAcquired(granted.clientSends, 29497), "runtime learn command should mark the command acquired");
    BAHAMUT_REQUIRE(AnyPacketCarriesCommandResult(granted.clientSends, 33926, 29497), "runtime learn command should print the learn row for the command");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->acquiredCommands.size() == 1 && session->character->acquiredCommands[0] == 29497), "runtime learn command should push the id onto the session set");
    BAHAMUT_REQUIRE((regranted.Succeeded() && regranted.clientSends.empty()), "re-granting a held command should be a silent no-op");
    BAHAMUT_REQUIRE(secondCalls.size() == 1, "re-granting a held command should not persist a second row");
}

TEST_CASE("Map runtime learn command survives reload", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);

    PrimeLoggedInRuntime(runtime);

    const bahamut::map::EventRuntimeResult granted =
        runtime.LearnCommand(0x100, 0x100, static_cast<std::uint32_t>(bahamut::Command::Parley));
    const bahamut::map::CharacterLoadResult reloaded = bahamut::map::LoadCharacterCore(0x100);

    BAHAMUT_REQUIRE(granted.Succeeded(), "runtime learn command should succeed before reload");
    BAHAMUT_REQUIRE((reloaded.Succeeded() && reloaded.character.has_value()), "reload after a command grant should succeed");
    BAHAMUT_REQUIRE((reloaded.character.has_value() && std::find(reloaded.character->acquiredCommands.begin(), reloaded.character->acquiredCommands.end(), 29497U) != reloaded.character->acquiredCommands.end()), "a fresh load should see the persisted command grant");
}

TEST_CASE("Map runtime login chunks learned command acquired bytes", "[map][map-runtime-session]")
{
    auto character = MakeGladiator(8);
    // The synthetic seventeen-command range includes four explicit Paladin grants.
    character.acquiredCommands = { 27146U, 27147U, 27148U, 27149U };
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(character);
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);
    runtime.SetCommandLevelIndex(MakeWideGladiatorCommandLevelIndex());

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    INFO("wide learned-command login stream should build");
    REQUIRE(bytes.has_value());

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);

    INFO("wide learned-command login stream should process");
    REQUIRE(result.Succeeded());
    for (std::uint32_t offset = 0; offset < 17; ++offset)
    {
        INFO("command " << 27140 + offset << " must be acquired only in the init group");
        REQUIRE(AnyTargetedPacketSetsCommandAcquired(
            result.zoneInClientSends, 27140 + offset, kPlayerInitTargetName));
        REQUIRE_FALSE(AnyTargetedPacketSetsCommandAcquired(
            result.zoneInClientSends, 27140 + offset, kCharaCommandTargetName));
    }
}

TEST_CASE("Map runtime login marks learned commands acquired", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeGladiator(8));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);
    runtime.SetCommandLevelIndex(MakeGladiatorCommandLevelIndex());

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "learned-command login stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);

    bool allMarkedInInitStream = true;
    bool anyUnderCommandTarget = false;
    for (const std::uint32_t commandId : { 27141U, 27142U, 27150U, 27158U })
    {
        allMarkedInInitStream =
            allMarkedInInitStream &&
            AnyTargetedPacketSetsCommandAcquired(
                result.zoneInClientSends, commandId, kPlayerInitTargetName);
        anyUnderCommandTarget =
            anyUnderCommandTarget ||
            AnyTargetedPacketSetsCommandAcquired(
                result.zoneInClientSends, commandId, kCharaCommandTargetName);
    }

    // Learning survives an empty hotbar independently of placement policy.
    BAHAMUT_REQUIRE(result.Succeeded(), "learned-command login stream should process");
    BAHAMUT_REQUIRE(AnyTargetedPacketSetsCommandAcquired(result.zoneInClientSends, 27141, kPlayerInitTargetName), "login should mark Aegis Boon 27141 acquired in the init stream for a level 8 Gladiator with an empty hotbar");
    BAHAMUT_REQUIRE(allMarkedInInitStream, "login should mark every command the class levels unlocked in the init stream");
    BAHAMUT_REQUIRE(!anyUnderCommandTarget, "no zone-in charaWork/command packet should carry an acquired byte");
}

TEST_CASE("Map runtime answers battle parameter work sync", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);

    PrimeLoggedInRuntime(runtime);

    std::optional<bahamut::protocol::SubPacket> request =
        BuildActorWorkUpdatePacket(
            0x100, 0x100, bahamut::protocol::map::kCharaBattleParameterName);
    BAHAMUT_REQUIRE(request.has_value(), "battleParameter work-sync request should build");

    bahamut::map::MapRuntimeResult result = ProcessClientPacket(runtime, *request);

    std::size_t battleParameterPackets = 0;
    bool        carriesStrength        = false;
    bool        carriesRemainingBonus  = false;
    for (const bahamut::protocol::SubPacket& packet : result.clientSends)
    {
        carriesRemainingBonus =
            carriesRemainingBonus ||
            (PacketTargetIs(packet, bahamut::map::kPlayerConsoleTrayTarget) &&
             FindProperty(packet, "playerWork.isRemainBonusPoint").has_value());
        if (!PacketTargetIs(packet, bahamut::protocol::map::kCharaBattleParameterName))
        {
            continue;
        }

        ++battleParameterPackets;
        carriesStrength =
            carriesStrength ||
            FindProperty(packet, "charaWork.battleTemp.generalParameter[3]").has_value();
    }

    // Only the battleParameter path earns the stat block.
    std::optional<bahamut::protocol::SubPacket> otherRequest =
        BuildActorWorkUpdatePacket(0x100, 0x100, "charaWork/unansweredGroup");
    BAHAMUT_REQUIRE(otherRequest.has_value(), "unrelated work-sync request should build");
    bahamut::map::MapRuntimeResult otherResult       = ProcessClientPacket(runtime, *otherRequest);
    bool                           otherCarriesStats = false;
    for (const bahamut::protocol::SubPacket& packet : otherResult.clientSends)
    {
        otherCarriesStats =
            otherCarriesStats ||
            FindProperty(packet, "charaWork.battleTemp.generalParameter[3]").has_value();
    }

    BAHAMUT_REQUIRE(result.Succeeded(), "battleParameter work-sync should process");
    BAHAMUT_REQUIRE(battleParameterPackets == 3, "battleParameter work-sync should answer with attribute, rating and crafting packets");
    BAHAMUT_REQUIRE(carriesStrength, "battleParameter work-sync should answer with generalParameter[3]");
    BAHAMUT_REQUIRE(carriesRemainingBonus, "battleParameter work-sync should answer with playerWork.isRemainBonusPoint under playerWork/consoleTray");
    BAHAMUT_REQUIRE((otherResult.Succeeded() && !otherCarriesStats), "an unrelated work-sync path must not receive the stat block");
}

TEST_CASE("Attributes publishes magic from attributes", "[map][map-runtime-session]")
{
    for (const bool geared : { false, true })
    {
        INFO("Level 50 Thaumaturge Attributes, INT gear +4 and potency gear +5: " << geared);
        auto seed            = MakeCharacter();
        seed.classLevels.thm = seed.parameters.mainSkillLevel = 50U;
        FakeMapLuaRuntime lua;
        if (geared)
        {
            lua.equipmentBonuses->intelligence       = 4;
            lua.equipmentBonuses->attackMagicPotency = 5;
        }
        const std::uint16_t expected = geared ? 303U : 297U;
        REQUIRE(bahamut::map::RecalculatePlayerParameters(seed, *lua.equipmentBonuses));
        REQUIRE(seed.parameters.attackMagicPotency == expected);
        REQUIRE(seed.parameters.attackMagicPotencyBonus == (geared ? 5U : 0U));
        REQUIRE(seed.battleTemp.generalParameters[23] == seed.parameters.attackMagicPotency);
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(seed);
        auto                                                      zones = MakeZoneRegistry();
        bahamut::map::SeededMapRuntime                            runtime(zones, lua);
        PrimeLoggedInRuntime(runtime);
        const auto* session = runtime.Sessions().GetSession(0x100);
        REQUIRE(session != nullptr);
        REQUIRE(session->character.has_value());
        REQUIRE(session->character->parameters.attackMagicPotency == expected);
        REQUIRE(session->character->battleTemp.generalParameters[23] == expected);
        const auto request = BuildActorWorkUpdatePacket(
            0x100, 0x100, bahamut::protocol::map::kCharaBattleParameterName);
        REQUIRE(request.has_value());
        const auto result = ProcessClientPacket(runtime, *request);
        REQUIRE(result.Succeeded());
        bool published = false;
        for (const auto& packet : result.clientSends)
        {
            if (!PacketTargetIs(packet, bahamut::protocol::map::kCharaBattleParameterName))
            {
                continue;
            }
            const auto property = FindProperty(packet, "charaWork.battleTemp.generalParameter[23]");
            if (property.has_value() && property->size == sizeof(std::uint16_t))
            {
                published = ReadUInt16At(packet.payload, property->valueOffset) == expected;
            }
        }
        REQUIRE(published);
        REQUIRE(session->character->parameters.attackMagicPotency == expected);
    }
}

TEST_CASE("Magic accuracy and evasion are published", "[map][map-runtime-session]")
{
    INFO("Attributes reads magic accuracy and evasion from wire generalParameter elements 27 and 28");
    auto seed = MakeCharacter();
    REQUIRE(bahamut::map::RecalculatePlayerParameters(seed));
    REQUIRE(seed.parameters.magicAccuracy == 95U);
    REQUIRE(seed.parameters.magicEvasion == 96U);
    REQUIRE(seed.battleTemp.generalParameters[27] == seed.parameters.magicAccuracy);
    REQUIRE(seed.battleTemp.generalParameters[28] == seed.parameters.magicEvasion);
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(seed);
    auto                                                      zones = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zones);
    PrimeLoggedInRuntime(runtime);

    const auto request = BuildActorWorkUpdatePacket(
        0x100, 0x100, bahamut::protocol::map::kCharaBattleParameterName);
    REQUIRE(request.has_value());
    const auto result = ProcessClientPacket(runtime, *request);
    REQUIRE(result.Succeeded());
    for (const auto& [name, expected] : std::array{
             std::pair{ "charaWork.battleTemp.generalParameter[27]", 95U },
             std::pair{ "charaWork.battleTemp.generalParameter[28]", 96U } })
    {
        INFO(name);
        bool published = false;
        for (const auto& packet : result.clientSends)
        {
            if (!PacketTargetIs(packet, bahamut::protocol::map::kCharaBattleParameterName))
            {
                continue;
            }
            const auto property = FindProperty(packet, name);
            if (property.has_value() && property->size == sizeof(std::uint16_t))
            {
                published = ReadUInt16At(packet.payload, property->valueOffset) == expected;
            }
        }
        REQUIRE(published);
    }
}

TEST_CASE("Stat resend publishes crafting and gathering values", "[map][map-runtime-session]")
{
    auto seed = MakeCharacter();
    REQUIRE(bahamut::map::RecalculatePlayerParameters(seed));
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(seed);
    auto                                                      zones = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zones);
    PrimeLoggedInRuntime(runtime);

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    REQUIRE((session != nullptr && session->character.has_value()));
    for (std::size_t element = 29; element <= 34; ++element)
    {
        session->character->battleTemp.generalParameters[element] = static_cast<std::uint16_t>(200 + element);
    }

    std::vector<bahamut::protocol::SubPacket> sends;
    REQUIRE(runtime.AppendPlayerStatProperties(sends, 0x100));
    for (std::size_t element = 29; element <= 34; ++element)
    {
        const std::string name = "charaWork.battleTemp.generalParameter[" + std::to_string(element) + "]";
        INFO(name);
        bool published = false;
        for (const auto& packet : sends)
        {
            const auto property = FindProperty(packet, name);
            if (property.has_value() && property->size == sizeof(std::uint16_t))
            {
                published = ReadUInt16At(packet.payload, property->valueOffset) == 200 + element;
            }
        }
        REQUIRE(published);
    }
}

TEST_CASE("Production retainer bell composes presentation before its menu once", "[map][lua][retainer][map-runtime-session]")
{
    namespace fixture  = bahamut::test::map_lua_runtime;
    auto character     = MakeCharacter();
    character.playTime = 1;
    character.position = { 10, 5, 0, 0 };
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase repository(character);
    RegisterRetainerFixture(repository.db);
    auto                                                zones  = MakeZoneRegistry();
    const std::array<bahamut::map::ScriptActorSpawn, 1> spawns = {
        MakeRetainerBellSpawn({ 0, 2, 0, 0 })
    };
    const auto lookup = bahamut::map::BuildScriptActorLookup(spawns, zones);
    REQUIRE(lookup.Succeeded());
    const auto                      bell = lookup.lookup.Entries()[0].actorId;
    bahamut::lua::LuaHost           host(fixture::ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime lua(host, {}, { { bell, "RetainerBell", 1200027, "chara/npc/object/RetainerFurniture", "RetainerFurniture" } });
    bahamut::map::SeededMapRuntime  runtime(zones, lua);
    runtime.SetRetainerRuntime(lookup.lookup);
    PrimeLoggedInRuntime(runtime);
    const auto initialAck = BuildZoneInCompletePacket(0x100, 1);
    REQUIRE(initialAck.has_value());
    REQUIRE(ProcessClientPacket(runtime, *initialAck).Succeeded());
    const auto start = BuildEventStartPacket(0x100, bell, bell, 0x410, 0x510, 3, "talkDefault", { 0x0F });
    REQUIRE(start.has_value());
    REQUIRE(ProcessClientPacket(runtime, *start).Succeeded());
    const auto update = [&](const std::vector<std::uint8_t>& tail)
    {
        const auto packet = fixture::BuildEventUpdatePacket(0x100, bell, 0x410, 0x510, 0, 3, tail);
        REQUIRE(packet.has_value());
        return ProcessClientPacket(runtime, *packet);
    };
    REQUIRE(update(fixture::LuaNumberTail({ 1 })).Succeeded());
    const auto menu = update({ 0x0F });
    REQUIRE(menu.Succeeded());
    REQUIRE(menu.clientSends.size() == 17);
    CHECK(HasOpcode(menu.clientSends[0], bahamut::protocol::MapServerOpcode::GroupHeader));
    CHECK(HasOpcode(menu.clientSends[3], bahamut::protocol::MapServerOpcode::GroupMembersEnd));
    CHECK(HasOpcode(menu.clientSends[4], bahamut::protocol::MapServerOpcode::AddActor));
    CHECK(HasOpcode(menu.clientSends[14], bahamut::protocol::MapServerOpcode::ActorInstantiate));
    CHECK(HasOpcode(menu.clientSends[15], bahamut::protocol::MapServerOpcode::SetActorProperty));
    CHECK(HasOpcode(menu.clientSends[16], bahamut::protocol::MapServerOpcode::RunEventFunction));
    CHECK(PayloadMatchesString(menu.clientSends[2], 0x4E, "Bellkeep"));
    const auto& call = menu.clientSends[16];
    CHECK(PayloadMatchesString(call, 0x29, "eventTalkRetainerMenu"));
    CHECK(PayloadMatchesString(call, 0x09, "talkDefault"));
    REQUIRE(call.payload.size() >= 0x4C);
    CHECK(ReadUInt32At(call.payload, 0x04) == bell);
    CHECK(ReadUInt8At(call.payload, 0x08) == 3);
    CHECK(call.payload[0x49] == bahamut::protocol::game::support::LUA_PARAM_FALSE);
    CHECK(call.payload[0x4A] == bahamut::protocol::game::support::LUA_PARAM_FALSE);
    CHECK(call.payload[0x4B] == bahamut::protocol::game::support::LUA_PARAM_END);
    auto* session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    REQUIRE(session->currentSpawnedRetainer.has_value());
    const auto retainer = session->currentSpawnedRetainer->actorId;
    CHECK(session->sentRetainerSpawn);
    const auto ack = BuildZoneInCompletePacket(0x100, 1);
    REQUIRE(ack.has_value());
    const auto acknowledged = ProcessClientPacket(runtime, *ack);
    REQUIRE(acknowledged.Succeeded());
    for (const auto* sends : { &acknowledged.clientSends, &acknowledged.zoneInClientSends })
    {
        for (const auto& packet : *sends)
        {
            CHECK_FALSE((HasOpcode(packet, bahamut::protocol::MapServerOpcode::AddActor) && packet.header.sourceId == retainer));
        }
    }
    const auto closed = update(fixture::LuaNumberTail({ 0 }));
    REQUIRE(closed.Succeeded());
    REQUIRE(closed.clientSends.size() == 3);
    CHECK(HasOpcode(closed.clientSends[0], bahamut::protocol::MapServerOpcode::DeleteGroup));
    CHECK(HasOpcode(closed.clientSends[1], bahamut::protocol::MapServerOpcode::RemoveActor));
    CHECK(closed.clientSends[1].payload.size() == 8);
    CHECK(ReadUInt32At(closed.clientSends[1].payload, 0) == retainer);
    CHECK(std::all_of(closed.clientSends[1].payload.begin() + 4, closed.clientSends[1].payload.end(), [](auto value)
                      {
                          return value == 0;
                      }));
    CHECK(HasOpcode(closed.clientSends[2], bahamut::protocol::MapServerOpcode::EndEvent));
    CHECK_FALSE(session->currentSpawnedRetainer.has_value());
    CHECK_FALSE(session->currentRetainerMeetingGroup.has_value());
    CHECK_FALSE(session->sentRetainerSpawn);
    CHECK(repository.db.callsMatching(bahamut::map::kGetPlayerRetainerSql).size() == 1);

    REQUIRE(ProcessClientPacket(runtime, *start).Succeeded());
    REQUIRE(update(fixture::LuaNumberTail({ 1 })).Succeeded());
    REQUIRE(update({ 0x0F }).Succeeded());
    REQUIRE(session->currentSpawnedRetainer.has_value());
    REQUIRE(session->sentRetainerSpawn);
    const auto language = BuildLanguageCodePacket(0x100, 1);
    REQUIRE(language.has_value());
    const auto arrivalsBefore = session->zoneInArrivalCount;
    const auto zoning         = ProcessClientPacket(runtime, *language);
    REQUIRE(zoning.Succeeded());
    REQUIRE(std::any_of(zoning.zoneInRuntimeActions.begin(), zoning.zoneInRuntimeActions.end(), [](const auto& action)
                        {
                            return action.kind == bahamut::map::ZoneInDispatchRuntimeActionKind::CallLuaOnZoneIn;
                        }));
    CHECK(session->zoneInArrivalCount == arrivalsBefore + 1);
    REQUIRE(session->currentSpawnedRetainer.has_value());
    CHECK(session->currentSpawnedRetainer->actorId == retainer);
    CHECK(session->sentRetainerSpawn);
    for (const auto* sends : { &zoning.clientSends, &zoning.zoneInClientSends })
    {
        for (const auto& packet : *sends)
        {
            CHECK_FALSE((HasOpcode(packet, bahamut::protocol::MapServerOpcode::AddActor) && packet.header.sourceId == retainer));
            CHECK_FALSE((HasOpcode(packet, bahamut::protocol::MapServerOpcode::GroupHeader) &&
                         ReadUInt64At(packet.payload, 0x18) == bahamut::map::kRetainerMeetingRelationGroupId));
        }
    }
    CHECK(repository.db.callsMatching(bahamut::map::kGetPlayerRetainerSql).size() == 2);
}

TEST_CASE("Map exact dropped request rejects delayed Begin before admission", "[map][session][ipc][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase database(MakeCharacter());
    auto                                                      zones = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zones);
    const bahamut::ipc::ZoneRequestId                         oldId{ 31, 41 };
    const bahamut::ipc::ZoneRequestId                         returnId{ 31, 42 };
    const bahamut::ipc::SessionEnd                            absent{ 0x100, {}, 77, {}, oldId };
    REQUIRE(runtime.ProcessSessionEnd(absent).error == bahamut::map::MapRuntimeError::None);
    const auto callsBefore = database.db.calls().size();
    const auto stale       = runtime.ProcessSessionBegin({ 0x100, false, 0, 77, {}, oldId });
    CHECK(stale.error == bahamut::map::MapRuntimeError::PacketProcessorFailed);
    CHECK_FALSE(runtime.Sessions().Contains(0x100));
    CHECK(database.db.calls().size() == callsBefore);
    const auto returned = runtime.ProcessSessionBegin({ 0x100, false, 0, 77, {}, returnId });
    REQUIRE(returned.error == bahamut::map::MapRuntimeError::None);
    REQUIRE(runtime.Sessions().GetSession(0x100));
    CHECK(runtime.Sessions().GetSession(0x100)->incomingZoneRequestId == returnId);
    CHECK(runtime.Movement().HasQueuedZoneRequest(0x100, 0));
    const auto wrongContext = runtime.Movement().ProcessWorldError({ 0x100, 0, 0, { 0x100, 1, 2, 3, 4, 5 }, returnId });
    CHECK(wrongContext.error == bahamut::map::MapRuntimeError::None);
    CHECK(runtime.Movement().HasQueuedZoneRequest(0x100, 0));
    static_cast<void>(runtime.Movement().ProcessWorldError({ 0x100, 0, 0, {}, returnId }));
    CHECK_FALSE(runtime.Movement().HasQueuedZoneRequest(0x100, 0));
    CHECK(runtime.ProcessSessionEnd(absent).error == bahamut::map::MapRuntimeError::PacketProcessorFailed);
    CHECK(runtime.Sessions().GetSession(0x100)->incomingZoneRequestId == returnId);
}

TEST_CASE("Map admission holds reentrant End until its writer can end", "[map][session][ipc][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase database(MakeCharacter());
    auto                                                      zones = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zones);
    bahamut::tests::harness::ScopedMapEndpoint                channelFixture{ runtime };
    auto&                                                     outgoing = channelFixture;
    channelFixture.AttachExisting();
    const bahamut::ipc::ZoneRequestId id{ 51, 61 };
    const bahamut::ipc::SessionBegin  begin{ 0x100, false, 0, 77, {}, id };
    const bahamut::ipc::SessionEnd    end{ 0x100, {}, 77, {}, id };
    bool                              reentered = false;
    database.db.onNextRealQuery(std::string(bahamut::map::kGetCharacterCoreSql), [&]
                                {
                                    reentered = true;
                                    CHECK(runtime.ProcessSessionBegin(begin).error == bahamut::map::MapRuntimeError::CharacterSaveFailed);
                                    channelFixture.Deliver(bahamut::ipc::SessionEnd{ end });
                                });
    channelFixture.Deliver(bahamut::ipc::SessionBegin{ begin });
    REQUIRE(reentered);
    REQUIRE(runtime.Sessions().Contains(0x100));
    bool                      heldEnd = false, successfulBegin = false;
    std::vector<std::uint8_t> bytes;
    while (outgoing.TryTakePublished(bytes))
    {
        if (const auto confirmation = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::SessionEndConfirm>(bytes))
        {
            CHECK(confirmation->requestId == id);
            CHECK(confirmation->errorCode != 0);
            heldEnd = true;
        }
        if (const auto confirmation = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::SessionBeginConfirm>(bytes))
        {
            CHECK(confirmation->requestId == id);
            CHECK(confirmation->errorCode == 0);
            successfulBegin = true;
        }
    }
    REQUIRE(heldEnd);
    REQUIRE(successfulBegin);
    channelFixture.Deliver(bahamut::ipc::SessionEnd{ end });
    CHECK_FALSE(runtime.Sessions().Contains(0x100));
    bool ended = false;
    while (outgoing.TryTakePublished(bytes))
    {
        if (const auto confirmation = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::SessionEndConfirm>(bytes))
        {
            CHECK(confirmation->requestId == id);
            CHECK(confirmation->errorCode == 0);
            ended = true;
        }
    }
    REQUIRE(ended);
    const auto calls = database.db.calls().size();
    CHECK(runtime.ProcessSessionBegin(begin).error == bahamut::map::MapRuntimeError::PacketProcessorFailed);
    CHECK(database.db.calls().size() == calls);
}

TEST_CASE("Map admission retries one logical initial login until exact End", "[map][session][ipc][admission][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase database(MakeCharacter());
    auto                                                      zones = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zones);
    runtime.ConfigureAdmissionBarrier([]
                                      {
                                          return true;
                                      });
    const bahamut::ipc::AdmissionId barrier{ 9701, 9702 };
    const auto                      challenge = runtime.QueryAdmission({ 0x100, barrier });
    REQUIRE(challenge);
    const bahamut::ipc::MapAdmissionConfirm confirm{ 0x100, barrier, challenge->incarnation, challenge->challenge };
    const auto                              ready = runtime.ConfirmAdmission(confirm);
    REQUIRE(ready);
    REQUIRE(ready->ready);
    const bahamut::ipc::SessionBegin begin{ 0x100, true, 0, 77, {}, {}, { ready->incarnation, ready->grant, 77 } };
    database.db.onFailureOnce(std::string(bahamut::map::kGetCharacterCoreSql), 1);
    CHECK(runtime.ProcessSessionBegin(begin).error != bahamut::map::MapRuntimeError::None);
    REQUIRE(runtime.ProcessSessionBegin(begin).error == bahamut::map::MapRuntimeError::None);
    auto* session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session);
    const auto generation = session->registrationGeneration;
    REQUIRE(runtime.ProcessSessionBegin(begin).error == bahamut::map::MapRuntimeError::None);
    CHECK(runtime.Sessions().GetSession(0x100)->registrationGeneration == generation);
    bahamut::ipc::SessionEnd end{ 0x100 };
    end.worldRegistrationGeneration = 77;
    end.admissionStatus             = session->admissionStatus;
    REQUIRE(runtime.ProcessSessionEnd(end).error == bahamut::map::MapRuntimeError::None);
    REQUIRE(runtime.ConfirmAdmission(confirm)->grant == ready->grant);
    const bahamut::ipc::ZoneRequestId returnedId{ 9711, 9712 };
    REQUIRE(runtime.ProcessSessionBegin({ 0x100, false, 0, 77, {}, returnedId, begin.admissionStatus }).error == bahamut::map::MapRuntimeError::None);
    const auto calls           = database.db.calls().size();
    auto       unboundEnd      = end;
    unboundEnd.admissionStatus = begin.admissionStatus;
    CHECK(runtime.ProcessSessionEnd(unboundEnd).error == bahamut::map::MapRuntimeError::PacketProcessorFailed);
    CHECK(runtime.ProcessSessionEnd(end).error == bahamut::map::MapRuntimeError::PacketProcessorFailed);
    REQUIRE(runtime.Sessions().Contains(0x100));
    CHECK(runtime.Sessions().GetSession(0x100)->incomingZoneRequestId == returnedId);
    CHECK(runtime.ProcessSessionBegin(begin).error == bahamut::map::MapRuntimeError::PacketProcessorFailed);
    CHECK(database.db.calls().size() == calls);
}

TEST_CASE("Map admission writer check reentry cannot overwrite a superseding grant", "[map][session][ipc][admission][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase database(MakeCharacter());
    auto                                                      zones = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zones);
    bool                                                      supersedeAfterDrain = false;
    std::optional<bahamut::ipc::MapAdmissionState>            successor;
    std::optional<bahamut::ipc::MapAdmissionConfirm>          successorConfirm;
    runtime.ConfigureAdmissionBarrier([&]
                                      {
                                          if (supersedeAfterDrain && !runtime.Sessions().Contains(0x100))
                                          {
                                              supersedeAfterDrain = false;
                                              const bahamut::ipc::AdmissionId next{ 9803, 9804 };
                                              const auto                      challenge = runtime.QueryAdmission({ 0x100, next });
                                              REQUIRE(challenge);
                                              successorConfirm = bahamut::ipc::MapAdmissionConfirm{ 0x100, next, challenge->incarnation, challenge->challenge };
                                              successor        = runtime.ConfirmAdmission(*successorConfirm);
                                              REQUIRE(successor);
                                              REQUIRE(successor->ready);
                                          }
                                          return true;
                                      });
    const bahamut::ipc::AdmissionId first{ 9801, 9802 };
    const auto                      challenge = runtime.QueryAdmission({ 0x100, first });
    REQUIRE(challenge);
    const auto ready = runtime.ConfirmAdmission({ 0x100, first, challenge->incarnation, challenge->challenge });
    REQUIRE(ready);
    REQUIRE(ready->ready);
    REQUIRE(runtime.ProcessSessionBegin({ 0x100, true, 0, 77, {}, {}, { ready->incarnation, ready->grant, 77 } }).error == bahamut::map::MapRuntimeError::None);
    const bahamut::ipc::AdmissionId drain{ 9805, 9806 };
    const auto                      drainChallenge = runtime.QueryAdmission({ 0x100, drain });
    REQUIRE(drainChallenge);
    supersedeAfterDrain = true;
    const auto stale    = runtime.ConfirmAdmission({ 0x100, drain, drainChallenge->incarnation, drainChallenge->challenge });
    REQUIRE(successor);
    CHECK_FALSE((stale && stale->ready));
    CHECK(runtime.AuthorizeAdmissionTraffic(0x100, { successor->incarnation, successor->grant, 77 }));
    REQUIRE(runtime.ConfirmAdmission(*successorConfirm));
    CHECK(runtime.ConfirmAdmission(*successorConfirm)->grant == successor->grant);
}

TEST_CASE("Player net status includes GM badge", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry({ 23001 });
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);
    PrimeLoggedInRuntime(runtime);

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "session should be populated");
    BAHAMUT_REQUIRE(bahamut::map::PlayerNetStatus(*session) == bahamut::protocol::map::kSetActorIconNone, "a player without the badge should report no icon bits");

    session->character->gmBadge = true;
    BAHAMUT_REQUIRE(bahamut::map::PlayerNetStatus(*session) == bahamut::protocol::map::kSetActorIconGm, "the GM badge should set the GM icon bit");

    session->isLinkDead = true;
    BAHAMUT_REQUIRE(bahamut::map::PlayerNetStatus(*session) == (bahamut::protocol::map::kSetActorIconGm | bahamut::protocol::map::kSetActorIconDisconnecting), "the GM bit should compose with the link-dead bit");
}

TEST_CASE("Toggle GM badge action sends status and persists", "[map][map-runtime-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacter());
    characterInterface.db.onUpdate(std::string(bahamut::map::kSaveGmBadgeSql), 1);
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ 23001 });
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.eventHookExecuted = true;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    PrimeLoggedInRuntime(runtime);
    PrimeSecondSession(characterInterface.db, runtime, 0x200);
    if (bahamut::map::MapSession* observer = runtime.Sessions().GetSession(0x200); observer != nullptr)
    {
        observer->zoneInComplete = true;
    }

    bahamut::map::MapLuaRuntimeAction toggle;
    toggle.kind                    = bahamut::map::MapLuaRuntimeActionKind::WorldManagerToggleGmBadge;
    toggle.actorId                 = 0x100;
    luaRuntime.eventRuntimeActions = { toggle };

    const auto iconWord = [](const std::vector<bahamut::protocol::SubPacket>& sends) -> std::optional<std::uint32_t>
    {
        for (const bahamut::protocol::SubPacket& packet : sends)
        {
            if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorIcon))
            {
                return ReadUInt32At(packet.payload, 0x00);
            }
        }
        return std::nullopt;
    };
    const auto runToggle = [&]()
    {
        std::optional<bahamut::protocol::SubPacket> eventStart =
            BuildEventStartPacket(0x100, 0x100, kEventOwnerActorId, 0x400, 0x500, 2, "moderate", { 0x0F });
        BAHAMUT_REQUIRE(eventStart.has_value(), "toggle event packet should build");
        return ProcessClientPacket(runtime, *eventStart);
    };

    bahamut::map::MapRuntimeResult enabled = runToggle();
    BAHAMUT_REQUIRE(enabled.Succeeded(), "enabling the badge should process");
    const auto selfOn = iconWord(runtime.DrainPendingSessionSends(0x100));
    const auto peerOn = iconWord(runtime.DrainPendingSessionSends(0x200));
    BAHAMUT_REQUIRE((selfOn.has_value() && *selfOn == bahamut::protocol::map::kSetActorIconGm), "the target's own client should receive the GM bit");
    BAHAMUT_REQUIRE((peerOn.has_value() && *peerOn == bahamut::protocol::map::kSetActorIconGm), "a peer in view should receive the GM bit");
    BAHAMUT_REQUIRE(characterInterface.db.callsMatching(bahamut::map::kSaveGmBadgeSql).size() == 1, "enabling should persist the flag once");
    BAHAMUT_REQUIRE(runtime.Sessions().GetSession(0x100)->character->gmBadge, "enabling should set the live flag");
    BAHAMUT_REQUIRE(FindOpcodeIndex(enabled.clientSends, bahamut::protocol::MapServerOpcode::SendMessage).has_value(), "enabling should confirm to the caller");

    bahamut::map::MapRuntimeResult disabled = runToggle();
    BAHAMUT_REQUIRE(disabled.Succeeded(), "disabling the badge should process");
    const auto selfOff = iconWord(runtime.DrainPendingSessionSends(0x100));
    BAHAMUT_REQUIRE((selfOff.has_value() && *selfOff == bahamut::protocol::map::kSetActorIconNone), "disabling should clear the GM bit for the target");
    BAHAMUT_REQUIRE(characterInterface.db.callsMatching(bahamut::map::kSaveGmBadgeSql).size() == 2, "disabling should persist the flag again");
    BAHAMUT_REQUIRE(!runtime.Sessions().GetSession(0x100)->character->gmBadge, "disabling should clear the live flag");
}

TEST_CASE("Hidden gear reaches self and peers and survives a reload", "[map][map-runtime-session]")
{
    using bahamut::protocol::MapServerOpcode;
    constexpr std::size_t   mainHandSlot    = 5;
    constexpr std::size_t   headSlot        = 12;
    constexpr std::uint32_t mainHandGraphic = 0x50;
    constexpr std::uint32_t headGraphic     = 0x60;

    std::vector<bahamut::test::TestChar> characters;
    characters.push_back(bahamut::test::TestChar::Create(MakeCharacter()));
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ 23001 });
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.eventHookExecuted = true;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    PrimeLoggedInRuntime(runtime);
    PrimeSecondSession(characters, runtime, 0x200);
    bahamut::map::MapSession* session  = runtime.Sessions().GetSession(0x100);
    bahamut::map::MapSession* observer = runtime.Sessions().GetSession(0x200);
    REQUIRE((session != nullptr && observer != nullptr));
    observer->zoneInComplete                                   = true;
    session->character->actorState                             = bahamut::protocol::map::kSetActorStatePassive;
    session->character->appearance.appearanceIds[mainHandSlot] = mainHandGraphic;
    session->character->appearance.appearanceIds[headSlot]     = headGraphic;

    const auto weaponFlag = [](const std::vector<bahamut::protocol::SubPacket>& sends) -> std::optional<std::uint8_t>
    {
        const auto packet = std::find_if(sends.begin(), sends.end(), [](const auto& candidate)
                                         {
                                             return candidate.header.sourceId == 0x100 &&
                                                    HasOpcode(candidate, MapServerOpcode::SetSheathedWeaponHidden);
                                         });
        return packet == sends.end() ? std::nullopt : std::optional<std::uint8_t>(packet->payload.at(1));
    };
    const auto setHidden = [&](std::uint16_t slot, bool hidden)
    {
        bahamut::map::MapLuaRuntimeAction action;
        action.kind                    = bahamut::map::MapLuaRuntimeActionKind::PlayerSetGearHidden;
        action.gearSlot                = slot;
        action.gearHidden              = hidden;
        luaRuntime.eventRuntimeActions = { action };
        static_cast<void>(runtime.DrainPendingSessionSends(0x200));
        const auto start = BuildEventStartPacket(0x100, 0x100, kEventOwnerActorId, 0x400, 0x500, 2, "commandRequest", { 0x0F });
        REQUIRE(start.has_value());
        const bahamut::map::MapRuntimeResult result = ProcessClientPacket(runtime, *start);
        REQUIRE(result.Succeeded());
        return std::array{ result.clientSends, runtime.DrainPendingSessionSends(0x200) };
    };

    for (const auto& sends : setHidden(bahamut::map::kEquipSlotHead, true))
    {
        CHECK(FindSetActorAppearanceSlotFromSource(sends, 0x100, headSlot) == 0U);
        CHECK(FindSetActorAppearanceSlotFromSource(sends, 0x100, mainHandSlot) == mainHandGraphic);
        CHECK_FALSE(weaponFlag(sends).has_value());
    }
    // The worn graphic stays, so equipment saves never store the hidden view.
    CHECK(session->character->appearance.appearanceIds[headSlot] == headGraphic);

    for (const auto& sends : setHidden(bahamut::map::kEquipSlotMainHand, true))
    {
        CHECK(weaponFlag(sends) == std::uint8_t{ 1 });
    }

    // The client applies the flag to a sheathed weapon only, so a draw keeps the graphic and the choice.
    const auto drawn = runtime.SetPlayerBattleMode(0x100, 21001U);
    REQUIRE(drawn.Succeeded());
    CHECK_FALSE(weaponFlag(drawn.clientSends).has_value());
    CHECK(session->character->mainHandHidden);
    CHECK(session->character->ShownAppearanceIds()[mainHandSlot] == mainHandGraphic);

    const bahamut::map::CharacterLoadResult reloaded = bahamut::map::LoadCharacterCore(0x100);
    REQUIRE(reloaded.Succeeded());
    CHECK(reloaded.character->headHidden);
    CHECK(reloaded.character->mainHandHidden);

    for (const auto& sends : setHidden(bahamut::map::kEquipSlotMainHand, false))
    {
        CHECK(weaponFlag(sends) == std::uint8_t{ 0 });
    }
    for (const auto& sends : setHidden(bahamut::map::kEquipSlotHead, false))
    {
        CHECK(FindSetActorAppearanceSlotFromSource(sends, 0x100, headSlot) == headGraphic);
    }
    const bahamut::map::CharacterLoadResult shown = bahamut::map::LoadCharacterCore(0x100);
    REQUIRE(shown.Succeeded());
    CHECK_FALSE(shown.character->headHidden);
    CHECK_FALSE(shown.character->mainHandHidden);
}

TEST_CASE("Display command 12013 hides the requested part", "[map][lua][map-runtime-session]")
{
    using namespace bahamut::map;
    using bahamut::test::map_lua_runtime::ProcessClientSubPacket;
    using bahamut::test::map_lua_runtime::ProjectScriptsRoot;
    using bahamut::test::map_lua_runtime::ProjectStaticActors;
    const CharacterCore                                       character = MakeCharacter();
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase database(character);
    database.db.onUpdate(std::string(kSaveGearVisibilitySql), 1);
    ZoneRegistry          zones = MakeZoneRegistry();
    bahamut::lua::LuaHost host(ProjectScriptsRoot());
    LuaHostMapRuntime     lua(host, ProjectStaticActors());
    SeededMapRuntime      runtime(zones, lua);
    REQUIRE(runtime.ProcessSessionBegin({ 0x100, true }).Succeeded());

    // xivl-client-scripts:docs/text-command-clause-census.md#actions-items-and-character-requests
    constexpr std::uint32_t commandActorId = kStaticActorIdBase | 12013U;
    const auto              request        = [&](std::int32_t part, std::int32_t hidden)
    {
        const auto packet = BuildEventStartPacket(
            0x100, 0x100, commandActorId, 0U, 0U, 0U, "commandRequest", bahamut::tests::harness::LuaNumberTail({ part, hidden }));
        REQUIRE(packet.has_value());
        const auto result = ProcessClientSubPacket(runtime, *packet);
        INFO(result.luaRuntimeStatus.message);
        REQUIRE(result.Succeeded());
        REQUIRE(result.luaRuntimeStatus.scriptPath.ends_with("commands/client/EquipPartsShowHideCommand"));
    };
    const MapSession* session = runtime.Sessions().GetSession(0x100);
    REQUIRE((session != nullptr && session->character.has_value()));

    request(1, 1);
    CHECK(session->character->headHidden);
    CHECK_FALSE(session->character->mainHandHidden);
    request(2, 1);
    CHECK(session->character->mainHandHidden);
    request(1, 0);
    CHECK_FALSE(session->character->headHidden);
    CHECK(session->character->mainHandHidden);
    request(3, 0);
    CHECK(session->character->mainHandHidden);
}

TEST_CASE("Priority input command 12016 saves and reports the setting", "[map][lua][map-runtime-session]")
{
    using namespace bahamut::map;
    using bahamut::test::map_lua_runtime::ProcessClientSubPacket;
    using bahamut::test::map_lua_runtime::ProjectScriptsRoot;
    using bahamut::test::map_lua_runtime::ProjectStaticActors;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase database(MakeCharacter());
    ZoneRegistry                                              zones = MakeZoneRegistry();
    bahamut::lua::LuaHost                                     host(ProjectScriptsRoot());
    LuaHostMapRuntime                                         lua(host, ProjectStaticActors());
    SeededMapRuntime                                          runtime(zones, lua);
    REQUIRE(runtime.ProcessSessionBegin({ 0x100, true }).Succeeded());
    MapSession* session = runtime.Sessions().GetSession(0x100);
    REQUIRE((session != nullptr && session->character.has_value()));
    REQUIRE(session->character->actionQueueEnabled);

    // xivl-client-scripts:docs/text-command-clause-census.md#display-and-queue-operands
    constexpr std::uint32_t                commandActorId = kStaticActorIdBase | 12016U;
    constexpr std::array<std::uint16_t, 4> replies        = { 25338U, 25339U, 25340U, 25341U };
    const auto                             send           = [&](std::vector<std::uint8_t> operands)
    {
        const auto packet = BuildEventStartPacket(
            0x100, 0x100, commandActorId, 0U, 0U, 2U, "commandForced", std::move(operands));
        REQUIRE(packet.has_value());
        auto result = ProcessClientSubPacket(runtime, *packet);
        INFO(result.luaRuntimeStatus.message);
        CHECK(CountOpcode(result.clientSends, bahamut::protocol::MapServerOpcode::EndEvent) == 1U);
        CHECK(session->currentEventOwner == 0U);
        return result;
    };
    // Zero expects no reply at all.
    const auto request = [&](std::vector<std::uint8_t> operands, const std::uint16_t expectedText)
    {
        const auto result = send(std::move(operands));
        REQUIRE(result.Succeeded());
        CHECK(result.luaRuntimeStatus.scriptPath.ends_with("commands/client/ReserveInputOperationCommand"));
        for (const std::uint16_t textId : replies)
        {
            CAPTURE(textId);
            CHECK(bahamut::test::CountGameMessages(result.clientSends, textId) == (textId == expectedText ? 1U : 0U));
        }
    };
    const auto saves = [&]()
    {
        return database.db.callsMatching(kSaveActionQueueSql).size();
    };
    const auto holdPress = [&]()
    {
        PendingPlayerBattleCommand input;
        input.commandType = BattleCommandType::Magic;
        REQUIRE(session->activeBattleCommand.ReplacePendingPlayerCommand(std::move(input)));
    };

    SECTION("each operand answers by the saved state")
    {
        request(LuaNumberTail({ 0 }), 25340U);
        CHECK(saves() == 0U);
        request(LuaNumberTail({ 1 }), 25339U);
        CHECK_FALSE(session->character->actionQueueEnabled);
        CHECK(saves() == 1U);
        const CharacterLoadResult reloaded = LoadCharacterCore(0x100);
        REQUIRE(reloaded.Succeeded());
        CHECK_FALSE(reloaded.character->actionQueueEnabled);

        request(LuaNumberTail({ 0 }), 25341U);
        request(LuaNumberTail({ 3 }), 0U);
        request({ 0x0F }, 0U);
        CHECK_FALSE(session->character->actionQueueEnabled);
        CHECK(saves() == 1U);

        request(LuaNumberTail({ 2 }), 25338U);
        CHECK(session->character->actionQueueEnabled);
        CHECK(saves() == 2U);
        // Repeating a choice answers again without a write.
        request(LuaNumberTail({ 2 }), 25338U);
        CHECK(saves() == 2U);
    }
    SECTION("turning it off drops a waiting priority press")
    {
        holdPress();
        request(LuaNumberTail({ 1 }), 25339U);
        CHECK_FALSE(session->activeBattleCommand.HasPendingPlayerCommand());
    }
    SECTION("turning it off keeps a cast waiting for a stop")
    {
        holdPress();
        session->castWaitingForStopSince = 1000U;
        request(LuaNumberTail({ 1 }), 25339U);
        CHECK(session->activeBattleCommand.HasPendingPlayerCommand());
    }
    SECTION("a failed save still ends the event and confirms nothing")
    {
        database.db.onFailure(std::string(kSaveActionQueueSql), 1);
        const auto result = send(LuaNumberTail({ 1 }));
        CHECK_FALSE(result.Succeeded());
        CHECK(session->character->actionQueueEnabled);
        for (const std::uint16_t textId : replies)
        {
            CHECK_FALSE(bahamut::test::HasGameMessage(result.clientSends, textId));
        }
    }
    SECTION("a KO player is still answered")
    {
        session->playerState = PlayerLifeState::KO;
        request(LuaNumberTail({ 1 }), 25339U);
    }
}
