#include "harness/require.h"
#include "harness/starter_actions.h"

#include "harness/scoped_ipc_fixture.h"
#include "map/map_runtime_movement.h"
#include "map_runtime_tests_common.h"

// Define protocol enums before Lua dependencies expose Windows message macros.
#include "map_lua_runtime_tests_common.h"

#include <catch2/catch_test_macros.hpp>

#include "deferred_backend_response.h"
#include "ipc_client.h"
#include "world/client_session.h"
#include "world/world_peer.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <variant>
#include <vector>

#ifdef _WIN32
// Lua dependencies expose legacy Windows macros that collide with fixture names.
#undef SendMessage
#undef near
#undef far
#endif

namespace
{

std::string StoredSessionKey(std::uint32_t characterId)
{
    auto rows = bahamut::db::PreparedStmt(std::string(bahamut::map::kReadCharacterSessionKeySql), characterId);
    REQUIRE(rows != nullptr);
    REQUIRE(rows->Next());
    return rows->GetBlobBytes("session_key");
}

// Holds the character row in another connection's open transaction, as a
// writer that is still committing does.
class HeldCharacterRow
{
public:
    explicit HeldCharacterRow(std::uint32_t characterId)
    : thread_([this, characterId]
              {
                  // Catch2 assertions are not thread-safe; the owner checks the outcome.
                  const bool       started = bahamut::db::TransactionStart();
                  const bool       held    = started && bahamut::db::PreparedStmt(std::string(bahamut::map::kLockCharacterSessionKeySql), characterId) != nullptr;
                  std::unique_lock lock(mutex_);
                  locked_ = true;
                  held_   = held;
                  condition_.notify_all();
                  condition_.wait(lock, [this]
                                  {
                                      return released_;
                                  });
                  static_cast<void>(bahamut::db::TransactionRollback());
              })
    {
        std::unique_lock lock(mutex_);
        condition_.wait(lock, [this]
                        {
                            return locked_;
                        });
        REQUIRE(held_);
    }

    ~HeldCharacterRow()
    {
        Release();
    }

    HeldCharacterRow(const HeldCharacterRow&)            = delete;
    HeldCharacterRow& operator=(const HeldCharacterRow&) = delete;

    void Release()
    {
        {
            std::lock_guard lock(mutex_);
            released_ = true;
        }
        condition_.notify_all();
        if (thread_.joinable())
        {
            thread_.join();
        }
    }

private:
    std::mutex              mutex_;
    std::condition_variable condition_;
    bool                    locked_   = false;
    bool                    held_     = false;
    bool                    released_ = false;
    std::thread             thread_;
};

} // namespace

TEST_CASE("Stalled login releases at 60 s and rejects the retained writer", "[map][world][session][ipc][map-runtime-stalled-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase database(MakeCharacter());
    auto                                                      zones = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zones);
    bahamut::map::SeededMapRuntime                            replacementMap(zones);
    runtime.EnableCharacterSessionOwnership();
    replacementMap.EnableCharacterSessionOwnership();
    const bahamut::ZoneEndpoint                  endpoint{ "127.0.0.1", 1989 };
    const std::vector<bahamut::ServerZoneRecord> records{ { MakeCharacter().EffectiveZoneId(), endpoint } };
    const auto                                   built = bahamut::world::BuildRouteTable(records);
    REQUIRE(built.table.has_value());
    const auto&                                routes = *built.table;
    bahamut::world::WorldClientSessionRegistry registry(bahamut::world::WorldAdmissionConfig{ false, false, 0, true });
    std::vector<std::uint8_t>                  sessionFramePayload(0x20, 0);
    const std::string                          digits = "000000000256";
    std::copy(digits.begin(), digits.end(), sessionFramePayload.begin() + 4);
    const auto sessionFrame = bahamut::protocol::MakeDirectSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::SessionId), 0, sessionFramePayload);
    REQUIRE(sessionFrame.has_value());

    const auto original = registry.ApplySessionId(*sessionFrame, bahamut::protocol::ConnectionType::Zone, records[0].id, routes);
    REQUIRE(original.backendSend.has_value());
    const auto          begin       = std::get<bahamut::ipc::SessionBegin>(original.backendSend->message);
    const std::uint32_t characterId = begin.sessionId;
    REQUIRE(runtime.ProcessSessionBegin(begin).error == bahamut::map::MapRuntimeError::None);
    const std::string oldKey = StoredSessionKey(characterId);
    {
        auto* session = runtime.Sessions().GetSession(characterId);
        REQUIRE(session != nullptr);
        REQUIRE(session->character.has_value());
        session->character->position.x = 123.000F;
    }
    const auto lastPacket = std::chrono::steady_clock::now() - std::chrono::seconds(45);
    registry.NoteClientPacket({ original.channel, original.sessionId, original.admissionCredential, original.connectionGeneration }, lastPacket);

    bool absentMap       = false;
    bool heldTransaction = false;
    SECTION("failed final save")
    {
        database.db.onFailure(std::string(bahamut::map::kSavePlayerPositionSql), 1);
    }
    SECTION("absent map")
    {
        absentMap = true;
    }
    SECTION("retained transaction still in flight")
    {
        heldTransaction                                                  = true;
        runtime.Sessions().GetSession(characterId)->bazaarPurchaseSaving = true;
    }

    bahamut::tests::harness::ScopedMapEndpoint channelFixture{ runtime };
    auto&                                      outgoing = channelFixture;
    channelFixture.AttachExisting();
    const auto answer = [&](const bahamut::ipc::SessionEnd& end)
    {
        channelFixture.Deliver(bahamut::ipc::SessionEnd{ end });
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
        CHECK(confirmation->worldRegistrationGeneration == begin.worldRegistrationGeneration);
        return *confirmation;
    };

    const auto waiting = registry.ApplySessionId(*sessionFrame, bahamut::protocol::ConnectionType::Zone, records[0].id, routes);
    REQUIRE(waiting.action == bahamut::world::WorldClientSessionAction::WaitingForSave);
    REQUIRE(waiting.backendSend.has_value());
    const bahamut::world::WorldPeerChannel identity{ waiting.channel, waiting.sessionId, waiting.admissionCredential, waiting.connectionGeneration };
    if (!absentMap)
    {
        const auto failed = answer(std::get<bahamut::ipc::SessionEnd>(waiting.backendSend->message));
        REQUIRE(failed.errorCode != 0);
        REQUIRE(registry.ApplyBackendSessionEndConfirm(failed, routes).Succeeded());
    }
    CHECK(runtime.Sessions().Contains(characterId) == (absentMap || heldTransaction));

    const auto held = registry.ResumeWaitingAdmission(identity, routes, lastPacket + std::chrono::seconds(59));
    CHECK(held.action == bahamut::world::WorldClientSessionAction::WaitingForSave);
    CHECK(registry.GetRetiringMapOwner(characterId) != nullptr);
    CHECK(registry.GetZoneSession(characterId) == nullptr);
    CHECK(StoredSessionKey(characterId) == oldKey);

    std::optional<bahamut::world::WorldClientSessionPlan> released;
    if (heldTransaction)
    {
        // World never queues behind the row; the admission waits for the writer to finish.
        HeldCharacterRow row(characterId);
        const auto       busy = registry.ResumeWaitingAdmission(identity, routes, lastPacket + std::chrono::seconds(60));
        CHECK(busy.action == bahamut::world::WorldClientSessionAction::WaitingForSave);
        CHECK(registry.GetZoneSession(characterId) == nullptr);
        row.Release();
        CHECK(StoredSessionKey(characterId) == oldKey);
        released = registry.ResumeWaitingAdmission(identity, routes, lastPacket + std::chrono::seconds(61));
    }
    else
    {
        released = registry.ResumeWaitingAdmission(identity, routes, lastPacket + std::chrono::seconds(60));
    }
    REQUIRE(released->action == bahamut::world::WorldClientSessionAction::SessionStarted);
    REQUIRE(released->backendSend.has_value());
    const auto replacement = std::get<bahamut::ipc::SessionBegin>(released->backendSend->message);
    CHECK(replacement.worldRegistrationGeneration != begin.worldRegistrationGeneration);
    CHECK(registry.GetRetiringMapOwner(characterId) == nullptr);
    CHECK(registry.SupersededMapOwnerCount(characterId) == 1);
    CHECK(StoredSessionKey(characterId) != oldKey);

    // The replacement writes its own state before any late retained save arrives.
    auto& replacementRuntime = absentMap ? replacementMap : runtime;
    if (heldTransaction)
    {
        runtime.Sessions().GetSession(characterId)->bazaarPurchaseSaving = false;
    }
    else
    {
        if (absentMap)
        {
            REQUIRE(replacementRuntime.ProcessSessionBegin(replacement).error == bahamut::map::MapRuntimeError::None);
        }
        else
        {
            channelFixture.Deliver(replacement);
            const auto replies = channelFixture.TakePublished();
            REQUIRE(std::any_of(replies.begin(), replies.end(), [&](const auto& reply)
                                {
                                    const auto* confirm = std::get_if<bahamut::ipc::SessionBeginConfirm>(&reply.message);
                                    return confirm && confirm->errorCode == 0 && reply.scope.worldRegistrationGeneration == replacement.worldRegistrationGeneration;
                                }));
        }
    }
    REQUIRE(bahamut::db::PreparedStmt("UPDATE chara SET position_x = ? WHERE id = ?", 777.000F, characterId) != nullptr);

    // The superseded End never stops retrying, and its late saves cannot land.
    const auto retries = registry.RetryPeriodicRetiringMapOwners(endpoint, lastPacket + std::chrono::seconds(70));
    REQUIRE(retries.size() == 1);
    const auto lateEnd = std::get<bahamut::ipc::SessionEnd>(retries.front().message);
    CHECK(lateEnd.worldRegistrationGeneration == begin.worldRegistrationGeneration);
    if (!absentMap)
    {
        const auto captured = bahamut::ipc::DecodeEnvelope(channelFixture.Encode(lateEnd));
        REQUIRE(captured);
        auto altered = *captured;
        ++std::get<bahamut::ipc::SessionEnd>(altered.message).destination.destinationZoneId;
        const auto alteredBytes = bahamut::ipc::EncodeEnvelope(altered.scope, altered.message);
        REQUIRE(alteredBytes);
        // An End older than the live replacement is answered, never applied: it may read ownership
        // but writes nothing, and a malformed one earns no success confirmation.
        const auto calls       = database.db.calls().size();
        const auto writesSince = [&]
        {
            return std::count_if(database.db.calls().begin() + static_cast<std::ptrdiff_t>(calls), database.db.calls().end(), [](const auto& call)
                                 {
                                     return !call.query.starts_with("SELECT");
                                 });
        };
        REQUIRE(channelFixture.Receive(*alteredBytes));
        channelFixture.PumpIncoming(channelFixture.now);
        for (const auto& reply : channelFixture.TakePublished())
        {
            const auto* confirm = std::get_if<bahamut::ipc::SessionEndConfirm>(&reply.message);
            CHECK((confirm == nullptr || confirm->errorCode != 0));
        }
        CHECK(writesSince() == 0);

        altered = *captured;
        ++altered.scope.attachmentGeneration;
        const auto staleBytes = bahamut::ipc::EncodeEnvelope(altered.scope, altered.message);
        REQUIRE(staleBytes);
        REQUIRE(channelFixture.Receive(*staleBytes));
        channelFixture.PumpIncoming(channelFixture.now);
        static_cast<void>(channelFixture.TakePublished());
        CHECK(writesSince() == 0);
        REQUIRE(runtime.Sessions().Contains(characterId));
        // The held-transaction run never delivers the replacement Begin here, so its live session
        // is still the retained original; either way the replayed Ends leave the live one alone.
        const auto liveGeneration = heldTransaction ? begin.worldRegistrationGeneration : replacement.worldRegistrationGeneration;
        CHECK(runtime.Sessions().GetSession(characterId)->worldRegistrationGeneration == liveGeneration);
    }
    const auto confirmed = answer(lateEnd);
    CHECK(confirmed.errorCode == 0);
    const auto repeated = answer(lateEnd);
    CHECK(bahamut::ipc::ToBytes(repeated) == bahamut::ipc::ToBytes(confirmed));
    if (!absentMap && !heldTransaction)
    {
        channelFixture.Deliver(bahamut::ipc::MapDrainPendingSends{ characterId });
        const auto currentReplies = channelFixture.TakePublished();
        REQUIRE(currentReplies.size() == 1);
        CHECK(currentReplies.front().scope.worldRegistrationGeneration == replacement.worldRegistrationGeneration);
        CHECK(std::holds_alternative<bahamut::ipc::ClientBoundPackets>(currentReplies.front().message));
    }
    if (absentMap || heldTransaction)
    {
        CHECK_FALSE(runtime.Sessions().Contains(characterId));
    }
    REQUIRE(runtime.Movement().FlushDirtyPositions().Succeeded());
    REQUIRE(registry.ApplyBackendSessionEndConfirm(confirmed, routes).Succeeded());
    CHECK(registry.SupersededMapOwnerCount(characterId) == 0);
    REQUIRE(registry.GetZoneSession(characterId) != nullptr);
    CHECK(registry.GetZoneSession(characterId)->registrationGeneration == replacement.worldRegistrationGeneration);

    if (heldTransaction)
    {
        REQUIRE(runtime.ProcessSessionBegin(replacement).error == bahamut::map::MapRuntimeError::None);
    }
    const auto saved = bahamut::map::LoadCharacterCore(characterId);
    REQUIRE(saved.Succeeded());
    REQUIRE(saved.character.has_value());
    CHECK(saved.character->position.x == 777.000F);
    REQUIRE(replacementRuntime.Sessions().GetSession(characterId) != nullptr);
    CHECK(replacementRuntime.Sessions().GetSession(characterId)->worldRegistrationGeneration == replacement.worldRegistrationGeneration);
}

TEST_CASE("Clean logout removes the session row and rejects later writers", "[map][world][session][ipc][map-runtime-stalled-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase database(MakeCharacter());
    auto                                                      zones = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zones);
    runtime.EnableCharacterSessionOwnership();
    const bahamut::ZoneEndpoint                  endpoint{ "127.0.0.1", 1989 };
    const std::vector<bahamut::ServerZoneRecord> records{ { MakeCharacter().EffectiveZoneId(), endpoint } };
    const auto                                   built = bahamut::world::BuildRouteTable(records);
    REQUIRE(built.table.has_value());
    const auto&                                routes = *built.table;
    bahamut::world::WorldClientSessionRegistry registry(bahamut::world::WorldAdmissionConfig{ false, false, 0, true });
    std::vector<std::uint8_t>                  sessionFramePayload(0x20, 0);
    const std::string                          digits = "000000000256";
    std::copy(digits.begin(), digits.end(), sessionFramePayload.begin() + 4);
    const auto sessionFrame = bahamut::protocol::MakeDirectSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::SessionId), 0, sessionFramePayload);
    REQUIRE(sessionFrame.has_value());

    const auto login = registry.ApplySessionId(*sessionFrame, bahamut::protocol::ConnectionType::Zone, records[0].id, routes);
    REQUIRE(login.backendSend.has_value());
    const auto          begin       = std::get<bahamut::ipc::SessionBegin>(login.backendSend->message);
    const std::uint32_t characterId = begin.sessionId;
    REQUIRE(runtime.ProcessSessionBegin(begin).error == bahamut::map::MapRuntimeError::None);
    const std::string stored = StoredSessionKey(characterId);
    REQUIRE(stored.size() == bahamut::crypto::kCharacterSessionKeySize);

    const auto disconnect = registry.ApplyClientDisconnect(characterId);
    REQUIRE(disconnect.backendSend.has_value());
    bahamut::tests::harness::ScopedMapEndpoint channelFixture{ runtime };
    auto&                                      outgoing = channelFixture;
    channelFixture.AttachExisting();
    channelFixture.Deliver(bahamut::ipc::SessionEnd{ std::get<bahamut::ipc::SessionEnd>(disconnect.backendSend->message) });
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
    REQUIRE(confirmation->errorCode == 0);
    REQUIRE(registry.ApplyBackendSessionEndConfirm(*confirmation, routes).Succeeded());
    CHECK(registry.GetRetiringMapOwner(characterId) == nullptr);

    auto rows = bahamut::db::PreparedStmt(std::string(bahamut::map::kReadCharacterSessionKeySql), characterId);
    REQUIRE(rows != nullptr);
    CHECK_FALSE(rows->Next());

    // A writer still holding the ended login's key finds no row and saves nothing.
    bahamut::crypto::CharacterSessionKey endedKey{};
    std::copy(stored.begin(), stored.end(), endedKey.begin());
    bahamut::map::CharacterSessionKeys keys;
    keys.Record(characterId, endedKey);
    const bahamut::map::ActiveCharacterSessionKeys active(&keys);
    CHECK(bahamut::map::ReadCharacterSessionOwnership(characterId) == bahamut::map::CharacterSessionOwnership::Superseded);
    const auto save = bahamut::map::RunOwnedCharacterSave(characterId, []
                                                          {
                                                              return bahamut::map::CharacterSaveResult{};
                                                          });
    CHECK_FALSE(save.Succeeded());
}

TEST_CASE("Same-map replacement saves its own title and drops the stale move", "[map][world][session][map-runtime-stalled-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase database(MakeCharacter());
    auto                                                      zones = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zones);
    runtime.EnableCharacterSessionOwnership();
    const bahamut::ZoneEndpoint                  endpoint{ "127.0.0.1", 1989 };
    const std::vector<bahamut::ServerZoneRecord> records{ { MakeCharacter().EffectiveZoneId(), endpoint } };
    const auto                                   built = bahamut::world::BuildRouteTable(records);
    REQUIRE(built.table.has_value());
    const auto&                                routes = *built.table;
    bahamut::world::WorldClientSessionRegistry registry(bahamut::world::WorldAdmissionConfig{ false, false, 0, true });
    std::vector<std::uint8_t>                  sessionFramePayload(0x20, 0);
    const std::string                          digits = "000000000256";
    std::copy(digits.begin(), digits.end(), sessionFramePayload.begin() + 4);
    const auto sessionFrame = bahamut::protocol::MakeDirectSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::SessionId), 0, sessionFramePayload);
    REQUIRE(sessionFrame.has_value());

    const auto original = registry.ApplySessionId(*sessionFrame, bahamut::protocol::ConnectionType::Zone, records[0].id, routes);
    REQUIRE(original.backendSend.has_value());
    const auto          begin       = std::get<bahamut::ipc::SessionBegin>(original.backendSend->message);
    const std::uint32_t characterId = begin.sessionId;
    REQUIRE(runtime.ProcessSessionBegin(begin).error == bahamut::map::MapRuntimeError::None);
    const auto lastPacket = std::chrono::steady_clock::now() - std::chrono::seconds(45);
    registry.NoteClientPacket({ original.channel, original.sessionId, original.admissionCredential, original.connectionGeneration }, lastPacket);

    // The older session stays live on this Map; its End is never answered.
    const auto waiting = registry.ApplySessionId(*sessionFrame, bahamut::protocol::ConnectionType::Zone, records[0].id, routes);
    REQUIRE(waiting.action == bahamut::world::WorldClientSessionAction::WaitingForSave);
    const bahamut::world::WorldPeerChannel identity{ waiting.channel, waiting.sessionId, waiting.admissionCredential, waiting.connectionGeneration };
    const auto                             released = registry.ResumeWaitingAdmission(identity, routes, lastPacket + std::chrono::seconds(60));
    REQUIRE(released.action == bahamut::world::WorldClientSessionAction::SessionStarted);
    REQUIRE(released.backendSend.has_value());
    const auto replacement = std::get<bahamut::ipc::SessionBegin>(released.backendSend->message);

    // The older login's unsaved move is lost, not applied by the replacement.
    const double stored = runtime.Sessions().GetSession(characterId)->character->position.x;
    REQUIRE(runtime.Movement().MovePlayerWithinZone(characterId, bahamut::map::CharacterPosition{ stored + 50.000, 0.000, 0.000, 0.000 }).Succeeded());
    // An unavailable stored title makes the replacement's load write it back to 0.
    REQUIRE(bahamut::db::PreparedStmt("UPDATE chara SET current_title = ? WHERE id = ?", 99U, characterId) != nullptr);
    REQUIRE(runtime.ProcessSessionBegin(replacement).error == bahamut::map::MapRuntimeError::None);
    const auto* session = runtime.Sessions().GetSession(characterId);
    REQUIRE(session != nullptr);
    CHECK(session->worldRegistrationGeneration == replacement.worldRegistrationGeneration);
    CHECK(session->character->currentTitle == 0U);
    CHECK(session->character->position.x == stored);
    REQUIRE(runtime.Movement().FlushDirtyPositions().Succeeded());
    auto rows = bahamut::db::PreparedStmt("SELECT current_title FROM chara WHERE id = ?", characterId);
    REQUIRE(rows != nullptr);
    REQUIRE(rows->Next());
    CHECK(rows->Get<std::uint32_t>("current_title") == 0U);
}

TEST_CASE("Superseded End completes beside the live replacement on Map", "[map][world][session][ipc][map-runtime-stalled-session]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase database(MakeCharacter());
    auto                                                      zones = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zones);
    runtime.EnableCharacterSessionOwnership();
    const bahamut::ZoneEndpoint                  endpoint{ "127.0.0.1", 1989 };
    const std::vector<bahamut::ServerZoneRecord> records{ { MakeCharacter().EffectiveZoneId(), endpoint } };
    const auto                                   built = bahamut::world::BuildRouteTable(records);
    REQUIRE(built.table.has_value());
    const auto&                                                                    routes = *built.table;
    bahamut::world::WorldClientSessionRegistry                                     registry(bahamut::world::WorldAdmissionConfig{ false, false, 0, true });
    std::unordered_map<std::string, std::uint32_t>                                 sessions;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              channels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pending;
    bahamut::world::WorldIpcContext                                                context{ registry, routes, sessions, channels, pending };
    bahamut::tests::harness::ScopedIpcFixture                                      fixture(runtime);
    fixture.Establish(context);
    const auto settle = [&]
    {
        fixture.FlushWorld();
        fixture.client.PumpIncoming(fixture.now);
        fixture.FlushMap();
        fixture.server.PumpIncoming(context, fixture.now, [](const std::string&)
                                    {
                                    });
    };

    std::vector<std::uint8_t> sessionFramePayload(0x20, 0);
    const std::string         digits = "000000000256";
    std::copy(digits.begin(), digits.end(), sessionFramePayload.begin() + 4);
    const auto sessionFrame = bahamut::protocol::MakeDirectSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::SessionId), 0, sessionFramePayload);
    REQUIRE(sessionFrame.has_value());

    // The older login is live and confirmed on Map and World.
    const auto original = registry.ApplySessionId(*sessionFrame, bahamut::protocol::ConnectionType::Zone, records[0].id, routes);
    REQUIRE(original.backendSend.has_value());
    const auto          oldScope    = original.backendSend->scope;
    const std::uint32_t characterId = std::get<bahamut::ipc::SessionBegin>(original.backendSend->message).sessionId;
    REQUIRE(fixture.server.PublishBackendSend(context, *original.backendSend) == bahamut::ipc::PublicationResult::Queued);
    settle();
    settle();
    REQUIRE(runtime.Sessions().Contains(characterId));
    REQUIRE(registry.GetZoneSession(characterId) != nullptr);
    REQUIRE(registry.GetZoneSession(characterId)->attachmentConfirmed);

    // Its End is lost, and the stalled login is released for a replacement.
    const auto lastPacket = std::chrono::steady_clock::now() - std::chrono::seconds(45);
    registry.NoteClientPacket({ original.channel, original.sessionId, original.admissionCredential, original.connectionGeneration }, lastPacket);
    const auto waiting = registry.ApplySessionId(*sessionFrame, bahamut::protocol::ConnectionType::Zone, records[0].id, routes);
    REQUIRE(waiting.action == bahamut::world::WorldClientSessionAction::WaitingForSave);
    const bahamut::world::WorldPeerChannel identity{ waiting.channel, waiting.sessionId, waiting.admissionCredential, waiting.connectionGeneration };
    const auto                             released = registry.ResumeWaitingAdmission(identity, routes, lastPacket + std::chrono::seconds(60));
    REQUIRE(released.action == bahamut::world::WorldClientSessionAction::SessionStarted);
    REQUIRE(released.backendSend.has_value());
    const auto replacementScope = released.backendSend->scope;
    REQUIRE(replacementScope.worldRegistrationGeneration != oldScope.worldRegistrationGeneration);
    REQUIRE(registry.SupersededMapOwnerCount(characterId) == 1);

    // Map admits the replacement, but its Begin confirmation is still on the wire.
    REQUIRE(fixture.server.PublishBackendSend(context, *released.backendSend) == bahamut::ipc::PublicationResult::Queued);
    fixture.FlushWorld();
    fixture.client.PumpIncoming(fixture.now);
    REQUIRE(runtime.Sessions().GetSession(characterId) != nullptr);
    REQUIRE(runtime.Sessions().GetSession(characterId)->worldRegistrationGeneration == replacementScope.worldRegistrationGeneration);

    // The superseded owner retries its End next to the live replacement; only Map can confirm it.
    const auto retries = registry.RetryPeriodicRetiringMapOwners(endpoint, lastPacket + std::chrono::seconds(70));
    REQUIRE(retries.size() == 1);
    CHECK(retries.front().scope == oldScope);
    REQUIRE(fixture.server.PublishBackendSend(context, retries.front()) == bahamut::ipc::PublicationResult::Queued);
    fixture.FlushWorld();
    fixture.client.PumpIncoming(fixture.now);
    fixture.accepted.clear();
    fixture.FlushMap();
    bool endConfirmed = false;
    for (const auto& bytes : fixture.accepted)
    {
        if (const auto confirm = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::SessionEndConfirm>(bytes))
        {
            const auto envelope = bahamut::ipc::DecodeEnvelope(bytes);
            REQUIRE(envelope);
            endConfirmed = confirm->errorCode == 0 && envelope->scope == oldScope &&
                           confirm->worldRegistrationGeneration == oldScope.worldRegistrationGeneration;
        }
    }
    CHECK(endConfirmed);
    fixture.server.PumpIncoming(context, fixture.now, [](const std::string&)
                                {
                                });

    // Map kept the replacement, and World resolved the old owner while keeping the replacement's binding.
    CHECK(runtime.Sessions().Contains(characterId));
    CHECK(runtime.Sessions().GetSession(characterId)->worldRegistrationGeneration == replacementScope.worldRegistrationGeneration);
    CHECK(registry.SupersededMapOwnerCount(characterId) == 0);
    const auto* replacement = registry.GetZoneSession(characterId);
    REQUIRE(replacement != nullptr);
    CHECK(replacement->attachmentScope == replacementScope);
    CHECK(replacement->attachmentConfirmed);
}
