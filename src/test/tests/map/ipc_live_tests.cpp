#include "harness/starter_actions.h"
#include "map_runtime_tests_common.h"

#include "harness/scoped_ipc_fixture.h"
#include "map/client_send_assembly.h"
#include "world/listener_handlers.h"
#include "world/world_packet_processor.h"

#include <catch2/catch_test_macros.hpp>

namespace
{

struct LiveSpawnFixture
{
    std::vector<bahamut::test::TestChar>                                           characters;
    bahamut::map::ZoneRegistry                                                     zones = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                                                 runtime{ zones };
    bahamut::world::WorldClientSessionRegistry                                     registry;
    const bahamut::world::RouteTable                                               routes = *bahamut::world::BuildRouteTable(
                                                                                                 std::vector<bahamut::ServerZoneRecord>{ { 23001, bahamut::ZoneEndpoint{ "127.0.0.1", 1989 } } })
                                                                                                 .table;
    std::unordered_map<std::string, std::uint32_t>                                 sessions;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              channels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pending;
    bahamut::world::WorldIpcContext                                                context{ registry, routes, sessions, channels, pending };
    bahamut::tests::harness::ScopedIpcFixture                                      ipc{ runtime };

    LiveSpawnFixture()
    {
        for (const auto id : { 0x100U, 0x200U })
        {
            auto character = MakeCharacter();
            character.id   = id;
            characters.push_back(bahamut::test::TestChar::Create(std::move(character)));
        }
        ipc.Establish(context);
        Login(0x100);
    }

    static bahamut::net::TcpPeer Peer(std::uint32_t id)
    {
        return { "127.0.0.1", static_cast<std::uint16_t>(id) };
    }

    static std::string Key(std::uint32_t id)
    {
        return bahamut::net::FormatTcpPeer(Peer(id));
    }

    void Exchange()
    {
        ipc.FlushWorld();
        ipc.client.PumpIncoming(ipc.now);
        ipc.FlushMap();
        ipc.server.PumpIncoming(context, ipc.now, [](const std::string&)
                                {
                                });
    }

    void Consume(std::uint32_t id)
    {
        if (const auto row = pending.find(Key(id)); row != pending.end())
        {
            REQUIRE(row->second.pendingBurstReplies == 0);
            // World serves one deferred packet per call; drain the row as a polling client would.
            for (std::size_t served = 0; served < 256 && bahamut::world::BuildPendingBackendResponse(Peer(id), pending, &registry, &channels); ++served)
            {
            }
        }
    }

    bahamut::ipc::IpcScope Begin(std::uint32_t id)
    {
        std::vector<std::uint8_t> payload(0x20, 0);
        auto                      digits = std::to_string(id);
        digits.insert(digits.begin(), 12 - digits.size(), '0');
        std::copy(digits.begin(), digits.end(), payload.begin() + 4);
        const auto sessionFrame = bahamut::protocol::MakeDirectSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::SessionId), 0, payload);
        REQUIRE(sessionFrame);
        const auto admission = registry.ApplySessionId(*sessionFrame, bahamut::protocol::ConnectionType::Zone, 23001, routes);
        REQUIRE(admission.Succeeded());
        REQUIRE(admission.backendSend);
        sessions[Key(id)] = id;
        channels[Key(id)] = { bahamut::world::WorldClientChannel::Zone, id, admission.admissionCredential, admission.connectionGeneration };
        REQUIRE(ipc.server.PublishBackendSend(context, *admission.backendSend) == bahamut::ipc::PublicationResult::Queued);
        REQUIRE(pending.at(Key(id)).pendingBurstReplies == 1);
        return admission.backendSend->scope;
    }

    void Login(std::uint32_t id)
    {
        static_cast<void>(Begin(id));
        Exchange();
        REQUIRE(registry.GetZoneSession(id));
        REQUIRE(registry.GetZoneSession(id)->attachmentConfirmed);
        Consume(id);
        Relay(id, *BuildLanguageCodePacket(id, 1));
        Relay(id, *BuildZoneInCompletePacket(id, 1, 0));
        REQUIRE(runtime.Sessions().GetSession(id)->zoneInComplete);
    }

    void Relay(std::uint32_t id, const bahamut::protocol::SubPacket& packet)
    {
        const std::vector<bahamut::protocol::SubPacket> packets{ packet };
        const auto                                      base = bahamut::protocol::MakeBasePacket(bahamut::protocol::ConnectionType::Zone, true, packets, 23001);
        REQUIRE(base);
        const auto bytes = bahamut::protocol::SerializeBasePacket(*base);
        REQUIRE(bytes);
        const auto processed = bahamut::world::ProcessWorldClientBasePacket(*bytes, registry, routes, 23001, channels.at(Key(id)));
        REQUIRE(processed.Succeeded());
        static_cast<void>(ipc.server.DispatchScopedBackendSends(context, processed.backendSends));
        Exchange();
        Consume(id);
    }
};

} // namespace

TEST_CASE("IPC spawn burst survives two failed production sends", "[map][world][ipc][ipc-live]")
{
    using namespace bahamut;
    LiveSpawnFixture fixture;
    fixture.Login(0x200);
    fixture.Consume(0x100);
    REQUIRE(fixture.runtime.HasPendingSessionSends(0x100));
    const auto scope        = fixture.registry.CaptureIpcScope(0x100);
    const auto registration = fixture.runtime.Sessions().GetSession(0x100)->registrationGeneration;
    const auto drain        = world::BuildPendingSendDrainBackendSend(0x100, fixture.registry.GetZoneSession(0x100), true);
    REQUIRE(drain);
    REQUIRE(fixture.ipc.server.PublishBackendSend(fixture.context, *drain) == ipc::PublicationResult::Queued);
    REQUIRE(fixture.pending.at(fixture.Key(0x100)).pendingBurstReplies == 1);
    fixture.ipc.FlushWorld();
    fixture.ipc.client.PumpIncoming(fixture.ipc.now);
    REQUIRE_FALSE(fixture.runtime.HasPendingSessionSends(0x100));
    fixture.ipc.attempts.clear();
    fixture.ipc.accepted.clear();
    std::size_t failures = 2;
    fixture.ipc.send     = [&](std::span<const std::uint8_t>)
    {
        if (failures != 0)
        {
            --failures;
            return ipc::SendResult::WouldBlock;
        }
        return ipc::SendResult::Accepted;
    };
    fixture.ipc.FlushMap();
    fixture.ipc.FlushMap();
    REQUIRE(fixture.ipc.accepted.empty());
    REQUIRE(fixture.pending.at(fixture.Key(0x100)).backendClientSends.empty());
    REQUIRE(fixture.pending.at(fixture.Key(0x100)).pendingBurstReplies == 1);
    ++fixture.ipc.now;
    fixture.ipc.FlushMap();
    fixture.ipc.server.PumpIncoming(fixture.context, fixture.ipc.now, [](const std::string&)
                                    {
                                    });
    REQUIRE(fixture.ipc.attempts.size() == 3);
    CHECK(fixture.ipc.attempts[0] == fixture.ipc.attempts[1]);
    CHECK(fixture.ipc.attempts[0] == fixture.ipc.attempts[2]);
    REQUIRE(fixture.ipc.accepted.size() == 1);
    const auto envelope = ipc::DecodeEnvelope(fixture.ipc.accepted.front());
    REQUIRE(envelope);
    CHECK(envelope->scope == scope);
    CHECK(fixture.registry.CaptureIpcScope(0x100) == scope);
    CHECK(fixture.runtime.Sessions().GetSession(0x100)->registrationGeneration == registration);
    const auto& response = fixture.pending.at(fixture.Key(0x100));
    CHECK(response.pendingBurstReplies == 0);
    const auto add         = FindOpcodeIndex(response.backendClientSends, protocol::MapServerOpcode::AddActor);
    const auto instantiate = FindOpcodeIndex(response.backendClientSends, protocol::MapServerOpcode::ActorInstantiate);
    REQUIRE(add);
    REQUIRE(instantiate);
    CHECK(*add < *instantiate);
    CHECK(response.backendClientSends[*add].header.sourceId == 0x200);
    CHECK(std::count_if(response.backendClientSends.begin(), response.backendClientSends.end(), [](const auto& packet)
                        {
                            return packet.GameOpcode() == static_cast<std::uint16_t>(protocol::MapServerOpcode::AddActor) && packet.header.sourceId == 0x200;
                        }) == 1);
    const auto parsed = protocol::ParseSubPacketStream(std::get<ipc::ClientBoundPackets>(envelope->message).stream);
    REQUIRE(parsed.Succeeded());
    CHECK(map::SerializeSubPackets(parsed.packets) == map::SerializeSubPackets(response.backendClientSends));
    fixture.ipc.FlushMap();
    CHECK(fixture.ipc.accepted.size() == 1);
}

TEST_CASE("IPC replacement before production retry rejects the old burst", "[map][world][ipc][ipc-live]")
{
    using namespace bahamut;
    LiveSpawnFixture fixture;
    fixture.Login(0x200);
    REQUIRE(fixture.runtime.HasPendingSessionSends(0x100));
    const auto oldScope = fixture.registry.CaptureIpcScope(0x100);
    const auto drain    = world::BuildPendingSendDrainBackendSend(0x100, fixture.registry.GetZoneSession(0x100), true);
    REQUIRE(drain);
    REQUIRE(fixture.ipc.server.PublishBackendSend(fixture.context, *drain) == ipc::PublicationResult::Queued);
    fixture.ipc.FlushWorld();
    fixture.ipc.client.PumpIncoming(fixture.ipc.now);
    REQUIRE_FALSE(fixture.runtime.HasPendingSessionSends(0x100));
    fixture.ipc.attempts.clear();
    fixture.ipc.accepted.clear();
    fixture.ipc.send = [](auto)
    {
        return ipc::SendResult::WouldBlock;
    };
    fixture.ipc.FlushMap();
    fixture.ipc.FlushMap();
    REQUIRE(fixture.ipc.attempts.size() == 2);
    REQUIRE(fixture.ipc.accepted.empty());
    std::unordered_map<std::string, world::WorldPeerActivity> activity;
    auto                                                      closePlan = world::HandleWorldPeerDisconnect(fixture.Key(0x100), fixture.registry, fixture.sessions, fixture.channels, fixture.pending, activity);
    REQUIRE(closePlan.backendSend);
    REQUIRE(fixture.ipc.server.PublishBackendSend(fixture.context, *closePlan.backendSend) == ipc::PublicationResult::Queued);
    const auto deliver = [&](const ipc::IpcScope& scope, ipc::AnyMessage message)
    {
        const auto bytes = ipc::EncodeEnvelope(scope, message);
        REQUIRE(bytes);
        REQUIRE(fixture.ipc.worldTransport->Receive(fixture.ipc.mapPeer, *bytes));
        fixture.ipc.server.PumpIncoming(fixture.context, fixture.ipc.now, [](const std::string&)
                                        {
                                        });
    };
    deliver(oldScope, ipc::SessionEndConfirm{ 0x100, 0, 0, oldScope.worldRegistrationGeneration });
    REQUIRE_FALSE(fixture.registry.GetRetiringMapOwner(0x100));
    const auto current = fixture.Begin(0x100);
    REQUIRE(current.worldRegistrationGeneration != oldScope.worldRegistrationGeneration);
    const auto heldBytes = world::PendingBackendResponseHeldBytes(fixture.pending.at(fixture.Key(0x100)));
    const auto replies   = fixture.pending.at(fixture.Key(0x100)).pendingBurstReplies;
    fixture.ipc.send     = {};
    fixture.ipc.FlushMap();
    fixture.ipc.server.PumpIncoming(fixture.context, fixture.ipc.now, [](const std::string&)
                                    {
                                    });
    REQUIRE(fixture.ipc.accepted.size() == 1);
    CHECK(fixture.ipc.accepted.front() == fixture.ipc.attempts.front());
    CHECK(fixture.pending.at(fixture.Key(0x100)).pendingBurstReplies == replies);
    CHECK(world::PendingBackendResponseHeldBytes(fixture.pending.at(fixture.Key(0x100))) == heldBytes);
    deliver(oldScope, ipc::ClientBoundPackets{ 0x100, {}, false });
    deliver(oldScope, ipc::PartyLeave{ 0x100 });
    CHECK(fixture.registry.CaptureIpcScope(0x100) == current);
    CHECK_FALSE(fixture.registry.GetZoneSession(0x100)->attachmentConfirmed);
    CHECK(fixture.pending.at(fixture.Key(0x100)).pendingBurstReplies == replies);
    CHECK(world::PendingBackendResponseHeldBytes(fixture.pending.at(fixture.Key(0x100))) == heldBytes);
    deliver(current, ipc::ClientBoundPackets{ 0x100, {}, false });
    CHECK(fixture.pending.at(fixture.Key(0x100)).pendingBurstReplies == replies - 1);
    deliver(current, ipc::SessionBeginConfirm{ 0x100 });
    CHECK(fixture.registry.GetZoneSession(0x100)->attachmentConfirmed);
    fixture.ipc.FlushMap();
    CHECK(fixture.ipc.accepted.size() == 1);
}
