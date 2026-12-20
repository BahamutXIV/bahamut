#include <catch2/catch_test_macros.hpp>

#include "harness/scoped_ipc_fixture.h"
#include "harness/starter_actions.h"

#include "actor/static_actors.h"
#include "actor/status_effect_container.h"
#include "common/db/fake_database.h"
#include "harness/character_interface_database.h"
#include "harness/event_packet_harness.h"
#include "inventory/item_package.h"
#include "ipc.h"
#include "ipc_client.h"
#include "lua/lua_host.h"
#include "lua/lua_host_runtime.h"
#include "map_runtime.h"
#include "map_runtime_movement.h"
#include "parameter_data.h"
#include "protocol/base_packet.h"
#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"
#include "route/character_zone.h"
#include "transports/airship_persistence.h"
#include "world/client_session.h"
#include "world/ipc_server.h"
#include "world/listener_handlers.h"
#include "world/world_packet_processor.h"
#include "world/world_session_key.h"
#include "zone/zone_record.h"
#include "zone/zone_registry.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{

constexpr std::uint32_t     kCharacter = 0x380;
const bahamut::ZoneEndpoint kMapA{ "127.0.0.1", 1989 };
const bahamut::ZoneEndpoint kMapB{ "127.0.0.2", 1989 };
// Hand-built confirms name a World, as every World-built confirm does.
const bahamut::ipc::AdmissionId kTestWorld{ 0x5757, 0x5858 };

bahamut::map::CharacterCore BarrierCharacter()
{
    bahamut::map::CharacterCore character;
    character.id                        = kCharacter;
    character.name                      = "Barrier";
    character.currentZoneId             = 23001;
    character.tribe                     = 1;
    character.parameters.mainSkill      = bahamut::ClassId::Thm;
    character.parameters.mainSkillLevel = 17;
    character.classLevels.thm           = 17;
    character.currentJob                = bahamut::ClassId::Thm;
    return character;
}

bahamut::map::ZoneRegistry BarrierZones(std::uint32_t id, std::optional<std::uint32_t> additional = std::nullopt)
{
    bahamut::map::ZoneDefinition zone;
    zone.id        = id;
    zone.zoneName  = "sea0Field01";
    zone.regionId  = 101;
    zone.classPath = "/Area/Zone/ZoneMasterSeaS0";
    bahamut::map::ZoneRegistry zones;
    static_cast<void>(zones.AddZone(zone));
    if (additional)
    {
        zone.id = *additional;
        static_cast<void>(zones.AddZone(zone));
    }
    return zones;
}

bahamut::world::RouteTable BarrierRoutes(std::optional<bahamut::ZoneEndpoint> extra = std::nullopt, std::uint32_t destination = 184)
{
    std::vector<bahamut::ServerZoneRecord> records{ { 23001, kMapA }, { destination, kMapB } };
    if (extra)
    {
        records.push_back({ 166, *extra });
    }
    auto built = bahamut::world::BuildRouteTable(records);
    REQUIRE(built.Succeeded());
    return std::move(*built.table);
}

bahamut::protocol::SubPacket BarrierSessionFrame(std::uint32_t credential)
{
    std::vector<std::uint8_t> payload(0x20, 0);
    auto                      digits = std::to_string(credential);
    digits.insert(digits.begin(), 12 - digits.size(), '0');
    std::copy(digits.begin(), digits.end(), payload.begin() + 4);
    const auto packet = bahamut::protocol::MakeDirectSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::SessionId), 0, payload);
    REQUIRE(packet);
    return *packet;
}

class BarrierLua final : public bahamut::map::IMapLuaRuntime
{
public:
    std::uint32_t                             destination = 184;
    std::vector<bahamut::map::MapLuaHookKind> hooks;

    bahamut::map::MapLuaRuntimeStatus CallPlayerHook(
        bahamut::map::MapLuaHookKind hook, bahamut::map::MapSession& session, std::uint32_t zone, std::string_view) override
    {
        hooks.push_back(hook);
        bahamut::map::MapLuaRuntimeStatus status;
        status.hook              = hook;
        status.sessionId         = session.sessionId;
        status.characterId       = session.ActorId();
        status.sessionGeneration = session.registrationGeneration;
        status.zoneId            = zone;
        return status;
    }

    bahamut::map::MapLuaRuntimeStatus CallEventStartedHook(
        bahamut::map::MapSession& session, std::uint32_t zone, std::string_view name) override
    {
        auto status     = CallPlayerHook(bahamut::map::MapLuaHookKind::Event, session, zone, name);
        status.executed = true;
        bahamut::map::MapLuaRuntimeAction change;
        change.kind                = bahamut::map::MapLuaRuntimeActionKind::WorldManagerDoZoneChange;
        change.actorId             = session.ActorId();
        change.destinationZoneId   = destination;
        change.spawnType           = 1;
        change.destinationPosition = { 1.0F, 2.0F, 3.0F, 4.0F };
        status.runtimeActions.push_back(change);
        return status;
    }
};

bahamut::ipc::AdmissionStatus CurrentAdmissionStatus(bahamut::map::MapRuntime& runtime)
{
    const auto* session = runtime.Sessions().GetSession(kCharacter);
    return session ? session->admissionStatus : bahamut::ipc::AdmissionStatus{};
}

struct BarrierMap
{
    // Stands in for the cached database-writer flag the service reads.
    bool                                        writerOwned = true;
    bahamut::map::ZoneRegistry                  zones;
    BarrierLua                                  lua;
    bahamut::map::SeededMapRuntime              runtime{ zones, lua };
    bahamut::tests::harness::ScopedMapEndpoint  channelFixture{ runtime };
    bahamut::tests::harness::ScopedMapEndpoint& incoming = channelFixture;
    bahamut::tests::harness::ScopedMapEndpoint& outgoing = channelFixture;
    bahamut::map::IpcClient&                    client   = channelFixture.client;

    explicit BarrierMap(std::uint32_t zone, std::optional<std::uint32_t> additional = std::nullopt)
    : zones(BarrierZones(zone, additional))
    {
        runtime.ConfigureAdmissionBarrier([this]
                                          {
                                              return writerOwned;
                                          });
    }

    template <typename Message>
    void Pump(const Message& message)
    {
        REQUIRE(incoming.Receive(incoming.Encode(message)));
        channelFixture.PumpIncoming(bahamut::ipc::SteadyMillisecondsNow());
    }

    // Pumps with an explicit steady clock.
    template <typename Message>
    void PumpAt(std::uint64_t millis, const Message& message)
    {
        REQUIRE(incoming.Receive(incoming.Encode(message)));
        channelFixture.PumpIncoming(millis);
    }

    std::vector<std::vector<std::uint8_t>> Drain()
    {
        std::vector<std::vector<std::uint8_t>> result;
        std::vector<std::uint8_t>              frame;
        while (outgoing.TryTakePublished(frame))
        {
            result.push_back(std::move(frame));
        }
        return result;
    }

    // A refused handled message still owes World one empty client envelope.
    void RequireOneEmptyEnvelope()
    {
        const auto frames = Drain();
        REQUIRE(frames.size() == 1);
        const auto envelope = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::ClientBoundPackets>(frames.front());
        REQUIRE(envelope);
        REQUIRE(envelope->stream.empty());
    }

    template <typename Message>
    Message Take()
    {
        const auto result = TryTake<Message>();
        REQUIRE(result);
        return *result;
    }

    // Absent when the Map sent no such message.
    template <typename Message>
    std::optional<Message> TryTake()
    {
        std::optional<Message> result;
        for (const auto& frame : Drain())
        {
            if (const auto parsed = bahamut::tests::harness::EnvelopeBody<Message>(frame))
            {
                REQUIRE_FALSE(result);
                result = *parsed;
            }
            else
            {
                REQUIRE(bahamut::tests::harness::EnvelopeBody<bahamut::ipc::ClientBoundPackets>(frame));
            }
        }
        return result;
    }

    bahamut::ipc::WorldRequestZoneChange Produce(std::uint32_t destination)
    {
        lua.destination  = destination;
        const auto event = bahamut::tests::harness::BuildEventStartPacket(
            kCharacter, kCharacter, bahamut::map::kStaticActorIdBase | 0x00000300U, 0, 0, 2, "barrierZone", { 0x0F });
        REQUIRE(event);
        const auto stream = bahamut::protocol::SerializeSubPacket(*event);
        REQUIRE(stream);
        Pump(bahamut::ipc::ClientPacketRelay{ kCharacter, *stream, false });
        return Take<bahamut::ipc::WorldRequestZoneChange>();
    }
};

struct BarrierWorld
{
    // The production predicate reports a Pending airship claim or refund; tests choose directly.
    bool                                                                           barrierRequired = true;
    bahamut::world::WorldClientSessionRegistry                                     registry;
    bahamut::world::RouteTable                                                     routes;
    bahamut::tests::harness::ScopedWorldEndpoint                                   channelFixture{ routes };
    bahamut::tests::harness::ScopedWorldEndpoint&                                  incoming = channelFixture;
    bahamut::tests::harness::ScopedWorldEndpoint&                                  outgoing = channelFixture;
    bahamut::world::IpcServer&                                                     server   = channelFixture.server;
    std::unordered_map<std::string, std::uint32_t>                                 peers;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              channels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pending;
    bahamut::world::WorldIpcContext                                                context{ registry, routes, peers, channels, pending };
    bahamut::net::TcpPeer                                                          peer{ "192.0.2.80", 5000 };

    explicit BarrierWorld(std::optional<bahamut::ZoneEndpoint> extra       = std::nullopt,
                          bahamut::world::WorldAdmissionConfig admission   = {},
                          std::uint32_t                        destination = 184)
    : registry(admission)
    , routes(BarrierRoutes(std::move(extra), destination))
    {
        channelFixture.Establish(context);
        registry.SetAdmissionBarrierPredicate([this](std::uint32_t)
                                              {
                                                  return barrierRequired;
                                              });
    }

    static bahamut::ipc::Ipp Ipp(const bahamut::ZoneEndpoint& endpoint)
    {
        const auto ip = bahamut::ipc::ParseIp(endpoint.serverIp);
        REQUIRE(ip);
        return bahamut::ipc::Ipp{ *ip, endpoint.serverPort };
    }

    template <typename Message>
    void Pump(const bahamut::ZoneEndpoint& source, const Message& message)
    {
        const bool accepted = incoming.Receive({ Ipp(source), incoming.Encode(context, Ipp(source), message) });
        if (registry.CaptureIpcPeerScope(source).kind != bahamut::ipc::MessageScope::Peer)
        {
            REQUIRE_FALSE(accepted);
            return;
        }
        REQUIRE(accepted);
        channelFixture.PumpIncoming(context, 100);
    }

    void Tick(std::chrono::steady_clock::time_point now)
    {
        const auto millis = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
        channelFixture.PumpIncoming(context, static_cast<std::uint64_t>(millis));
    }

    std::vector<bahamut::ipc::IppMessage> Drain()
    {
        std::vector<bahamut::ipc::IppMessage> result;
        bahamut::ipc::IppMessage              frame;
        while (outgoing.TryTakePublished(frame))
        {
            result.push_back(std::move(frame));
        }
        return result;
    }

    template <typename Message>
    static Message Find(const std::vector<bahamut::ipc::IppMessage>& frames, const bahamut::ZoneEndpoint& target)
    {
        for (const auto& frame : frames)
        {
            if (frame.ipp == Ipp(target))
            {
                if (const auto message = bahamut::tests::harness::EnvelopeBody<Message>(frame.payload))
                {
                    return *message;
                }
            }
        }
        FAIL("expected serialized World message was not published");
        return {};
    }

    bahamut::world::WorldPacketProcessorResult SessionFrame(
        std::uint32_t                                   credential = kCharacter,
        std::optional<bahamut::world::WorldPeerChannel> identity   = std::nullopt,
        bahamut::protocol::ConnectionType               type       = bahamut::protocol::ConnectionType::Zone)
    {
        const std::vector<bahamut::protocol::SubPacket> packets{ BarrierSessionFrame(credential) };
        const auto                                      base = bahamut::protocol::MakeBasePacket(type, true, packets, 11);
        REQUIRE(base);
        const auto bytes = bahamut::protocol::SerializeBasePacket(*base);
        REQUIRE(bytes);
        auto result = bahamut::world::ProcessWorldClientBasePacket(*bytes, registry, routes, 23001, identity, peer.address);
        if (result.establishedIdentity)
        {
            channels.insert_or_assign(bahamut::net::FormatTcpPeer(peer), *result.establishedIdentity);
        }
        return result;
    }

    std::optional<std::vector<std::uint8_t>> Resume(const bahamut::world::WorldPeerChannel& identity)
    {
        bool close  = false;
        auto result = bahamut::world::BuildWaitingWorldAdmissionResponse(peer, identity, registry, routes, pending, server, context, close);
        REQUIRE_FALSE(close);
        return result;
    }

    bahamut::ipc::MapAdmissionState Member(BarrierMap& map, const bahamut::ZoneEndpoint& endpoint, const bahamut::ipc::MapAdmissionQuery& query)
    {
        map.channelFixture.UseWorldRegistry(registry);
        map.Pump(query);
        const auto challenge = map.Take<bahamut::ipc::MapAdmissionChallenge>();
        Pump(endpoint, challenge);
        const auto confirm = Find<bahamut::ipc::MapAdmissionConfirm>(Drain(), endpoint);
        map.Pump(confirm);
        const auto state = map.Take<bahamut::ipc::MapAdmissionState>();
        Pump(endpoint, state);
        return state;
    }

    bahamut::ipc::SessionBegin Login(BarrierMap& a, BarrierMap& b, bool bindLocalRegistration = true)
    {
        const auto sessionFrame = SessionFrame();
        REQUIRE(sessionFrame.Succeeded());
        REQUIRE(sessionFrame.establishedIdentity);
        REQUIRE(sessionFrame.clientSends.empty());
        REQUIRE(server.DispatchScopedBackendSends(context, sessionFrame.backendSends) == 0);
        const auto frames = Drain();
        const auto qa     = Find<bahamut::ipc::MapAdmissionQuery>(frames, kMapA);
        const auto qb     = Find<bahamut::ipc::MapAdmissionQuery>(frames, kMapB);
        REQUIRE(Member(a, kMapA, qa).ready);
        static_cast<void>(Drain());
        REQUIRE(Member(b, kMapB, qb).ready);
        static_cast<void>(Drain());
        REQUIRE(Resume(*sessionFrame.establishedIdentity));
        const auto begin = Find<bahamut::ipc::SessionBegin>(Drain(), kMapA);
        a.Pump(begin);
        const auto confirm = a.Take<bahamut::ipc::SessionBeginConfirm>();
        REQUIRE(confirm.errorCode == 0);
        if (bindLocalRegistration)
        {
            Pump(kMapA, confirm);
            static_cast<void>(Drain());
        }
        return begin;
    }
};

TEST_CASE("Admission barrier requires every configured endpoint to reach ready", "[map][ipc][admission][map-admission-barrier]")
{
    BarrierMap   a(23001), b(184);
    BarrierWorld world;
    a.channelFixture.UseWorldRegistry(world.registry);
    b.channelFixture.UseWorldRegistry(world.registry);
    const auto sessionFrame = world.SessionFrame();
    REQUIRE(sessionFrame.Succeeded());
    REQUIRE(sessionFrame.establishedIdentity);
    REQUIRE(sessionFrame.clientSends.empty());
    REQUIRE_FALSE(world.registry.GetZoneSession(kCharacter));
    REQUIRE(world.server.DispatchScopedBackendSends(world.context, sessionFrame.backendSends) == 0);
    const auto queries = world.Drain();
    REQUIRE(queries.size() == 2);
    const auto qa = BarrierWorld::Find<bahamut::ipc::MapAdmissionQuery>(queries, kMapA);
    const auto qb = BarrierWorld::Find<bahamut::ipc::MapAdmissionQuery>(queries, kMapB);
    REQUIRE(qa.barrier == qb.barrier);
    REQUIRE(world.Member(a, kMapA, qa).ready);
    static_cast<void>(world.Drain());
    REQUIRE_FALSE(world.Resume(*sessionFrame.establishedIdentity));
    REQUIRE(world.pending.empty());
    REQUIRE_FALSE(world.registry.GetZoneSession(kCharacter));

    SECTION("never heard endpoint remains required after liveness timeout")
    {
        const std::vector<bahamut::ipc::Ipp> endpoints{ BarrierWorld::Ipp(kMapA), BarrierWorld::Ipp(kMapB) };
        static_cast<void>(world.server.TickPeerLiveness(1000000, endpoints));
        REQUIRE_FALSE(world.Resume(*sessionFrame.establishedIdentity));
    }
    SECTION("dead endpoint remains required after liveness timeout")
    {
        world.Pump(kMapB, bahamut::ipc::Heartbeat{});
        const std::vector<bahamut::ipc::Ipp> endpoints{ BarrierWorld::Ipp(kMapA), BarrierWorld::Ipp(kMapB) };
        const auto                           dead = world.server.TickPeerLiveness(1000000, endpoints);
        REQUIRE(std::find(dead.begin(), dead.end(), BarrierWorld::Ipp(kMapB)) != dead.end());
        REQUIRE_FALSE(world.Resume(*sessionFrame.establishedIdentity));
    }
    static_cast<void>(world.Drain());
    b.Pump(qb);
    const auto challenge = b.Take<bahamut::ipc::MapAdmissionChallenge>();
    world.Pump(kMapB, challenge);
    const auto confirm = BarrierWorld::Find<bahamut::ipc::MapAdmissionConfirm>(world.Drain(), kMapB);
    b.Pump(confirm);
    const auto ready = b.Take<bahamut::ipc::MapAdmissionState>();
    REQUIRE(ready.ready);
    auto wrong = ready;
    wrong.incarnation.word0 ^= 1;
    world.Pump(kMapB, wrong);
    wrong = ready;
    wrong.barrier.word0 ^= 1;
    world.Pump(kMapB, wrong);
    world.Pump({ "127.0.0.9", 1989 }, ready);
    REQUIRE_FALSE(world.Resume(*sessionFrame.establishedIdentity));
    REQUIRE_FALSE(world.registry.GetZoneSession(kCharacter));
    static_cast<void>(world.Drain());
    world.Pump(kMapB, ready);
    static_cast<void>(world.Drain());
    REQUIRE(world.Resume(*sessionFrame.establishedIdentity));
    const auto begin = BarrierWorld::Find<bahamut::ipc::SessionBegin>(world.Drain(), kMapA);
    REQUIRE(begin.admissionStatus.Valid());
    REQUIRE(world.pending.size() == 1);
}

TEST_CASE("Admission barrier holds admission for an unrepresentable endpoint", "[map][ipc][admission][map-admission-barrier]")
{
    BarrierMap   a(23001), b(184);
    BarrierWorld world(bahamut::ZoneEndpoint{ "unrepresentable.invalid", 1989 });
    a.channelFixture.UseWorldRegistry(world.registry);
    b.channelFixture.UseWorldRegistry(world.registry);
    const auto sessionFrame = world.SessionFrame();
    REQUIRE(sessionFrame.establishedIdentity);
    REQUIRE(world.server.DispatchScopedBackendSends(world.context, sessionFrame.backendSends) == 0);
    const auto queries = world.Drain();
    REQUIRE(queries.size() == 2);
    REQUIRE(world.Member(a, kMapA, BarrierWorld::Find<bahamut::ipc::MapAdmissionQuery>(queries, kMapA)).ready);
    static_cast<void>(world.Drain());
    REQUIRE(world.Member(b, kMapB, BarrierWorld::Find<bahamut::ipc::MapAdmissionQuery>(queries, kMapB)).ready);
    static_cast<void>(world.Drain());
    REQUIRE_FALSE(world.Resume(*sessionFrame.establishedIdentity));
    REQUIRE_FALSE(world.registry.GetZoneSession(kCharacter));
    REQUIRE(world.pending.empty());
}

TEST_CASE("Admission barrier replays lost controls without rearming the login", "[map][ipc][admission][map-admission-barrier]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(BarrierCharacter());
    BarrierMap                                                a(23001), b(184);
    BarrierWorld                                              world;
    a.channelFixture.UseWorldRegistry(world.registry);
    b.channelFixture.UseWorldRegistry(world.registry);
    const auto sessionFrame = world.SessionFrame();
    REQUIRE(sessionFrame.establishedIdentity);
    // Drop the initial queries and retry from the retained World owner.
    const auto retry = world.registry.RetryAdmissionBarriers(std::chrono::steady_clock::now() + std::chrono::seconds(2));
    REQUIRE(world.server.DispatchScopedBackendSends(world.context, retry) == 0);
    const auto queries = world.Drain();
    const auto qa      = BarrierWorld::Find<bahamut::ipc::MapAdmissionQuery>(queries, kMapA);
    const auto qb      = BarrierWorld::Find<bahamut::ipc::MapAdmissionQuery>(queries, kMapB);
    a.Pump(qa);
    const auto lostChallenge = a.Take<bahamut::ipc::MapAdmissionChallenge>();
    a.Pump(qa);
    const auto challenge = a.Take<bahamut::ipc::MapAdmissionChallenge>();
    REQUIRE(bahamut::ipc::ToBytes(challenge) == bahamut::ipc::ToBytes(lostChallenge));
    world.Pump(kMapA, challenge);
    const auto confirm = BarrierWorld::Find<bahamut::ipc::MapAdmissionConfirm>(world.Drain(), kMapA);
    // Drop the first confirm; duplicate Challenge cannot bypass the retry deadline.
    world.Pump(kMapA, challenge);
    REQUIRE(world.Drain().empty());
    world.Tick(std::chrono::steady_clock::now() + std::chrono::seconds(5));
    const auto retriedConfirm = BarrierWorld::Find<bahamut::ipc::MapAdmissionConfirm>(world.Drain(), kMapA);
    REQUIRE(bahamut::ipc::ToBytes(confirm) == bahamut::ipc::ToBytes(retriedConfirm));
    a.Pump(confirm);
    const auto lostReady = a.Take<bahamut::ipc::MapAdmissionState>();
    a.Pump(confirm);
    const auto ready = a.Take<bahamut::ipc::MapAdmissionState>();
    REQUIRE(ready.ready);
    REQUIRE(bahamut::ipc::ToBytes(ready) == bahamut::ipc::ToBytes(lostReady));
    world.Pump(kMapA, ready);
    static_cast<void>(world.Drain());
    REQUIRE(world.Member(b, kMapB, qb).ready);
    static_cast<void>(world.Drain());
    REQUIRE(world.Resume(*sessionFrame.establishedIdentity));
    const auto begin = BarrierWorld::Find<bahamut::ipc::SessionBegin>(world.Drain(), kMapA);
    a.Pump(begin);
    REQUIRE(a.Take<bahamut::ipc::SessionBeginConfirm>().errorCode == 0);
    bahamut::ipc::SessionEnd end;
    end.sessionId                   = kCharacter;
    end.worldRegistrationGeneration = begin.worldRegistrationGeneration;
    end.admissionStatus             = CurrentAdmissionStatus(a.runtime);
    a.Pump(end);
    REQUIRE(a.Take<bahamut::ipc::SessionEndConfirm>().errorCode == 0);
    a.Pump(confirm);
    REQUIRE(a.Take<bahamut::ipc::MapAdmissionState>().grant == ready.grant);
    const auto calls = dbInterface.db.calls().size();
    a.Pump(begin);
    REQUIRE(a.Take<bahamut::ipc::SessionBeginConfirm>().errorCode != 0);
    REQUIRE_FALSE(a.runtime.Sessions().Contains(kCharacter));
    REQUIRE(dbInterface.db.calls().size() == calls);
}

TEST_CASE("Admission barrier revokes a reentrant load before the outer publication", "[map][ipc][admission][map-admission-barrier]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(BarrierCharacter());
    BarrierMap                                                a(23001), b(184);
    BarrierWorld                                              world;
    a.channelFixture.UseWorldRegistry(world.registry);
    b.channelFixture.UseWorldRegistry(world.registry);
    const auto sessionFrame = world.SessionFrame();
    REQUIRE(sessionFrame.establishedIdentity);
    REQUIRE(world.server.DispatchScopedBackendSends(world.context, sessionFrame.backendSends) == 0);
    const auto queries = world.Drain();
    REQUIRE(world.Member(a, kMapA, BarrierWorld::Find<bahamut::ipc::MapAdmissionQuery>(queries, kMapA)).ready);
    static_cast<void>(world.Drain());
    REQUIRE(world.Member(b, kMapB, BarrierWorld::Find<bahamut::ipc::MapAdmissionQuery>(queries, kMapB)).ready);
    static_cast<void>(world.Drain());
    REQUIRE(world.Resume(*sessionFrame.establishedIdentity));
    const auto                            begin = BarrierWorld::Find<bahamut::ipc::SessionBegin>(world.Drain(), kMapA);
    const bahamut::ipc::MapAdmissionQuery replacement{ kCharacter, { 0x58, 0x59 } };
    a.Pump(replacement);
    const auto                              challenge = a.Take<bahamut::ipc::MapAdmissionChallenge>();
    const bahamut::ipc::MapAdmissionConfirm admissionConfirm{ kCharacter, replacement.barrier, challenge.incarnation, challenge.challenge, kTestWorld };
    bool                                    reentered = false;
    dbInterface.db.onNextRealQuery(std::string(bahamut::map::kGetCharacterCoreSql), [&]
                                   {
                                       reentered       = true;
                                       const auto held = a.runtime.ConfirmAdmission(admissionConfirm);
                                       REQUIRE(held);
                                       REQUIRE(held->accepted);
                                       REQUIRE_FALSE(held->ready);
                                       REQUIRE_FALSE(a.runtime.AuthorizeAdmissionTraffic(kCharacter, begin.admissionStatus));
                                   });
    a.Pump(begin);
    REQUIRE(reentered);
    for (const auto& frame : a.Drain())
    {
        if (const auto confirm = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::SessionBeginConfirm>(frame))
        {
            REQUIRE(confirm->errorCode != 0);
        }
        else
        {
            const auto client = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::ClientBoundPackets>(frame);
            REQUIRE(client);
            REQUIRE(client->stream.empty());
        }
    }
    a.Pump(admissionConfirm);
    const auto ready = a.Take<bahamut::ipc::MapAdmissionState>();
    REQUIRE(ready.accepted);
    REQUIRE(ready.ready);
    REQUIRE_FALSE(a.runtime.Sessions().Contains(kCharacter));
}

TEST_CASE("Admission barrier closes a fresh world as sent only after all endpoints accept", "[map][ipc][admission][map-admission-barrier]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(BarrierCharacter());
    BarrierMap                                                a(23001), b(184);
    BarrierWorld                                              oldWorld;
    const auto                                                oldBegin  = oldWorld.Login(a, b);
    const auto                                                published = a.Produce(184);
    REQUIRE(published.requestId.Valid());
    REQUIRE(a.runtime.Movement().HasQueuedZoneRequest(kCharacter, published.sessionGeneration));
    // The old World never received this publication, so its successor has no Pending memory.
    BarrierWorld world;
    a.channelFixture.UseWorldRegistry(world.registry);
    b.channelFixture.UseWorldRegistry(world.registry);
    const auto sessionFrame = world.SessionFrame();
    REQUIRE(sessionFrame.establishedIdentity);
    REQUIRE(world.server.DispatchScopedBackendSends(world.context, sessionFrame.backendSends) == 0);
    const auto queries = world.Drain();
    const auto qa      = BarrierWorld::Find<bahamut::ipc::MapAdmissionQuery>(queries, kMapA);
    const auto qb      = BarrierWorld::Find<bahamut::ipc::MapAdmissionQuery>(queries, kMapB);
    a.Pump(qa);
    const auto challenge = a.Take<bahamut::ipc::MapAdmissionChallenge>();
    world.Pump(kMapA, challenge);
    const auto confirm = BarrierWorld::Find<bahamut::ipc::MapAdmissionConfirm>(world.Drain(), kMapA);
    a.Pump(confirm);
    const auto held = a.Take<bahamut::ipc::MapAdmissionState>();
    REQUIRE(held.accepted);
    REQUIRE_FALSE(held.ready);
    REQUIRE(held.publishedRequests.size() == 1);
    REQUIRE(bahamut::ipc::ToBytes(held.publishedRequests.front()) == bahamut::ipc::ToBytes(published));
    world.Pump(kMapA, held);
    for (const auto& frame : world.Drain())
    {
        REQUIRE_FALSE(bahamut::tests::harness::EnvelopeBody<bahamut::ipc::MapAdmissionClosePublished>(frame.payload));
    }
    REQUIRE(a.runtime.Movement().HasQueuedZoneRequest(kCharacter, 0));
    REQUIRE_FALSE(world.Resume(*sessionFrame.establishedIdentity));
    static_cast<void>(world.Drain());
    REQUIRE(world.Member(b, kMapB, qb).ready);
    const auto firstEcho = BarrierWorld::Find<bahamut::ipc::MapAdmissionClosePublished>(world.Drain(), kMapA);
    REQUIRE(firstEcho.requests.size() == 1);
    REQUIRE(bahamut::ipc::ToBytes(firstEcho.requests.front()) == bahamut::ipc::ToBytes(published));
    REQUIRE(a.runtime.Movement().HasQueuedZoneRequest(kCharacter, 0));
    // Lose the first echo. A retry must carry the exact original transport identity.
    const auto retry = world.registry.RetryAdmissionBarriers(std::chrono::steady_clock::now() + std::chrono::seconds(2));
    REQUIRE(world.server.DispatchScopedBackendSends(world.context, retry) == 0);
    const auto echo = BarrierWorld::Find<bahamut::ipc::MapAdmissionClosePublished>(world.Drain(), kMapA);
    REQUIRE(bahamut::ipc::ToBytes(echo) == bahamut::ipc::ToBytes(firstEcho));
    auto wrong = echo;
    wrong.barrier.word0 ^= 1;
    a.Pump(wrong);
    REQUIRE(a.runtime.Movement().HasQueuedZoneRequest(kCharacter, 0));
    a.Pump(echo);
    REQUIRE_FALSE(a.runtime.Movement().HasQueuedZoneRequest(kCharacter, 0));
    static_cast<void>(a.Drain());
    a.Pump(confirm);
    const auto ready = a.Take<bahamut::ipc::MapAdmissionState>();
    REQUIRE(ready.ready);
    world.Pump(kMapA, ready);
    static_cast<void>(world.Drain());
    REQUIRE(world.Resume(*sessionFrame.establishedIdentity));
    const auto freshBegin = BarrierWorld::Find<bahamut::ipc::SessionBegin>(world.Drain(), kMapA);
    REQUIRE(freshBegin.worldRegistrationGeneration == oldBegin.worldRegistrationGeneration);
    REQUIRE(freshBegin.admissionStatus != oldBegin.admissionStatus);
    a.Pump(freshBegin);
    REQUIRE(a.Take<bahamut::ipc::SessionBeginConfirm>().errorCode == 0);
    const auto freshGeneration = a.runtime.Sessions().GetSession(kCharacter)->registrationGeneration;
    const auto calls           = dbInterface.db.calls().size();
    // The grant is revoked, so the refusals are not published either.
    a.Pump(oldBegin);
    REQUIRE_FALSE(a.TryTake<bahamut::ipc::SessionBeginConfirm>());
    auto oldGeneric      = oldBegin;
    oldGeneric.isLogin   = false;
    oldGeneric.requestId = { 0x91, 0x92 };
    a.Pump(oldGeneric);
    REQUIRE_FALSE(a.TryTake<bahamut::ipc::SessionBeginConfirm>());
    bahamut::ipc::SessionEnd oldEnd;
    oldEnd.sessionId                   = kCharacter;
    oldEnd.worldRegistrationGeneration = oldBegin.worldRegistrationGeneration;
    oldEnd.admissionStatus             = oldBegin.admissionStatus;
    a.Pump(oldEnd);
    a.Pump(echo);
    a.RequireOneEmptyEnvelope();
    REQUIRE(dbInterface.db.calls().size() == calls);
    REQUIRE(a.runtime.Sessions().GetSession(kCharacter)->registrationGeneration == freshGeneration);
    REQUIRE_FALSE(a.runtime.Movement().HasQueuedZoneRequest(kCharacter, 0));

    BarrierMap restartedA(23001);
    restartedA.Pump(oldBegin);
    REQUIRE_FALSE(restartedA.TryTake<bahamut::ipc::SessionBeginConfirm>());
    restartedA.Pump(oldGeneric);
    REQUIRE_FALSE(restartedA.TryTake<bahamut::ipc::SessionBeginConfirm>());
    REQUIRE_FALSE(restartedA.runtime.Sessions().Contains(kCharacter));
    REQUIRE(dbInterface.db.calls().size() == calls);
}

TEST_CASE("Granted maps allow a same-registration zone round trip", "[map][ipc][admission][map-admission-barrier]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(BarrierCharacter());
    BarrierMap                                                a(23001), b(184);
    BarrierWorld                                              world;
    a.channelFixture.UseWorldRegistry(world.registry);
    b.channelFixture.UseWorldRegistry(world.registry);
    const auto login    = world.Login(a, b);
    const auto transfer = [&](BarrierMap& source, const bahamut::ZoneEndpoint& sourceEndpoint, BarrierMap& destination, const bahamut::ZoneEndpoint& destinationEndpoint, std::uint32_t destinationZone)
    {
        const auto request = source.Produce(destinationZone);
        world.Pump(sourceEndpoint, request);
        const auto end = BarrierWorld::Find<bahamut::ipc::SessionEnd>(world.Drain(), sourceEndpoint);
        REQUIRE(end.requestId == request.requestId);
        source.Pump(end);
        const auto ended = source.Take<bahamut::ipc::SessionEndConfirm>();
        REQUIRE(ended.errorCode == 0);
        world.Pump(sourceEndpoint, ended);
        const auto begin = BarrierWorld::Find<bahamut::ipc::SessionBegin>(world.Drain(), destinationEndpoint);
        REQUIRE(begin.worldRegistrationGeneration == login.worldRegistrationGeneration);
        REQUIRE(begin.admissionStatus.Valid());
        destination.Pump(begin);
        const auto began = destination.Take<bahamut::ipc::SessionBeginConfirm>();
        REQUIRE(began.errorCode == 0);
        world.Pump(destinationEndpoint, began);
        const auto terminals = world.Drain();
        for (const auto& endpoint : { sourceEndpoint, destinationEndpoint })
        {
            const auto terminal = BarrierWorld::Find<bahamut::ipc::WorldError>(terminals, endpoint);
            REQUIRE(terminal.requestId == request.requestId);
            REQUIRE(terminal.errorCode == bahamut::ipc::kWorldZoneChangeSucceeded);
            (endpoint == sourceEndpoint ? source : destination).Pump(terminal);
        }
        static_cast<void>(source.Drain());
        static_cast<void>(destination.Drain());
        REQUIRE_FALSE(source.runtime.Movement().HasQueuedZoneRequest(kCharacter, 0));
        REQUIRE_FALSE(destination.runtime.Movement().HasQueuedZoneRequest(kCharacter, 0));
        return begin;
    };
    const auto first = transfer(a, kMapA, b, kMapB, 184);
    const auto back  = transfer(b, kMapB, a, kMapA, 23001);
    REQUIRE(first.requestId != back.requestId);
    REQUIRE(a.runtime.Sessions().Contains(kCharacter));
    REQUIRE_FALSE(b.runtime.Sessions().Contains(kCharacter));
    const auto calls = dbInterface.db.calls().size();
    b.Pump(first);
    REQUIRE(b.Take<bahamut::ipc::SessionBeginConfirm>().errorCode != 0);
    a.Pump(login);
    REQUIRE(a.Take<bahamut::ipc::SessionBeginConfirm>().errorCode != 0);
    REQUIRE(dbInterface.db.calls().size() == calls);
    REQUIRE(a.runtime.Sessions().Contains(kCharacter));
}

TEST_CASE("Admission replacement waits for an unused map and rejects the old lifecycle", "[map][ipc][admission][map-admission-barrier]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(BarrierCharacter());
    BarrierMap                                                a(23001), b(184);
    BarrierWorld                                              world;
    a.channelFixture.UseWorldRegistry(world.registry);
    b.channelFixture.UseWorldRegistry(world.registry);
    const auto oldBegin    = world.Login(a, b);
    const auto replacement = world.SessionFrame();
    REQUIRE(replacement.Succeeded());
    REQUIRE(replacement.establishedIdentity);
    REQUIRE(replacement.clientSends.empty());
    REQUIRE_FALSE(world.registry.GetZoneSession(kCharacter));
    REQUIRE(world.registry.GetRetiringMapOwner(kCharacter));
    REQUIRE(world.server.DispatchScopedBackendSends(world.context, replacement.backendSends) == 1);
    const auto frames = world.Drain();
    const auto qa     = BarrierWorld::Find<bahamut::ipc::MapAdmissionQuery>(frames, kMapA);
    const auto qb     = BarrierWorld::Find<bahamut::ipc::MapAdmissionQuery>(frames, kMapB);
    // Lose the normal End; its independent barrier must still close the writer.
    REQUIRE(world.Member(a, kMapA, qa).ready);
    static_cast<void>(world.Drain());
    REQUIRE_FALSE(a.runtime.Sessions().Contains(kCharacter));
    REQUIRE_FALSE(world.Resume(*replacement.establishedIdentity));
    REQUIRE_FALSE(world.registry.GetZoneSession(kCharacter));
    static_cast<void>(world.Drain());
    REQUIRE(world.Member(b, kMapB, qb).ready);
    static_cast<void>(world.Drain());
    REQUIRE(world.Resume(*replacement.establishedIdentity));
    const auto begin = BarrierWorld::Find<bahamut::ipc::SessionBegin>(world.Drain(), kMapA);
    REQUIRE(begin.worldRegistrationGeneration != oldBegin.worldRegistrationGeneration);
    a.Pump(begin);
    const auto confirmed = a.Take<bahamut::ipc::SessionBeginConfirm>();
    REQUIRE(confirmed.errorCode == 0);
    world.Pump(kMapA, confirmed);
    static_cast<void>(world.Drain());
    const auto currentGeneration = a.runtime.Sessions().GetSession(kCharacter)->registrationGeneration;
    const auto calls             = dbInterface.db.calls().size();
    world.Pump(kMapA, bahamut::ipc::SessionBeginConfirm{ kCharacter, 0, {}, {}, oldBegin.admissionStatus });
    world.Pump(kMapA, bahamut::ipc::SessionEndConfirm{ kCharacter, 0, 0, oldBegin.worldRegistrationGeneration, {}, {}, oldBegin.admissionStatus });
    bahamut::ipc::WorldRequestZoneChange staleRequest;
    staleRequest.sessionId                     = kCharacter;
    staleRequest.destination.destinationZoneId = 184;
    staleRequest.requestId                     = { 0x71, 0x72 };
    staleRequest.worldRegistrationGeneration   = oldBegin.worldRegistrationGeneration;
    staleRequest.admissionStatus               = oldBegin.admissionStatus;
    world.Pump(kMapA, staleRequest);
    REQUIRE(world.Drain().empty());
    REQUIRE(world.registry.GetZoneSession(kCharacter)->registrationGeneration == begin.worldRegistrationGeneration);
    REQUIRE_FALSE(world.registry.GetZoneSession(kCharacter)->pendingRoute);
    a.Pump(oldBegin);
    REQUIRE_FALSE(a.TryTake<bahamut::ipc::SessionBeginConfirm>());
    REQUIRE(dbInterface.db.calls().size() == calls);
    REQUIRE(a.runtime.Sessions().GetSession(kCharacter)->registrationGeneration == currentGeneration);
}

TEST_CASE("Admission credential wait defers the profile and preserves chat", "[map][ipc][admission][map-admission-barrier]")
{
    using bahamut::db::testing::Row;
    bahamut::db::testing::ScopedFakeDatabase fake;
    BarrierMap                               a(23001), b(184);
    BarrierWorld                             world(std::nullopt, { true, true, 1 });
    a.channelFixture.UseWorldRegistry(world.registry);
    b.channelFixture.UseWorldRegistry(world.registry);
    constexpr std::uint32_t credential = 0x4567;
    fake.db.enqueueSelect({ "character_id" }, { Row{ static_cast<std::int64_t>(kCharacter) } });
    fake.db.enqueueUpdate(1);
    const auto sessionFrame = world.SessionFrame(credential);
    REQUIRE(sessionFrame.Succeeded());
    REQUIRE(sessionFrame.establishedIdentity);
    REQUIRE(sessionFrame.clientSends.empty());
    REQUIRE(fake.db.calls.size() == 2);
    REQUIRE(fake.db.calls[0].query == bahamut::world::kFindWorldSessionKeySql);
    REQUIRE(fake.db.calls[1].query == bahamut::world::kConsumeWorldSessionKeySql);
    REQUIRE(world.SessionFrame(credential, sessionFrame.establishedIdentity).Succeeded());
    REQUIRE(fake.db.calls.size() == 2);
    fake.db.enqueueSelect({ "character_id" }, { Row{ static_cast<std::int64_t>(kCharacter) } });
    fake.db.enqueueUpdate(1);
    const auto chat = world.SessionFrame(credential, std::nullopt, bahamut::protocol::ConnectionType::Chat);
    REQUIRE(chat.Succeeded());
    REQUIRE(world.registry.Contains(bahamut::world::WorldClientChannel::Chat, kCharacter));
    REQUIRE(fake.db.calls.size() == 4);
    REQUIRE(world.server.DispatchScopedBackendSends(world.context, sessionFrame.backendSends) == 0);
    const auto queries = world.Drain();
    REQUIRE(world.Member(a, kMapA, BarrierWorld::Find<bahamut::ipc::MapAdmissionQuery>(queries, kMapA)).ready);
    static_cast<void>(world.Drain());
    REQUIRE_FALSE(world.Resume(*sessionFrame.establishedIdentity));
    REQUIRE(fake.db.calls.size() == 4);
    REQUIRE_FALSE(world.registry.GetZoneSession(kCharacter));
    static_cast<void>(world.Drain());
    REQUIRE(world.Member(b, kMapB, BarrierWorld::Find<bahamut::ipc::MapAdmissionQuery>(queries, kMapB)).ready);
    static_cast<void>(world.Drain());
    fake.db.enqueueSelect({ "current_zone_id", "destination_zone_id", "name", "current_active_linkshell" },
                          { Row{ std::int64_t(23001), std::int64_t(0), std::string("Barrier"), std::string() } });
    fake.db.enqueueSelect({ "zone_id" });
    REQUIRE(world.Resume(*sessionFrame.establishedIdentity));
    REQUIRE(fake.db.calls.size() == 6);
    REQUIRE(fake.db.calls[4].query == bahamut::world::kLoadCharacterZoneSql);
    REQUIRE(fake.db.calls[5].query == bahamut::world::kLoadCharacterJailSql);
    REQUIRE(world.registry.Contains(bahamut::world::WorldClientChannel::Chat, kCharacter));
    REQUIRE(world.registry.GetZoneSession(kCharacter));
    fake.db.enqueueSelect({ "character_id" });
    REQUIRE_FALSE(world.SessionFrame(credential).Succeeded());
    REQUIRE(fake.db.calls.size() == 7);
    REQUIRE(fake.db.calls[6].query == bahamut::world::kFindWorldSessionKeySql);
}

TEST_CASE("Admission generic drain retains a failed save and completed progress", "[map][ipc][admission][map-admission-barrier]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(BarrierCharacter());
    BarrierMap                                                a(23001), b(184);
    BarrierWorld                                              world;
    a.channelFixture.UseWorldRegistry(world.registry);
    b.channelFixture.UseWorldRegistry(world.registry);
    static_cast<void>(world.Login(a, b));
    auto* session = a.runtime.Sessions().GetSession(kCharacter);
    REQUIRE(session);
    session->character->playTime       = 37;
    const auto lastUpdate              = bahamut::map::CurrentSecondsUtc() - 123;
    session->playTimeLastUpdateSeconds = lastUpdate;
    const auto expectedMinimumPlayTime = session->character->playTime +
                                         bahamut::map::CurrentSecondsUtc() - *session->playTimeLastUpdateSeconds;
    const auto originalPosition        = session->character->position;
    const auto oldAdmissionStatus      = CurrentAdmissionStatus(a.runtime);
    bool       failPlayTime            = false;
    SECTION("failed first stage keeps one absolute playtime value")
    {
        failPlayTime = true;
    }
    SECTION("failed rest preserves already completed playtime and position stages")
    {
    }
    const auto firstCall = dbInterface.db.calls().size();
    dbInterface.db.onFailureOnce(std::string(failPlayTime ? bahamut::map::kSavePlayerPlayTimeSql : bahamut::map::kSaveRestedExperienceSql), 2013);
    const bahamut::ipc::MapAdmissionQuery query{ kCharacter, { 0x83, 0x84 } };
    a.Pump(query);
    const auto                              challenge = a.Take<bahamut::ipc::MapAdmissionChallenge>();
    const bahamut::ipc::MapAdmissionConfirm confirm{ kCharacter, query.barrier, challenge.incarnation, challenge.challenge, kTestWorld };
    a.Pump(confirm);
    const auto held = a.Take<bahamut::ipc::MapAdmissionState>();
    REQUIRE(held.accepted);
    REQUIRE_FALSE(held.ready);
    REQUIRE_FALSE(held.grant.Valid());
    REQUIRE_FALSE(a.runtime.Sessions().Contains(kCharacter));
    REQUIRE_FALSE(a.runtime.AuthorizeAdmissionTraffic(kCharacter, oldAdmissionStatus));
    const auto playTimeCalls = dbInterface.db.callsMatching(bahamut::map::kSavePlayerPlayTimeSql);
    REQUIRE(playTimeCalls.size() == 1);
    const auto frozenPlayTime = bahamut::tests::harness::CharacterInterfaceDatabase::ParamAt<std::uint32_t>(playTimeCalls.front(), 0);
    REQUIRE(frozenPlayTime >= expectedMinimumPlayTime);
    REQUIRE(frozenPlayTime <= 37 + bahamut::map::CurrentSecondsUtc() - lastUpdate);
    const auto countSinceStart = [&](std::string_view queryPrefix)
    {
        return std::count_if(dbInterface.db.calls().begin() + firstCall, dbInterface.db.calls().end(), [&](const auto& call)
                             {
                                 return call.query.starts_with(queryPrefix);
                             });
    };
    REQUIRE(countSinceStart(bahamut::map::kSavePlayerPositionSql) == (failPlayTime ? 0 : 1));
    REQUIRE(countSinceStart(bahamut::map::kSaveRestedExperienceSql) == (failPlayTime ? 0 : 1));
    REQUIRE(countSinceStart(bahamut::map::kDeletePlayerStatusEffectsSql) == 0);
    // Cross a real clock tick so recomputing the retained absolute total is observable.
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    a.Pump(confirm);
    const auto ready = a.Take<bahamut::ipc::MapAdmissionState>();
    REQUIRE(ready.accepted);
    REQUIRE(ready.ready);
    REQUIRE(ready.grant.Valid());
    REQUIRE_FALSE(a.runtime.Sessions().Contains(kCharacter));
    const auto allPlayTimeCalls = dbInterface.db.callsMatching(bahamut::map::kSavePlayerPlayTimeSql);
    REQUIRE(allPlayTimeCalls.size() == (failPlayTime ? 2 : 1));
    for (const auto& call : allPlayTimeCalls)
    {
        REQUIRE(bahamut::tests::harness::CharacterInterfaceDatabase::ParamAt<std::uint32_t>(call, 0) == frozenPlayTime);
    }
    REQUIRE(countSinceStart(bahamut::map::kSavePlayerPositionSql) == 1);
    REQUIRE(countSinceStart(bahamut::map::kSaveRestedExperienceSql) == (failPlayTime ? 1 : 2));
    REQUIRE(countSinceStart(bahamut::map::kDeletePlayerStatusEffectsSql) == 1);
    const auto saved = bahamut::map::LoadCharacterCore(kCharacter);
    REQUIRE(saved.Succeeded());
    REQUIRE(saved.character->playTime == frozenPlayTime);
    REQUIRE(saved.character->position.x == originalPosition.x);
    REQUIRE(saved.character->position.y == originalPosition.y);
    REQUIRE(saved.character->position.z == originalPosition.z);
    const auto completedCalls = dbInterface.db.calls().size();
    a.Pump(confirm);
    const auto replay = a.Take<bahamut::ipc::MapAdmissionState>();
    REQUIRE(replay.ready);
    REQUIRE(replay.grant == ready.grant);
    REQUIRE(dbInterface.db.calls().size() == completedCalls);
}

TEST_CASE("Admission unchanged held state and challenge respect the retry deadline", "[map][ipc][admission][map-admission-barrier]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(BarrierCharacter());
    BarrierMap                                                a(23001), b(184);
    BarrierWorld                                              oldWorld;
    static_cast<void>(oldWorld.Login(a, b));
    const auto published = a.Produce(184);
    REQUIRE(a.runtime.Movement().HasQueuedZoneRequest(kCharacter, published.sessionGeneration));
    BarrierWorld world;
    a.channelFixture.UseWorldRegistry(world.registry);
    b.channelFixture.UseWorldRegistry(world.registry);
    const auto sessionFrame = world.SessionFrame();
    REQUIRE(sessionFrame.establishedIdentity);
    REQUIRE(world.server.DispatchScopedBackendSends(world.context, sessionFrame.backendSends) == 0);
    const auto queries = world.Drain();
    const auto qa      = BarrierWorld::Find<bahamut::ipc::MapAdmissionQuery>(queries, kMapA);
    a.Pump(qa);
    const auto challenge = a.Take<bahamut::ipc::MapAdmissionChallenge>();
    world.Pump(kMapA, challenge);
    const auto confirm = BarrierWorld::Find<bahamut::ipc::MapAdmissionConfirm>(world.Drain(), kMapA);
    a.Pump(confirm);
    const auto held = a.Take<bahamut::ipc::MapAdmissionState>();
    REQUIRE(held.accepted);
    REQUIRE_FALSE(held.ready);
    REQUIRE(held.publishedRequests.size() == 1);
    REQUIRE(held.publishedRequests.front().requestId == published.requestId);
    world.Pump(kMapA, held);
    static_cast<void>(world.Drain());

    // A timer retry establishes a known deadline without advancing the wall clock.
    const auto retryAt = std::chrono::time_point_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() + std::chrono::seconds(10));
    world.Tick(retryAt);
    const auto firstRetry = world.Drain();
    REQUIRE(firstRetry.size() == 3);
    REQUIRE(bahamut::ipc::ToBytes(BarrierWorld::Find<bahamut::ipc::MapAdmissionConfirm>(firstRetry, kMapA)) == bahamut::ipc::ToBytes(confirm));
    static_cast<void>(BarrierWorld::Find<bahamut::ipc::MapAdmissionQuery>(firstRetry, kMapA));
    static_cast<void>(BarrierWorld::Find<bahamut::ipc::MapAdmissionQuery>(firstRetry, kMapB));
    for (std::uint32_t replay = 0; replay < 8; ++replay)
    {
        a.Pump(confirm);
        const auto sameHeld = a.Take<bahamut::ipc::MapAdmissionState>();
        REQUIRE(bahamut::ipc::ToBytes(sameHeld) == bahamut::ipc::ToBytes(held));
        world.Pump(kMapA, sameHeld);
        REQUIRE(world.Drain().empty());
        a.Pump(qa);
        const auto sameChallenge = a.Take<bahamut::ipc::MapAdmissionChallenge>();
        REQUIRE(bahamut::ipc::ToBytes(sameChallenge) == bahamut::ipc::ToBytes(challenge));
        world.Pump(kMapA, sameChallenge);
        REQUIRE(world.Drain().empty());
    }
    world.Tick(retryAt + std::chrono::milliseconds(999));
    REQUIRE(world.Drain().empty());
    REQUIRE(world.pending.empty());
    REQUIRE_FALSE(world.registry.GetZoneSession(kCharacter));
    REQUIRE(a.runtime.Movement().HasQueuedZoneRequest(kCharacter, 0));
    world.Tick(retryAt + std::chrono::seconds(1));
    const auto due = world.Drain();
    REQUIRE(due.size() == 3);
    const auto retriedConfirm = BarrierWorld::Find<bahamut::ipc::MapAdmissionConfirm>(due, kMapA);
    REQUIRE(bahamut::ipc::ToBytes(retriedConfirm) == bahamut::ipc::ToBytes(confirm));
    const auto qb = BarrierWorld::Find<bahamut::ipc::MapAdmissionQuery>(due, kMapB);

    SECTION("all accepted permits exact session end and completion after the hold clears")
    {
        REQUIRE(world.Member(b, kMapB, qb).ready);
        const auto echo = BarrierWorld::Find<bahamut::ipc::MapAdmissionClosePublished>(world.Drain(), kMapA);
        REQUIRE(echo.requests.size() == 1);
        REQUIRE(bahamut::ipc::ToBytes(echo.requests.front()) == bahamut::ipc::ToBytes(published));
        a.Pump(echo);
        REQUIRE_FALSE(a.runtime.Movement().HasQueuedZoneRequest(kCharacter, 0));
        REQUIRE(a.Drain().empty());
        a.Pump(retriedConfirm);
        const auto ready = a.Take<bahamut::ipc::MapAdmissionState>();
        REQUIRE(ready.ready);
        world.Pump(kMapA, ready);
        static_cast<void>(world.Drain());
        REQUIRE(world.Resume(*sessionFrame.establishedIdentity));
        REQUIRE(BarrierWorld::Find<bahamut::ipc::SessionBegin>(world.Drain(), kMapA).admissionStatus.Valid());
    }
    SECTION("waiter timeout refuses the claim and ends the barrier retries")
    {
        const auto timeoutAt = retryAt + std::chrono::seconds(40);
        const auto expired   = world.registry.ResumeWaitingAdmission(*sessionFrame.establishedIdentity, world.routes, timeoutAt);
        REQUIRE_FALSE(expired.Succeeded());
        REQUIRE_FALSE(world.registry.IsWaitingForSave(*sessionFrame.establishedIdentity));
        world.Tick(timeoutAt);
        const auto released = world.Drain();
        REQUIRE(released.size() == 1);
        static_cast<void>(BarrierWorld::Find<bahamut::ipc::MapAdmissionRelease>(released, kMapA));
        world.Tick(timeoutAt + std::chrono::seconds(10));
        REQUIRE(world.Drain().empty());
        REQUIRE_FALSE(world.registry.GetZoneSession(kCharacter));
        REQUIRE(world.pending.empty());
        REQUIRE(a.runtime.Movement().HasQueuedZoneRequest(kCharacter, 0));
    }
}

TEST_CASE("A superseded End confirms beside the granted replacement", "[map][ipc][admission][map-admission-barrier]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(BarrierCharacter());
    BarrierMap                                                a(23001), b(184);
    BarrierWorld                                              world;
    a.runtime.EnableCharacterSessionOwnership();
    a.channelFixture.UseWorldRegistry(world.registry);
    b.channelFixture.UseWorldRegistry(world.registry);
    const auto oldBegin    = world.Login(a, b);
    const auto replacement = world.SessionFrame();
    REQUIRE(replacement.Succeeded());
    REQUIRE(replacement.establishedIdentity);
    REQUIRE(world.server.DispatchScopedBackendSends(world.context, replacement.backendSends) == 1);
    const auto frames = world.Drain();
    const auto qa     = BarrierWorld::Find<bahamut::ipc::MapAdmissionQuery>(frames, kMapA);
    const auto qb     = BarrierWorld::Find<bahamut::ipc::MapAdmissionQuery>(frames, kMapB);
    // The old End is lost; the barrier closes its writer and admits the replacement under a new grant.
    REQUIRE(world.Member(a, kMapA, qa).ready);
    static_cast<void>(world.Drain());
    REQUIRE(world.Member(b, kMapB, qb).ready);
    static_cast<void>(world.Drain());
    REQUIRE(world.Resume(*replacement.establishedIdentity));
    const auto begin = BarrierWorld::Find<bahamut::ipc::SessionBegin>(world.Drain(), kMapA);
    REQUIRE(begin.worldRegistrationGeneration != oldBegin.worldRegistrationGeneration);
    REQUIRE(begin.admissionStatus != oldBegin.admissionStatus);
    a.Pump(begin);
    REQUIRE(a.Take<bahamut::ipc::SessionBeginConfirm>().errorCode == 0);
    const auto* live = a.runtime.Sessions().GetSession(kCharacter);
    REQUIRE(live);
    const auto currentGeneration = live->registrationGeneration;

    // The superseded owner's End retry reaches the replacement's Map; its confirm carries the ended grant.
    bahamut::ipc::SessionEnd oldEnd;
    oldEnd.sessionId                   = kCharacter;
    oldEnd.worldRegistrationGeneration = oldBegin.worldRegistrationGeneration;
    oldEnd.admissionStatus             = oldBegin.admissionStatus;
    a.Pump(oldEnd);
    const auto confirmed = a.Take<bahamut::ipc::SessionEndConfirm>();
    CHECK(confirmed.errorCode == 0);
    CHECK(confirmed.worldRegistrationGeneration == oldBegin.worldRegistrationGeneration);
    CHECK(confirmed.admissionStatus == oldBegin.admissionStatus);
    REQUIRE(a.runtime.Sessions().GetSession(kCharacter));
    CHECK(a.runtime.Sessions().GetSession(kCharacter)->registrationGeneration == currentGeneration);
}

TEST_CASE("A periodic End retry keeps the frozen destination admission status", "[map][ipc][admission][map-admission-barrier]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(BarrierCharacter());
    BarrierMap                                                a(23001), b(184);
    BarrierWorld                                              world;
    a.channelFixture.UseWorldRegistry(world.registry);
    b.channelFixture.UseWorldRegistry(world.registry);
    static_cast<void>(world.Login(a, b));
    const auto request = a.Produce(184);
    world.Pump(kMapA, request);
    const auto originalEnd = BarrierWorld::Find<bahamut::ipc::SessionEnd>(world.Drain(), kMapA);
    REQUIRE(originalEnd.admissionStatus.Valid());
    REQUIRE(originalEnd.admissionStatus.mapRegistrationGeneration != 0);
    REQUIRE(originalEnd.destinationAdmissionStatus.Valid());
    REQUIRE(originalEnd.destinationAdmissionStatus != originalEnd.admissionStatus);
    REQUIRE(originalEnd.requestId == request.requestId);
    const auto* pending = world.registry.GetZoneSession(kCharacter);
    REQUIRE(pending);
    REQUIRE(pending->pendingRoute == kMapB);

    bool savedAfterErase = false;
    dbInterface.db.onNextRealQuery(std::string(bahamut::map::kSavePlayerPlayTimeSql), [&]
                                   {
                                       savedAfterErase = true;
                                       REQUIRE_FALSE(a.runtime.Sessions().Contains(kCharacter));
                                   });
    dbInterface.db.onFailureOnce(std::string(bahamut::map::kSaveRestedExperienceSql), 2013);
    a.Pump(originalEnd);
    const auto failed = a.Take<bahamut::ipc::SessionEndConfirm>();
    REQUIRE(savedAfterErase);
    REQUIRE(failed.errorCode != 0);
    REQUIRE_FALSE(a.runtime.Sessions().Contains(kCharacter));
    REQUIRE(a.runtime.Movement().HasQueuedZoneRequest(kCharacter, request.sessionGeneration));
    world.Pump(kMapA, failed);
    REQUIRE(world.Drain().empty());
    REQUIRE(world.registry.GetZoneSession(kCharacter)->pendingRoute == kMapB);

    // Drop any immediate disconnect send; only the periodic retained owner may retry.
    const auto disconnected = world.registry.ApplyClientDisconnect(kCharacter);
    REQUIRE(disconnected.Succeeded());
    REQUIRE_FALSE(world.registry.GetZoneSession(kCharacter));
    REQUIRE(world.registry.GetRetiringMapOwner(kCharacter));
    const auto retryAt = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    const auto sends   = world.registry.RetryRetiringMapOwners(kMapA, retryAt);
    REQUIRE(sends.size() == 1);
    REQUIRE(world.server.DispatchScopedBackendSends(world.context, sends) == 1);
    const auto retriedEnd = BarrierWorld::Find<bahamut::ipc::SessionEnd>(world.Drain(), kMapA);
    REQUIRE(retriedEnd.destinationAdmissionStatus == originalEnd.destinationAdmissionStatus);
    REQUIRE(retriedEnd.admissionStatus == originalEnd.admissionStatus);
    REQUIRE(retriedEnd.requestId == originalEnd.requestId);
    REQUIRE(bahamut::ipc::ToBytes(retriedEnd) == bahamut::ipc::ToBytes(originalEnd));
    a.Pump(retriedEnd);
    const auto confirmed = a.Take<bahamut::ipc::SessionEndConfirm>();
    REQUIRE(confirmed.errorCode == 0);
    REQUIRE(confirmed.admissionStatus == originalEnd.admissionStatus);
    REQUIRE(confirmed.destinationAdmissionStatus == originalEnd.destinationAdmissionStatus);
    REQUIRE(confirmed.requestId == request.requestId);
    REQUIRE(a.runtime.Movement().HasQueuedZoneRequest(kCharacter, 0));
    world.Pump(kMapA, confirmed);
    const auto terminal = BarrierWorld::Find<bahamut::ipc::WorldError>(world.Drain(), kMapA);
    REQUIRE(terminal.requestId == request.requestId);
    REQUIRE(terminal.errorCode == bahamut::ipc::kWorldZoneChangeSucceeded);
    a.Pump(terminal);
    static_cast<void>(a.Drain());
    REQUIRE_FALSE(a.runtime.Movement().HasQueuedZoneRequest(kCharacter, 0));
    REQUIRE_FALSE(a.runtime.Sessions().Contains(kCharacter));
    REQUIRE_FALSE(b.runtime.Sessions().Contains(kCharacter));
    REQUIRE_FALSE(world.registry.GetRetiringMapOwner(kCharacter));
    REQUIRE(world.registry.RetryRetiringMapOwners(kMapA, retryAt + std::chrono::seconds(2)).empty());
}

TEST_CASE("A lost Begin confirm allows an exact unbound disconnect", "[map][ipc][admission][map-admission-barrier]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(BarrierCharacter());
    BarrierMap                                                a(23001), b(184);
    BarrierWorld                                              world;
    a.channelFixture.UseWorldRegistry(world.registry);
    b.channelFixture.UseWorldRegistry(world.registry);
    // The Map's actual confirmation is consumed locally and never delivered to World.
    const auto unconfirmedBegin = world.Login(a, b, false);
    REQUIRE(unconfirmedBegin.admissionStatus.Valid());
    REQUIRE(unconfirmedBegin.admissionStatus.mapRegistrationGeneration == 0);
    const auto installed = CurrentAdmissionStatus(a.runtime);
    REQUIRE(installed.mapRegistrationGeneration != 0);
    REQUIRE(installed.grant == unconfirmedBegin.admissionStatus.grant);
    REQUIRE(world.registry.AdmissionStatusFor(kCharacter, kMapA) == unconfirmedBegin.admissionStatus);
    const auto disconnected = world.registry.ApplyClientDisconnect(kCharacter);
    REQUIRE(disconnected.Succeeded());
    REQUIRE(disconnected.backendSend);
    REQUIRE(world.server.DispatchScopedBackendSends(world.context, std::span<const bahamut::world::BackendSend>(&*disconnected.backendSend, 1)) == 1);
    const auto end = BarrierWorld::Find<bahamut::ipc::SessionEnd>(world.Drain(), kMapA);
    REQUIRE(end.admissionStatus == unconfirmedBegin.admissionStatus);
    REQUIRE(end.admissionStatus.mapRegistrationGeneration == 0);
    REQUIRE(end.requestId == unconfirmedBegin.requestId);
    REQUIRE(end.airshipTransfer == unconfirmedBegin.airshipTransfer);
    REQUIRE(end.worldRegistrationGeneration == unconfirmedBegin.worldRegistrationGeneration);
    REQUIRE(world.registry.GetRetiringMapOwner(kCharacter));
    a.Pump(end);
    const auto confirmed = a.Take<bahamut::ipc::SessionEndConfirm>();
    REQUIRE(confirmed.errorCode == 0);
    REQUIRE(confirmed.admissionStatus == end.admissionStatus);
    REQUIRE(confirmed.requestId == end.requestId);
    REQUIRE_FALSE(a.runtime.Sessions().Contains(kCharacter));
    world.Pump(kMapA, confirmed);
    REQUIRE(world.Drain().empty());
    REQUIRE_FALSE(world.registry.GetRetiringMapOwner(kCharacter));
    REQUIRE_FALSE(world.registry.GetZoneSession(kCharacter));
    REQUIRE(world.registry.RetryRetiringMapOwners(kMapA, std::chrono::steady_clock::now() + std::chrono::seconds(2)).empty());
    REQUIRE_FALSE(a.runtime.Movement().HasQueuedZoneRequest(kCharacter, 0));

    // A genuine post-disconnect admission acquires new grants and binds its local registration.
    const auto replacement = world.Login(a, b);
    const auto current     = CurrentAdmissionStatus(a.runtime);
    REQUIRE(replacement.admissionStatus.grant != end.admissionStatus.grant);
    REQUIRE(current.mapRegistrationGeneration != 0);
    REQUIRE(world.registry.AdmissionStatusFor(kCharacter, kMapA) == current);
    const auto calls = dbInterface.db.calls().size();
    a.Pump(end);
    // The superseded End is refused without touching the live replacement; World still gets the empty reply.
    a.RequireOneEmptyEnvelope();
    world.Pump(kMapA, confirmed);
    REQUIRE(world.Drain().empty());
    REQUIRE(dbInterface.db.calls().size() == calls);
    REQUIRE(CurrentAdmissionStatus(a.runtime) == current);
    REQUIRE(world.registry.AdmissionStatusFor(kCharacter, kMapA) == current);
}

TEST_CASE("Normal login proceeds without a barrier while a map is down", "[map][ipc][admission][map-admission-barrier]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(BarrierCharacter());
    // Only Map A is running. Map B never answers.
    BarrierMap   a(23001);
    BarrierWorld world;
    a.channelFixture.UseWorldRegistry(world.registry);
    world.barrierRequired   = false;
    const auto sessionFrame = world.SessionFrame();
    REQUIRE(sessionFrame.Succeeded());
    REQUIRE(sessionFrame.establishedIdentity);
    REQUIRE_FALSE(world.registry.IsWaitingForSave(*sessionFrame.establishedIdentity));
    REQUIRE(world.registry.GetZoneSession(kCharacter));
    static_cast<void>(world.server.DispatchScopedBackendSends(world.context, sessionFrame.backendSends));
    const auto frames = world.Drain();
    for (const auto& frame : frames)
    {
        REQUIRE_FALSE(bahamut::tests::harness::EnvelopeBody<bahamut::ipc::MapAdmissionQuery>(frame.payload));
    }
    const auto begin = BarrierWorld::Find<bahamut::ipc::SessionBegin>(frames, kMapA);
    REQUIRE_FALSE(begin.admissionStatus.Valid());
    REQUIRE_FALSE(world.registry.AdmissionStatusFor(kCharacter, kMapA).Valid());
    // Retries have no barrier to run.
    world.Tick(std::chrono::steady_clock::now() + std::chrono::seconds(5));
    REQUIRE(world.Drain().empty());

    // The Map side admits the same normal Begin without a grant, with its barrier enabled.
    a.Pump(begin);
    REQUIRE(a.Take<bahamut::ipc::SessionBeginConfirm>().errorCode == 0);
    REQUIRE(a.runtime.Sessions().Contains(kCharacter));
    REQUIRE_FALSE(CurrentAdmissionStatus(a.runtime).Valid());
}

TEST_CASE("An expired incomplete barrier is erased and refused", "[map][ipc][admission][map-admission-barrier]")
{
    BarrierMap   a(23001);
    BarrierWorld world;
    a.channelFixture.UseWorldRegistry(world.registry);
    const auto sessionFrame = world.SessionFrame();
    REQUIRE(sessionFrame.establishedIdentity);
    REQUIRE(world.server.DispatchScopedBackendSends(world.context, sessionFrame.backendSends) == 0);
    const auto queries = world.Drain();
    // Map A reaches Ready; Map B is down, so the barrier cannot complete.
    const auto readyA = world.Member(a, kMapA, BarrierWorld::Find<bahamut::ipc::MapAdmissionQuery>(queries, kMapA));
    REQUIRE(readyA.ready);
    const bahamut::ipc::AdmissionStatus unusedGrant{ readyA.incarnation, readyA.grant, 77 };
    static_cast<void>(world.Drain());
    REQUIRE_FALSE(world.Resume(*sessionFrame.establishedIdentity));
    REQUIRE(world.registry.IsWaitingForSave(*sessionFrame.establishedIdentity));
    static_cast<void>(world.Drain());
    // Before the admission expires, the barrier keeps retrying.
    world.Tick(std::chrono::steady_clock::now() + std::chrono::seconds(5));
    REQUIRE_FALSE(world.Drain().empty());

    const auto expiredAt = std::chrono::steady_clock::now() + std::chrono::minutes(5);
    world.Tick(expiredAt);
    // Only the Map that answered is told to drop its unused grant.
    const auto released = world.Drain();
    REQUIRE(released.size() == 1);
    const auto release = BarrierWorld::Find<bahamut::ipc::MapAdmissionRelease>(released, kMapA);
    REQUIRE(release.barrier == BarrierWorld::Find<bahamut::ipc::MapAdmissionQuery>(queries, kMapA).barrier);
    // The waiting claim failed through the normal refusal path and holds no barrier.
    REQUIRE_FALSE(world.registry.IsWaitingForSave(*sessionFrame.establishedIdentity));
    const auto refused = world.registry.ResumeWaitingAdmission(*sessionFrame.establishedIdentity, world.routes, expiredAt);
    REQUIRE_FALSE(refused.Succeeded());
    REQUIRE_FALSE(world.registry.GetZoneSession(kCharacter));
    REQUIRE(world.pending.empty());
    // No retry follows, no matter how long the Map stays down.
    for (int step = 1; step <= 3; ++step)
    {
        world.Tick(expiredAt + std::chrono::seconds(10 * step));
        REQUIRE(world.Drain().empty());
    }
    // The Map drops the unused grant, so a later Begin cannot use it.
    REQUIRE(a.runtime.AuthorizeAdmissionTraffic(kCharacter, unusedGrant));
    a.Pump(release);
    REQUIRE_FALSE(a.runtime.AuthorizeAdmissionTraffic(kCharacter, unusedGrant));
    a.Pump(bahamut::ipc::SessionBegin{ kCharacter, true, 0, 77, {}, {}, unusedGrant });
    REQUIRE_FALSE(a.TryTake<bahamut::ipc::SessionBeginConfirm>());
    REQUIRE_FALSE(a.runtime.Sessions().Contains(kCharacter));
    // A late answer from the missing Map cannot revive the erased barrier.
    BarrierMap b(184);
    b.Pump(BarrierWorld::Find<bahamut::ipc::MapAdmissionQuery>(queries, kMapB));
    world.Pump(kMapB, b.Take<bahamut::ipc::MapAdmissionChallenge>());
    REQUIRE(world.Drain().empty());
    REQUIRE_FALSE(world.registry.GetZoneSession(kCharacter));
}

TEST_CASE("Admission egress follows the cached writer flag", "[map][ipc][admission][map-admission-barrier]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(BarrierCharacter());
    BarrierMap                                                a(23001), b(184);
    BarrierWorld                                              world;
    a.channelFixture.UseWorldRegistry(world.registry);
    b.channelFixture.UseWorldRegistry(world.registry);
    static_cast<void>(world.Login(a, b));
    REQUIRE(a.runtime.AdmissionWriterOwned());

    SECTION("flag set: a granted lifecycle request leaves the Map")
    {
        REQUIRE(a.Produce(184).admissionStatus.Valid());
    }
    SECTION("flag clear: granted lifecycle messages are withheld without a database call")
    {
        const auto event = bahamut::tests::harness::BuildEventStartPacket(
            kCharacter, kCharacter, bahamut::map::kStaticActorIdBase | 0x00000300U, 0, 0, 2, "barrierZone", { 0x0F });
        REQUIRE(event);
        const auto stream = bahamut::protocol::SerializeSubPacket(*event);
        REQUIRE(stream);
        a.writerOwned = false;
        REQUIRE_FALSE(a.runtime.AdmissionWriterOwned());
        a.Pump(bahamut::ipc::ClientPacketRelay{ kCharacter, *stream, false });
        for (const auto& frame : a.Drain())
        {
            REQUIRE_FALSE(bahamut::tests::harness::EnvelopeBody<bahamut::ipc::WorldRequestZoneChange>(frame));
        }
        const auto calls = dbInterface.db.calls().size();
        // Admission replies are withheld too.
        a.Pump(bahamut::ipc::MapAdmissionQuery{ kCharacter, { 0x61, 0x62 } });
        REQUIRE(a.Drain().empty());
        REQUIRE(dbInterface.db.calls().size() == calls);
        // Regaining the writer lets the same query answer again.
        a.writerOwned = true;
        a.Pump(bahamut::ipc::MapAdmissionQuery{ kCharacter, { 0x61, 0x62 } });
        static_cast<void>(a.Take<bahamut::ipc::MapAdmissionChallenge>());
    }
}

TEST_CASE("Normal egress ignores the admission writer flag", "[map][ipc][admission][map-admission-barrier]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(BarrierCharacter());
    BarrierMap                                                a(23001);
    a.writerOwned = false;
    // A Begin without a grant keeps its pre-barrier behavior even with the flag clear.
    a.Pump(bahamut::ipc::SessionBegin{ kCharacter, true, 0, 1 });
    REQUIRE(a.Take<bahamut::ipc::SessionBeginConfirm>().errorCode == 0);
    REQUIRE(a.runtime.Sessions().Contains(kCharacter));
}

TEST_CASE("A grantless Begin waits for an explicit SessionEnd", "[map][ipc][admission][map-admission-barrier]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(BarrierCharacter());
    BarrierMap                                                a(23001);
    constexpr std::uint64_t                                   start = 1'000'000;
    const bahamut::ipc::MapAdmissionQuery                     query{ kCharacter, { 0x41, 0x42 } };
    a.PumpAt(start, query);
    const auto                              challenge = a.Take<bahamut::ipc::MapAdmissionChallenge>();
    const bahamut::ipc::MapAdmissionConfirm confirm{ kCharacter, query.barrier, challenge.incarnation, challenge.challenge, kTestWorld };
    a.PumpAt(start, confirm);
    const auto ready = a.Take<bahamut::ipc::MapAdmissionState>();
    REQUIRE(ready.ready);
    const bahamut::ipc::AdmissionStatus grant{ ready.incarnation, ready.grant, 77 };

    // The barrier still owns the character, so a delayed normal Begin must not recreate a writer.
    const auto calls = dbInterface.db.calls().size();
    a.PumpAt(start + 10'000, bahamut::ipc::SessionBegin{ kCharacter, true, 0, 1 });
    REQUIRE(a.Take<bahamut::ipc::SessionBeginConfirm>().errorCode != 0);
    REQUIRE_FALSE(a.runtime.Sessions().Contains(kCharacter));
    REQUIRE(dbInterface.db.calls().size() == calls);
    REQUIRE(a.runtime.AuthorizeAdmissionTraffic(kCharacter, grant));

    SECTION("time never ends the hold or revokes the grant")
    {
        a.PumpAt(start + 3'600'000, bahamut::ipc::SessionBegin{ kCharacter, true, 0, 1 });
        REQUIRE(a.Take<bahamut::ipc::SessionBeginConfirm>().errorCode != 0);
        REQUIRE_FALSE(a.runtime.Sessions().Contains(kCharacter));
        REQUIRE(a.runtime.AuthorizeAdmissionTraffic(kCharacter, grant));
        a.PumpAt(start + 3'600'001, bahamut::ipc::SessionBegin{ kCharacter, true, 0, 77, {}, {}, grant });
        REQUIRE(a.Take<bahamut::ipc::SessionBeginConfirm>().errorCode == 0);
    }
    SECTION("an explicit release ends the hold at once")
    {
        a.PumpAt(start + 11'000, bahamut::ipc::MapAdmissionRelease{ kCharacter, query.barrier, challenge.incarnation });
        a.PumpAt(start + 11'000, bahamut::ipc::SessionBegin{ kCharacter, true, 0, 1 });
        REQUIRE(a.Take<bahamut::ipc::SessionBeginConfirm>().errorCode == 0);
        REQUIRE_FALSE(a.runtime.AuthorizeAdmissionTraffic(kCharacter, grant));
    }
    SECTION("a release keeps a grant that a session already used")
    {
        a.PumpAt(start + 11'000, bahamut::ipc::SessionBegin{ kCharacter, true, 0, 77, {}, {}, grant });
        REQUIRE(a.Take<bahamut::ipc::SessionBeginConfirm>().errorCode == 0);
        a.PumpAt(start + 12'000, bahamut::ipc::MapAdmissionRelease{ kCharacter, query.barrier, challenge.incarnation });
        REQUIRE(a.runtime.AuthorizeAdmissionTraffic(kCharacter, CurrentAdmissionStatus(a.runtime)));
        REQUIRE(a.runtime.Sessions().Contains(kCharacter));
        // A granted session also refuses a delayed normal Begin.
        a.PumpAt(start + 40'000, bahamut::ipc::SessionBegin{ kCharacter, true, 0, 1 });
        REQUIRE_FALSE(a.TryTake<bahamut::ipc::SessionBeginConfirm>());
        REQUIRE(CurrentAdmissionStatus(a.runtime).grant == grant.grant);
    }
}

TEST_CASE("The admission expiry pump ignores replies queued past the deadline", "[map][ipc][admission][map-admission-barrier]")
{
    BarrierMap   a(23001), b(184);
    BarrierWorld world;
    a.channelFixture.UseWorldRegistry(world.registry);
    b.channelFixture.UseWorldRegistry(world.registry);
    const auto sessionFrame = world.SessionFrame();
    REQUIRE(sessionFrame.establishedIdentity);
    REQUIRE(world.server.DispatchScopedBackendSends(world.context, sessionFrame.backendSends) == 0);
    const auto queries = world.Drain();
    REQUIRE(world.Member(a, kMapA, BarrierWorld::Find<bahamut::ipc::MapAdmissionQuery>(queries, kMapA)).ready);
    static_cast<void>(world.Drain());
    REQUIRE_FALSE(world.Resume(*sessionFrame.establishedIdentity));
    static_cast<void>(world.Drain());

    // Map B answers, but its reply is still queued when the deadline passes.
    b.Pump(BarrierWorld::Find<bahamut::ipc::MapAdmissionQuery>(queries, kMapB));
    const auto challenge = b.Take<bahamut::ipc::MapAdmissionChallenge>();
    REQUIRE(world.incoming.Receive({ BarrierWorld::Ipp(kMapB), world.incoming.Encode(world.context, BarrierWorld::Ipp(kMapB), challenge) }));
    world.Tick(std::chrono::steady_clock::now() + std::chrono::minutes(5));
    for (const auto& frame : world.Drain())
    {
        REQUIRE_FALSE(bahamut::tests::harness::EnvelopeBody<bahamut::ipc::MapAdmissionConfirm>(frame.payload));
        REQUIRE_FALSE(bahamut::tests::harness::EnvelopeBody<bahamut::ipc::MapAdmissionQuery>(frame.payload));
        REQUIRE_FALSE(bahamut::tests::harness::EnvelopeBody<bahamut::ipc::MapAdmissionClosePublished>(frame.payload));
    }
    REQUIRE_FALSE(world.registry.IsWaitingForSave(*sessionFrame.establishedIdentity));
}

TEST_CASE("Failed lifecycle confirms follow the admission egress gate", "[map][ipc][admission][map-admission-barrier]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(BarrierCharacter());
    BarrierMap                                                a(23001), b(184);
    BarrierWorld                                              world;
    a.channelFixture.UseWorldRegistry(world.registry);
    b.channelFixture.UseWorldRegistry(world.registry);
    const auto login = world.Login(a, b);

    SECTION("a failed End is published only while the writer flag is set")
    {
        const auto request = a.Produce(184);
        world.Pump(kMapA, request);
        const auto end = BarrierWorld::Find<bahamut::ipc::SessionEnd>(world.Drain(), kMapA);
        dbInterface.db.onFailureOnce(std::string(bahamut::map::kSaveRestedExperienceSql), 2013);
        a.writerOwned = false;
        a.Pump(end);
        REQUIRE_FALSE(a.TryTake<bahamut::ipc::SessionEndConfirm>());
        // The same failure leaves once the Map owns its writer again.
        a.writerOwned = true;
        dbInterface.db.onFailureOnce(std::string(bahamut::map::kSaveRestedExperienceSql), 2013);
        a.Pump(end);
        REQUIRE(a.Take<bahamut::ipc::SessionEndConfirm>().errorCode != 0);
    }
    SECTION("a failed End with a revoked grant is withheld")
    {
        const bahamut::ipc::MapAdmissionQuery query{ kCharacter, { 0x51, 0x52 } };
        a.Pump(query);
        const auto challenge = a.Take<bahamut::ipc::MapAdmissionChallenge>();
        a.Pump(bahamut::ipc::MapAdmissionConfirm{ kCharacter, query.barrier, challenge.incarnation, challenge.challenge, kTestWorld });
        REQUIRE(a.Take<bahamut::ipc::MapAdmissionState>().ready);
        bahamut::ipc::SessionEnd end;
        end.sessionId                   = kCharacter;
        end.worldRegistrationGeneration = login.worldRegistrationGeneration;
        end.admissionStatus             = login.admissionStatus;
        a.Pump(end);
        REQUIRE_FALSE(a.TryTake<bahamut::ipc::SessionEndConfirm>());
    }
    SECTION("a failed Begin with a revoked grant is withheld")
    {
        const bahamut::ipc::MapAdmissionQuery query{ kCharacter, { 0x53, 0x54 } };
        a.Pump(query);
        const auto challenge = a.Take<bahamut::ipc::MapAdmissionChallenge>();
        a.Pump(bahamut::ipc::MapAdmissionConfirm{ kCharacter, query.barrier, challenge.incarnation, challenge.challenge, kTestWorld });
        REQUIRE(a.Take<bahamut::ipc::MapAdmissionState>().ready);
        a.Pump(login);
        REQUIRE_FALSE(a.TryTake<bahamut::ipc::SessionBeginConfirm>());
    }
    SECTION("a failed Begin is published only while the writer flag is set")
    {
        const bahamut::ipc::MapAdmissionQuery query{ kCharacter, { 0x55, 0x56 } };
        a.Pump(query);
        const auto challenge = a.Take<bahamut::ipc::MapAdmissionChallenge>();
        a.Pump(bahamut::ipc::MapAdmissionConfirm{ kCharacter, query.barrier, challenge.incarnation, challenge.challenge, kTestWorld });
        const auto                          ready = a.Take<bahamut::ipc::MapAdmissionState>();
        const bahamut::ipc::AdmissionStatus grant{ ready.incarnation, ready.grant, 77 };
        // A current grant on a non-login Begin without a request is refused.
        const bahamut::ipc::SessionBegin refused{ kCharacter, false, 0, 77, {}, {}, grant };
        a.Pump(refused);
        REQUIRE(a.Take<bahamut::ipc::SessionBeginConfirm>().errorCode != 0);
        a.writerOwned = false;
        a.Pump(refused);
        REQUIRE_FALSE(a.TryTake<bahamut::ipc::SessionBeginConfirm>());
    }
}

TEST_CASE("An unused admission grant serves a later first handoff", "[map][ipc][admission][map-admission-barrier]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(BarrierCharacter());
    BarrierMap                                                a(23001), b(184);
    BarrierWorld                                              world;
    a.channelFixture.UseWorldRegistry(world.registry);
    b.channelFixture.UseWorldRegistry(world.registry);
    static_cast<void>(world.Login(a, b));
    // Map B's grant stays unused while the character plays on Map A.
    const auto request = a.Produce(184);
    world.Pump(kMapA, request);
    const auto end = BarrierWorld::Find<bahamut::ipc::SessionEnd>(world.Drain(), kMapA);
    a.Pump(end);
    const auto ended = a.Take<bahamut::ipc::SessionEndConfirm>();
    REQUIRE(ended.errorCode == 0);
    world.Pump(kMapA, ended);
    const auto begin = BarrierWorld::Find<bahamut::ipc::SessionBegin>(world.Drain(), kMapB);
    REQUIRE(begin.admissionStatus.Valid());
    b.Pump(begin);
    REQUIRE(b.Take<bahamut::ipc::SessionBeginConfirm>().errorCode == 0);
    REQUIRE(b.runtime.Sessions().Contains(kCharacter));
}

TEST_CASE("A failed load then End closes the initial login", "[map][ipc][admission][map-admission-barrier]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(BarrierCharacter());
    BarrierMap                                                a(23001);
    const bahamut::ipc::MapAdmissionQuery                     query{ kCharacter, { 0x45, 0x46 } };
    a.Pump(query);
    const auto challenge = a.Take<bahamut::ipc::MapAdmissionChallenge>();
    a.Pump(bahamut::ipc::MapAdmissionConfirm{ kCharacter, query.barrier, challenge.incarnation, challenge.challenge, kTestWorld });
    const auto                          ready = a.Take<bahamut::ipc::MapAdmissionState>();
    const bahamut::ipc::AdmissionStatus grant{ ready.incarnation, ready.grant, 77 };
    const bahamut::ipc::SessionBegin    begin{ kCharacter, true, 0, 77, {}, {}, grant };
    dbInterface.db.onFailureOnce(std::string(bahamut::map::kGetCharacterCoreSql), 1);
    a.Pump(begin);
    REQUIRE(a.Take<bahamut::ipc::SessionBeginConfirm>().errorCode != 0);
    REQUIRE_FALSE(a.runtime.Sessions().Contains(kCharacter));

    bahamut::ipc::SessionEnd end;
    end.sessionId                   = kCharacter;
    end.worldRegistrationGeneration = 77;
    end.admissionStatus             = grant;
    a.Pump(end);
    REQUIRE(a.Take<bahamut::ipc::SessionEndConfirm>().errorCode == 0);

    const auto calls = dbInterface.db.calls().size();
    a.Pump(begin);
    REQUIRE(a.Take<bahamut::ipc::SessionBeginConfirm>().errorCode != 0);
    REQUIRE_FALSE(a.runtime.Sessions().Contains(kCharacter));
    REQUIRE(dbInterface.db.calls().size() == calls);
}

TEST_CASE("A restarted World ends the grants of the previous World", "[map][ipc][admission][map-admission-barrier]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(BarrierCharacter());
    BarrierMap                                                a(23001);
    const bahamut::ipc::AdmissionId                           previousWorld{ 0x71, 0x72 };
    const bahamut::ipc::AdmissionId                           restartedWorld{ 0x73, 0x74 };
    const bahamut::ipc::MapAdmissionQuery                     query{ kCharacter, { 0x47, 0x48 } };
    a.Pump(query);
    const auto challenge = a.Take<bahamut::ipc::MapAdmissionChallenge>();
    a.Pump(bahamut::ipc::MapAdmissionConfirm{ kCharacter, query.barrier, challenge.incarnation, challenge.challenge, previousWorld });
    const auto                          ready = a.Take<bahamut::ipc::MapAdmissionState>();
    const bahamut::ipc::AdmissionStatus grant{ ready.incarnation, ready.grant, 77 };
    a.Pump(bahamut::ipc::SessionBegin{ kCharacter, true, 0, 77, {}, {}, grant });
    REQUIRE(a.Take<bahamut::ipc::SessionBeginConfirm>().errorCode == 0);
    REQUIRE(CurrentAdmissionStatus(a.runtime).Valid());

    bahamut::ipc::SessionEnd normalEnd;
    normalEnd.sessionId                   = kCharacter;
    normalEnd.worldRegistrationGeneration = 77;
    // The World that granted the session keeps it granted.
    a.Pump(bahamut::ipc::Heartbeat{ previousWorld });
    a.Pump(bahamut::ipc::SessionBegin{ kCharacter, true, 0, 1 });
    REQUIRE_FALSE(a.TryTake<bahamut::ipc::SessionBeginConfirm>());
    a.Pump(normalEnd);
    REQUIRE_FALSE(a.TryTake<bahamut::ipc::SessionEndConfirm>());
    REQUIRE(a.runtime.Sessions().Contains(kCharacter));

    // A World restart shorter than the peer timeout leaves the session alive. Its
    // first heartbeat ends the old grant, so normal admission recovers.
    a.Pump(bahamut::ipc::Heartbeat{ restartedWorld });
    REQUIRE_FALSE(CurrentAdmissionStatus(a.runtime).Valid());
    REQUIRE_FALSE(a.runtime.AuthorizeAdmissionTraffic(kCharacter, grant));
    a.Pump(normalEnd);
    REQUIRE(a.Take<bahamut::ipc::SessionEndConfirm>().errorCode == 0);
    REQUIRE_FALSE(a.runtime.Sessions().Contains(kCharacter));

    // A restarted World can reuse registration numbers only under a fresh association.
    auto&      endpoint            = a.channelFixture;
    const auto previousAssociation = endpoint.peers.Current(endpoint.peer);
    REQUIRE(previousAssociation);
    endpoint.peers.Close(endpoint.peer, *previousAssociation, bahamut::ipc::IpcFaultReason::PeerUnavailable);
    const auto fault = endpoint.peers.Closure(endpoint.peer);
    REQUIRE(fault);
    REQUIRE(a.client.CloseAssociation(endpoint.peers, *fault));
    // The socket owner's next flush purges the closed association before reopening.
    static_cast<void>(endpoint.transport.FlushOutbound(endpoint.now, [](const bahamut::ipc::Ipp&, std::span<const std::uint8_t>)
                                                       {
                                                           return bahamut::ipc::SendResult::Accepted;
                                                       }));
    endpoint.peers.Tick(endpoint.now);
    REQUIRE(endpoint.transport.BeginReopen());
    REQUIRE(endpoint.peers.Start(endpoint.peer, endpoint.now));
    const auto mapNonce   = bahamut::tests::harness::ScopedIpcFixture::Nonce(4);
    const auto worldNonce = bahamut::tests::harness::ScopedIpcFixture::Nonce(5);
    REQUIRE(endpoint.peers.ProcessBootstrap(endpoint.peer, { { bahamut::ipc::MessageScope::Bootstrap }, bahamut::ipc::PeerChallenge{ mapNonce, worldNonce } }, endpoint.now));
    REQUIRE(endpoint.peers.ProcessBootstrap(endpoint.peer, { { bahamut::ipc::MessageScope::Bootstrap }, bahamut::ipc::PeerEstablished{ mapNonce, worldNonce } }, endpoint.now));
    REQUIRE(a.client.BindAssociation(endpoint.peers, endpoint.peer));
    const auto encoded = bahamut::ipc::EncodeEnvelope(
        { bahamut::ipc::MessageScope::Session, kCharacter, 1, 1, worldNonce }, bahamut::ipc::SessionBegin{ kCharacter, true, 0, 1 });
    REQUIRE(encoded);
    REQUIRE(endpoint.Receive(*encoded));
    endpoint.PumpIncoming(endpoint.now);
    REQUIRE(a.Take<bahamut::ipc::SessionBeginConfirm>().errorCode == 0);
    REQUIRE(a.runtime.Sessions().Contains(kCharacter));
}

TEST_CASE("World names its incarnation in heartbeats and confirms", "[map][ipc][admission][map-admission-barrier]")
{
    BarrierMap   a(23001);
    BarrierWorld world;
    a.channelFixture.UseWorldRegistry(world.registry);
    REQUIRE(world.registry.WorldIncarnation().Valid());
    world.server.SetWorldIncarnation(world.registry.WorldIncarnation());
    world.Pump(kMapA, bahamut::ipc::Heartbeat{});
    const std::vector<bahamut::ipc::Ipp> endpoints{ BarrierWorld::Ipp(kMapA) };
    static_cast<void>(world.server.TickPeerLiveness(1'000'000, endpoints));
    const auto heartbeat = BarrierWorld::Find<bahamut::ipc::Heartbeat>(world.Drain(), kMapA);
    REQUIRE(heartbeat.worldIncarnation == world.registry.WorldIncarnation());

    const auto sessionFrame = world.SessionFrame();
    REQUIRE(sessionFrame.establishedIdentity);
    REQUIRE(world.server.DispatchScopedBackendSends(world.context, sessionFrame.backendSends) == 0);
    a.Pump(BarrierWorld::Find<bahamut::ipc::MapAdmissionQuery>(world.Drain(), kMapA));
    world.Pump(kMapA, a.Take<bahamut::ipc::MapAdmissionChallenge>());
    const auto confirm = BarrierWorld::Find<bahamut::ipc::MapAdmissionConfirm>(world.Drain(), kMapA);
    REQUIRE(confirm.worldIncarnation == world.registry.WorldIncarnation());
}

TEST_CASE("A restarted unused map loses its World grant", "[map][ipc][admission][map-admission-barrier]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(BarrierCharacter());
    BarrierMap                                                a(23001), b(184);
    BarrierWorld                                              world;
    a.channelFixture.UseWorldRegistry(world.registry);
    b.channelFixture.UseWorldRegistry(world.registry);
    const auto login = world.Login(a, b);
    REQUIRE(world.registry.AdmissionStatusFor(kCharacter, kMapB).Valid());

    // Map B restarts while it holds no session. It has no grants and no writers.
    BarrierMap restartedB(184);
    world.Pump(kMapB, bahamut::ipc::Heartbeat{ {}, restartedB.runtime.AdmissionIncarnation() });
    REQUIRE_FALSE(world.registry.AdmissionStatusFor(kCharacter, kMapB).Valid());
    REQUIRE(world.registry.AdmissionStatusFor(kCharacter, kMapA).Valid());

    // The first handoff to the restarted Map is normal and admits.
    const auto request = a.Produce(184);
    world.Pump(kMapA, request);
    const auto end = BarrierWorld::Find<bahamut::ipc::SessionEnd>(world.Drain(), kMapA);
    REQUIRE_FALSE(end.destinationAdmissionStatus.Valid());
    a.Pump(end);
    const auto ended = a.Take<bahamut::ipc::SessionEndConfirm>();
    REQUIRE(ended.errorCode == 0);
    world.Pump(kMapA, ended);
    const auto begin = BarrierWorld::Find<bahamut::ipc::SessionBegin>(world.Drain(), kMapB);
    REQUIRE_FALSE(begin.admissionStatus.Valid());
    REQUIRE(begin.worldRegistrationGeneration == login.worldRegistrationGeneration);
    restartedB.Pump(begin);
    REQUIRE(restartedB.Take<bahamut::ipc::SessionBeginConfirm>().errorCode == 0);
    REQUIRE(restartedB.runtime.Sessions().Contains(kCharacter));
}

TEST_CASE("Ending a session releases its unused grant", "[map][ipc][admission][map-admission-barrier]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(BarrierCharacter());
    BarrierMap                                                a(23001), b(184);
    BarrierWorld                                              world;
    a.channelFixture.UseWorldRegistry(world.registry);
    b.channelFixture.UseWorldRegistry(world.registry);
    static_cast<void>(world.Login(a, b));
    // Map B's unused grant holds the character.
    const auto grantB = world.registry.AdmissionStatusFor(kCharacter, kMapB);
    REQUIRE(b.runtime.AuthorizeAdmissionTraffic(kCharacter, grantB));

    const auto logout = world.registry.ApplyClientDisconnect(kCharacter);
    REQUIRE(logout.Succeeded());
    static_cast<void>(world.server.DispatchScopedBackendSends(world.context, logout.backendSends));
    const auto frames = world.Drain();
    // The retiring owner's End retries still present Map A's grant, so it is kept.
    for (const auto& frame : frames)
    {
        REQUIRE_FALSE((frame.ipp == BarrierWorld::Ipp(kMapA) && bahamut::tests::harness::EnvelopeBody<bahamut::ipc::MapAdmissionRelease>(frame.payload)));
    }
    REQUIRE(world.registry.AdmissionStatusFor(kCharacter, kMapA).Valid());
    b.Pump(BarrierWorld::Find<bahamut::ipc::MapAdmissionRelease>(frames, kMapB));
    REQUIRE_FALSE(b.runtime.AuthorizeAdmissionTraffic(kCharacter, grantB));
    REQUIRE(b.runtime.IdleAdmissionHolds().empty());
}

TEST_CASE("A lost grant release lapses through the idle hold report", "[map][ipc][admission][map-admission-barrier]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(BarrierCharacter());
    BarrierMap                                                a(23001), b(184);
    BarrierWorld                                              world;
    a.channelFixture.UseWorldRegistry(world.registry);
    b.channelFixture.UseWorldRegistry(world.registry);
    static_cast<void>(world.Login(a, b));
    // Ticks stay inside the peer timeout so liveness ends no session.
    const std::uint64_t start    = bahamut::ipc::SteadyMillisecondsNow();
    const auto          idleHold = [](BarrierMap& map, std::uint64_t millis)
    {
        map.PumpAt(millis, bahamut::ipc::Heartbeat{});
        map.channelFixture.TickPeerLiveness(millis);
        std::optional<bahamut::ipc::MapAdmissionState> hold;
        for (const auto& frame : map.Drain())
        {
            if (const auto parsed = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::MapAdmissionState>(frame))
            {
                REQUIRE_FALSE(hold);
                hold = *parsed;
            }
        }
        return hold;
    };

    // A hold the live session still backs draws no release.
    REQUIRE_FALSE(idleHold(a, start));
    const auto backed = idleHold(b, start);
    REQUIRE(backed);
    REQUIRE(backed->grant == world.registry.AdmissionStatusFor(kCharacter, kMapB).grant);
    world.Pump(kMapB, *backed);
    REQUIRE(world.Drain().empty());

    // The release sent at logout is lost.
    const bahamut::ipc::AdmissionStatus grantB{ backed->incarnation, backed->grant };
    const auto                          logout = world.registry.ApplyClientDisconnect(kCharacter);
    REQUIRE(logout.Succeeded());
    static_cast<void>(world.Drain());
    REQUIRE(b.runtime.AuthorizeAdmissionTraffic(kCharacter, grantB));

    const auto orphaned = idleHold(b, start + bahamut::ipc::kIpcHeartbeatIntervalMillis);
    REQUIRE(orphaned);
    world.Pump(kMapB, *orphaned);
    b.Pump(BarrierWorld::Find<bahamut::ipc::MapAdmissionRelease>(world.Drain(), kMapB));
    REQUIRE_FALSE(idleHold(b, start + 2 * bahamut::ipc::kIpcHeartbeatIntervalMillis));
    REQUIRE_FALSE(b.runtime.AuthorizeAdmissionTraffic(kCharacter, grantB));
}

TEST_CASE("A restarted map reopens its completed barrier member", "[map][ipc][admission][map-admission-barrier]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(BarrierCharacter());
    BarrierMap                                                a(23001), b(184);
    BarrierWorld                                              world;
    a.channelFixture.UseWorldRegistry(world.registry);
    b.channelFixture.UseWorldRegistry(world.registry);
    const auto sessionFrame = world.SessionFrame();
    REQUIRE(sessionFrame.establishedIdentity);
    static_cast<void>(world.server.DispatchScopedBackendSends(world.context, sessionFrame.backendSends));
    const auto frames = world.Drain();
    REQUIRE(world.Member(a, kMapA, BarrierWorld::Find<bahamut::ipc::MapAdmissionQuery>(frames, kMapA)).ready);
    static_cast<void>(world.Drain());
    REQUIRE(world.Member(b, kMapB, BarrierWorld::Find<bahamut::ipc::MapAdmissionQuery>(frames, kMapB)).ready);
    static_cast<void>(world.Drain());

    // Map B restarts before the waiting login resumes. Its old grant is gone,
    // so the completed barrier must not admit with it.
    BarrierMap restartedB(184);
    world.Pump(kMapB, bahamut::ipc::Heartbeat{ {}, restartedB.runtime.AdmissionIncarnation() });
    REQUIRE_FALSE(world.Resume(*sessionFrame.establishedIdentity));
    REQUIRE_FALSE(world.registry.GetZoneSession(kCharacter));
    const auto retry = world.Drain();
    const auto query = BarrierWorld::Find<bahamut::ipc::MapAdmissionQuery>(retry, kMapB);
    a.Pump(BarrierWorld::Find<bahamut::ipc::MapAdmissionConfirm>(retry, kMapA));
    const auto stillReady = a.Take<bahamut::ipc::MapAdmissionState>();
    REQUIRE(stillReady.ready);
    world.Pump(kMapA, stillReady);
    static_cast<void>(world.Drain());
    REQUIRE_FALSE(world.Resume(*sessionFrame.establishedIdentity));
    static_cast<void>(world.Drain());
    REQUIRE(world.Member(restartedB, kMapB, query).ready);
    static_cast<void>(world.Drain());

    REQUIRE(world.Resume(*sessionFrame.establishedIdentity));
    const auto begin = BarrierWorld::Find<bahamut::ipc::SessionBegin>(world.Drain(), kMapA);
    REQUIRE(begin.admissionStatus.grant == stillReady.grant);
    REQUIRE(world.registry.AdmissionStatusFor(kCharacter, kMapB).incarnation == restartedB.runtime.AdmissionIncarnation());
}

TEST_CASE("A restarted map drops the retiring owner grant", "[map][ipc][admission][map-admission-barrier]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(BarrierCharacter());
    BarrierMap                                                a(23001), b(184);
    BarrierWorld                                              world;
    a.channelFixture.UseWorldRegistry(world.registry);
    b.channelFixture.UseWorldRegistry(world.registry);
    static_cast<void>(world.Login(a, b));
    // The logout End is lost, so World keeps a retiring owner for Map A.
    REQUIRE(world.registry.ApplyClientDisconnect(kCharacter).Succeeded());
    static_cast<void>(world.Drain());
    REQUIRE(world.registry.GetRetiringMapOwner(kCharacter));
    REQUIRE(world.registry.AdmissionStatusFor(kCharacter, kMapA).Valid());

    BarrierMap restartedA(23001);
    world.Pump(kMapA, bahamut::ipc::Heartbeat{ {}, restartedA.runtime.AdmissionIncarnation() });
    REQUIRE_FALSE(world.registry.AdmissionStatusFor(kCharacter, kMapA).Valid());
    const auto sends = world.registry.RetryRetiringMapOwners(kMapA, std::chrono::steady_clock::now() + std::chrono::seconds(2));
    REQUIRE(sends.size() == 1);
    static_cast<void>(world.server.DispatchScopedBackendSends(world.context, sends));
    const auto end = BarrierWorld::Find<bahamut::ipc::SessionEnd>(world.Drain(), kMapA);
    // A stale grant would be refused by the restarted Map forever.
    REQUIRE_FALSE(end.admissionStatus.Valid());
    restartedA.Pump(end);
    const auto confirmed = restartedA.Take<bahamut::ipc::SessionEndConfirm>();
    REQUIRE(confirmed.errorCode == 0);
    world.Pump(kMapA, confirmed);
    REQUIRE_FALSE(world.registry.GetRetiringMapOwner(kCharacter));
}

TEST_CASE("A handoff ahead of the first heartbeat is resent without a grant", "[map][ipc][admission][map-admission-barrier]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(BarrierCharacter());
    BarrierMap                                                a(23001), b(184);
    BarrierWorld                                              world;
    a.channelFixture.UseWorldRegistry(world.registry);
    b.channelFixture.UseWorldRegistry(world.registry);
    const auto login = world.Login(a, b);

    // Map B restarts, and the handoff reaches it before World hears its new boot.
    BarrierMap restartedB(184);
    const auto request = a.Produce(184);
    world.Pump(kMapA, request);
    const auto end = BarrierWorld::Find<bahamut::ipc::SessionEnd>(world.Drain(), kMapA);
    a.Pump(end);
    const auto ended = a.Take<bahamut::ipc::SessionEndConfirm>();
    REQUIRE(ended.errorCode == 0);
    world.Pump(kMapA, ended);
    const auto stale = BarrierWorld::Find<bahamut::ipc::SessionBegin>(world.Drain(), kMapB);
    REQUIRE(stale.admissionStatus.Valid());
    restartedB.Pump(stale);
    REQUIRE_FALSE(restartedB.TryTake<bahamut::ipc::SessionBeginConfirm>());
    REQUIRE_FALSE(restartedB.runtime.Sessions().Contains(kCharacter));

    world.Pump(kMapB, bahamut::ipc::Heartbeat{ {}, restartedB.runtime.AdmissionIncarnation() });
    const auto resent = BarrierWorld::Find<bahamut::ipc::SessionBegin>(world.Drain(), kMapB);
    REQUIRE_FALSE(resent.admissionStatus.Valid());
    REQUIRE(resent.requestId == stale.requestId);
    REQUIRE(resent.worldRegistrationGeneration == login.worldRegistrationGeneration);
    restartedB.Pump(resent);
    const auto confirm = restartedB.Take<bahamut::ipc::SessionBeginConfirm>();
    REQUIRE(confirm.errorCode == 0);
    REQUIRE(restartedB.runtime.Sessions().Contains(kCharacter));
    world.Pump(kMapB, confirm);
    const auto* session = world.registry.GetZoneSession(kCharacter);
    REQUIRE(session);
    REQUIRE_FALSE(session->arrivingZoneRequest);

    // Later heartbeats of the same boot resend nothing.
    world.Pump(kMapB, bahamut::ipc::Heartbeat{ {}, restartedB.runtime.AdmissionIncarnation() });
    for (const auto& frame : world.Drain())
    {
        REQUIRE_FALSE(bahamut::tests::harness::EnvelopeBody<bahamut::ipc::SessionBegin>(frame.payload));
    }
}

TEST_CASE("World identifies itself before its first lifecycle send", "[map][ipc][admission][map-admission-barrier]")
{
    BarrierWorld world;
    world.barrierRequired = false;
    world.server.SetWorldIncarnation(world.registry.WorldIncarnation());
    const auto sessionFrame = world.SessionFrame();
    REQUIRE(sessionFrame.establishedIdentity);
    static_cast<void>(world.server.DispatchScopedBackendSends(world.context, sessionFrame.backendSends));
    // The identifying heartbeat leaves ahead of the first Begin, and only once.
    std::optional<std::size_t> heartbeatAt, beginAt;
    std::size_t                heartbeats = 0;
    const auto                 frames     = world.Drain();
    for (std::size_t index = 0; index < frames.size(); ++index)
    {
        if (frames[index].ipp != BarrierWorld::Ipp(kMapA))
        {
            continue;
        }
        if (const auto heartbeat = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::Heartbeat>(frames[index].payload))
        {
            REQUIRE(heartbeat->worldIncarnation == world.registry.WorldIncarnation());
            heartbeatAt = index;
            ++heartbeats;
        }
        if (bahamut::tests::harness::EnvelopeBody<bahamut::ipc::SessionBegin>(frames[index].payload))
        {
            beginAt = index;
        }
    }
    REQUIRE(heartbeatAt);
    REQUIRE(beginAt);
    REQUIRE(*heartbeatAt < *beginAt);
    REQUIRE(heartbeats == 1);
    static_cast<void>(world.server.DispatchScopedBackendSends(world.context, sessionFrame.backendSends));
    for (const auto& frame : world.Drain())
    {
        REQUIRE_FALSE(bahamut::tests::harness::EnvelopeBody<bahamut::ipc::Heartbeat>(frame.payload));
    }
}

TEST_CASE("Fresh pending admission uses the persisted route and the initial login", "[map][ipc][admission][airship][database][map-admission-barrier]")
{
    using namespace bahamut::map;
    bahamut::lua::LuaHost host(std::filesystem::current_path() / "scripts");
    REQUIRE(host.StartupSucceeded());
    LuaHostMapRuntime authored(host);
    const auto        catalog = authored.GetAirshipCatalog();
    REQUIRE(catalog);
    const auto& route       = catalog->Routes().front();
    const auto  destination = route.destinationZoneId;
    for (int routeMode : { 0, 1, 2, 3, 4, 5 })
    {
        const bool destinationRoute = routeMode == 1;
        INFO("route mode=" << routeMode);
        INFO("persisted destination route=" << destinationRoute);
        auto seed = BarrierCharacter();
        seed.itemPackages.push_back({ kCharacterItemPackageCurrencyCrystals, { { 0, 1000001, 5000, 1, std::nullopt, std::nullopt } } });
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(seed);
        auto                                                      loaded = LoadCharacterCore(kCharacter);
        REQUIRE(loaded.Succeeded());
        auto               core = *loaded.character;
        AirshipTransaction book;
        book.operationId = NewAirshipOperationId();
        book.kind        = AirshipOperationKind::Book;
        AirshipBooking booking;
        booking.characterId        = kCharacter;
        booking.bookingId          = book.operationId;
        booking.originZoneId       = core.currentZoneId;
        booking.bookedUtcMillis    = 135999;
        booking.updatedUtcMillis   = 135999;
        booking.departureUtcMillis = *NextAirshipDepartureUtcMillis(catalog->Schedule(), 135999);
        const auto quote           = MakeAirshipQuote(*catalog, core, route.attendantActorClassId, route.destinationChoice, false, false);
        REQUIRE(quote.Succeeded());
        booking.quote         = *quote.quote;
        book.immutableRequest = booking;
        const auto booked     = SaveAirshipInventoryOperation(kCharacter, book, catalog.get(), &core, false);
        REQUIRE(booked.Succeeded());

        struct CleanupBooking
        {
            AirshipOperationId bookingId;

            ~CleanupBooking()
            {
                static_cast<void>(bahamut::db::PreparedStmt("DELETE FROM chara_airship_bookings WHERE character_id=? AND booking_id=?", kCharacter, bookingId.ToString()));
            }
        } cleanup{ booking.bookingId };

        BarrierWorld world(std::nullopt, { false, true, 0 }, destination);
        if (routeMode < 2)
        {
            // The party predates the reload login, whose Begin must remain unconfirmed.
            world.barrierRequired = false;
            auto memberSeed       = BarrierCharacter();
            memberSeed.id         = kCharacter + 1;
            memberSeed.name       = "BarrierParty";
            dbInterface.db.AddCharacter(memberSeed);
            for (const auto actor : { kCharacter, memberSeed.id })
            {
                const auto priorSessionFrame = world.registry.ApplySessionId(BarrierSessionFrame(actor), bahamut::protocol::ConnectionType::Zone, 23001, world.routes);
                REQUIRE(priorSessionFrame.Succeeded());
                REQUIRE(priorSessionFrame.action == bahamut::world::WorldClientSessionAction::SessionStarted);
            }
            REQUIRE(world.registry.ApplyBackendPartyInvite({ kCharacter, bahamut::ipc::kPartyInviteByActorIdCommand, "", memberSeed.id }).Succeeded());
            REQUIRE(bahamut::tests::harness::CompletePartyInvite(world.registry, { memberSeed.id, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 }).Succeeded());
            REQUIRE(world.registry.GetPartySnapshot(kCharacter)->memberActorIds.size() == 2);
            const auto generation = world.registry.GetZoneSession(kCharacter)->registrationGeneration;
            REQUIRE(world.registry.ApplyClientDisconnect(kCharacter).Succeeded());
            REQUIRE(world.registry.ApplyBackendSessionEndConfirm({ kCharacter, 0, 0, generation }, world.routes).Succeeded());
            REQUIRE_FALSE(world.registry.GetZoneSession(kCharacter));
            REQUIRE_FALSE(world.registry.GetRetiringMapOwner(kCharacter));
            REQUIRE(world.registry.GetPartySnapshot(kCharacter)->memberActorIds.size() == 2);
            world.barrierRequired = true;
        }

        AirshipTransaction prepare;
        prepare.operationId             = NewAirshipOperationId();
        prepare.kind                    = AirshipOperationKind::PrepareTransfer;
        prepare.expectedBookingId       = booked.booking->bookingId;
        prepare.expectedVersion         = booked.booking->version;
        prepare.expectedState           = booked.booking->state;
        prepare.expectedLastOperationId = booked.booking->lastOperationId;
        const auto pendingResult        = PrepareAirshipTransfer(kCharacter, prepare, { core.currentZoneId, core.position, 1 }, 136000);
        REQUIRE(pendingResult.Succeeded());
        if (destinationRoute)
        {
            core.destinationZoneId = destination;
            REQUIRE(SavePlayerPosition(core).Succeeded());
        }
        REQUIRE(bahamut::db::PreparedStmt("UPDATE chara_airship_bookings SET origin_snapshot_version=2 WHERE character_id=?", kCharacter));
        BarrierMap a(23001), b(destination);
        a.channelFixture.UseWorldRegistry(world.registry);
        b.channelFixture.UseWorldRegistry(world.registry);
        if (routeMode == 5)
        {
            // World refuses this real source publication because its destination uses the same endpoint.
            auto sameEndpoint = bahamut::world::BuildRouteTable(std::vector<bahamut::ServerZoneRecord>{ { 23001, kMapA }, { destination, kMapA }, { 166, kMapB } });
            REQUIRE(sameEndpoint.Succeeded());
            world.routes = std::move(*sameEndpoint.table);
        }
        const auto sessionFrame = world.SessionFrame();
        REQUIRE(sessionFrame.establishedIdentity);
        REQUIRE(world.server.DispatchScopedBackendSends(world.context, sessionFrame.backendSends) == 0);
        const auto queries = world.Drain();
        REQUIRE(world.Member(a, kMapA, BarrierWorld::Find<bahamut::ipc::MapAdmissionQuery>(queries, kMapA)).ready);
        static_cast<void>(world.Drain());
        REQUIRE(world.Member(b, kMapB, BarrierWorld::Find<bahamut::ipc::MapAdmissionQuery>(queries, kMapB)).ready);
        static_cast<void>(world.Drain());
        REQUIRE(world.Resume(*sessionFrame.establishedIdentity));
        const auto initial = BarrierWorld::Find<bahamut::ipc::SessionBegin>(world.Drain(), destinationRoute ? kMapB : kMapA);
        REQUIRE(initial.isLogin);
        REQUIRE_FALSE(initial.requestId.Valid());
        REQUIRE_FALSE(bahamut::ipc::HasAirshipTransferContext(initial.airshipTransfer));
        if (routeMode < 2)
        {
            REQUIRE_FALSE(world.registry.GetZoneSession(kCharacter)->attachmentConfirmed);
            REQUIRE(world.registry.GetZoneSession(kCharacter)->initialLoginPending);
            REQUIRE(world.registry.AdmissionStatusFor(kCharacter, destinationRoute ? kMapB : kMapA).mapRegistrationGeneration == 0);
            REQUIRE(world.registry.GetPartySnapshot(kCharacter)->memberActorIds.size() == 2);
        }
        bahamut::protocol::ByteWriter payload(8);
        REQUIRE(payload.WriteUInt32(0));
        REQUIRE(payload.WriteUInt32(1));
        const auto language = bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Login), kCharacter, payload.Bytes());
        REQUIRE(language);
        const auto base = bahamut::protocol::MakeBasePacket(bahamut::protocol::ConnectionType::Zone, true, std::vector{ *language }, 12);
        REQUIRE(base);
        const auto bytes = bahamut::protocol::SerializeBasePacket(*base);
        REQUIRE(bytes);
        const auto waiting = bahamut::world::ProcessWorldClientBasePacket(*bytes, world.registry, world.routes, 23001, sessionFrame.establishedIdentity, world.peer.address);
        REQUIRE(waiting.Succeeded());
        REQUIRE(waiting.backendSends.empty());
        REQUIRE(waiting.clientPacketSends.empty());
        REQUIRE(world.registry.GetZoneSession(kCharacter)->pendingLoginControl);
        const auto deliver = [&](const bahamut::ZoneEndpoint& endpoint, const std::vector<std::uint8_t>& frame)
        {
            REQUIRE(world.incoming.Receive({ BarrierWorld::Ipp(endpoint), frame }));
            world.channelFixture.PumpIncoming(world.context, 100);
        };
        // Delivery scenarios select each independent outcome by type.
        const auto frameBytesOf = []<typename Message>(const std::vector<std::vector<std::uint8_t>>& frames, std::type_identity<Message>)
        {
            const auto found = std::find_if(frames.begin(), frames.end(), [](const auto& frame)
                                            {
                                                return bahamut::tests::harness::EnvelopeBody<Message>(frame).has_value();
                                            });
            REQUIRE(found != frames.end());
            return *found;
        };
        const auto frameOf = []<typename Message>(const std::vector<std::vector<std::uint8_t>>& frames, std::type_identity<Message>)
        {
            for (const auto& frame : frames)
            {
                if (auto decoded = bahamut::tests::harness::EnvelopeBody<Message>(frame))
                {
                    return decoded;
                }
            }
            return std::optional<Message>{};
        };
        bahamut::ipc::SessionBegin terminalBegin = initial;
        if (destinationRoute)
        {
            b.Pump(initial);
        }
        else
        {
            a.Pump(initial);
            const auto first = a.Drain();
            REQUIRE(first.size() == 3);
            const auto control  = frameOf(first, std::type_identity<bahamut::ipc::SessionBeginConfirm>{});
            const auto envelope = frameOf(first, std::type_identity<bahamut::ipc::ClientBoundPackets>{});
            const auto request  = frameOf(first, std::type_identity<bahamut::ipc::WorldRequestZoneChange>{});
            REQUIRE(control);
            REQUIRE(envelope);
            REQUIRE(request);
            const auto clientFrame  = frameBytesOf(first, std::type_identity<bahamut::ipc::ClientBoundPackets>{});
            const auto controlFrame = frameBytesOf(first, std::type_identity<bahamut::ipc::SessionBeginConfirm>{});
            const auto requestFrame = frameBytesOf(first, std::type_identity<bahamut::ipc::WorldRequestZoneChange>{});
            CHECK(control->reloadOnly);
            CHECK(control->airshipTransfer == initial.airshipTransfer);
            CHECK(control->requestId == initial.requestId);
            CHECK(envelope->stream.empty());
            CHECK(a.lua.hooks.empty());
            CHECK(a.runtime.Sessions().GetSession(kCharacter)->airshipTravel->requestSent);
            CHECK(request->airshipTransfer.pendingVersion == pendingResult.booking->version + 1);
            if (routeMode == 5)
            {
                deliver(kMapA, clientFrame);
                deliver(kMapA, controlFrame);
                const auto peerKey = bahamut::net::FormatTcpPeer(world.peer);
                REQUIRE(world.pending.at(peerKey).pendingBurstReplies == 0);
                const auto drain = bahamut::world::BuildPendingSendDrainBackendSend(kCharacter, world.registry.GetZoneSession(kCharacter), true);
                REQUIRE(drain);
                const auto replies = world.server.DispatchScopedBackendSends(world.context, std::span<const bahamut::world::BackendSend>(&*drain, 1));
                REQUIRE(replies == 1);
                const auto drainMessage = BarrierWorld::Find<bahamut::ipc::MapDrainPendingSends>(world.Drain(), kMapA);
                REQUIRE(world.pending.at(peerKey).pendingBurstReplies == 1);
                deliver(kMapA, requestFrame);
                const auto refusal = BarrierWorld::Find<bahamut::ipc::WorldError>(world.Drain(), kMapA);
                CHECK(refusal.airshipTransfer == request->airshipTransfer);
                a.Pump(refusal);
                const auto refusedFrames = a.Drain();
                REQUIRE_FALSE(refusedFrames.empty());
                for (const auto& frame : refusedFrames)
                {
                    deliver(kMapA, frame);
                }
                CHECK(world.pending.at(peerKey).pendingBurstReplies == 1);
                a.Pump(drainMessage);
                for (const auto& frame : a.Drain())
                {
                    deliver(kMapA, frame);
                }
                CHECK(world.pending.at(peerKey).pendingBurstReplies == 0);
                CHECK(a.lua.hooks.empty());
                const auto held = ReadAirshipOutcomeFenced(kCharacter);
                REQUIRE(held.booking);
                CHECK(held.booking->state == AirshipFinancialState::TransferPending);
                continue;
            }
            if (routeMode >= 2)
            {
                std::optional<bahamut::ipc::SessionEnd> retainedEnd;
                if (routeMode >= 3)
                {
                    deliver(kMapA, clientFrame);
                    deliver(kMapA, controlFrame);
                }
                if (routeMode == 4)
                {
                    deliver(kMapA, requestFrame);
                    retainedEnd = BarrierWorld::Find<bahamut::ipc::SessionEnd>(world.Drain(), kMapA);
                }
                const auto disconnected = world.registry.ApplyClientDisconnect(kCharacter);
                REQUIRE(disconnected.Succeeded());
                if (disconnected.backendSend)
                {
                    static_cast<void>(world.server.DispatchScopedBackendSends(world.context, std::span<const bahamut::world::BackendSend>(&*disconnected.backendSend, 1)));
                }
                else
                {
                    REQUIRE(routeMode == 4);
                    REQUIRE(retainedEnd);
                }
                const auto close = retainedEnd ? *retainedEnd : BarrierWorld::Find<bahamut::ipc::SessionEnd>(world.Drain(), kMapA);
                a.Pump(close);
                const auto closedFrames = a.Drain();
                const auto confirmed    = std::find_if(closedFrames.begin(), closedFrames.end(), [](const auto& frame)
                                                       {
                                                        const auto closeConfirm = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::SessionEndConfirm>(frame);
                                                        return closeConfirm && closeConfirm->errorCode == 0;
                                                       });
                REQUIRE(confirmed != closedFrames.end());
                deliver(kMapA, *confirmed);
                CHECK_FALSE(world.registry.GetRetiringMapOwner(kCharacter));
                CHECK_FALSE(a.runtime.Sessions().Contains(kCharacter));
                const auto stillPending = ReadAirshipOutcomeFenced(kCharacter);
                REQUIRE(stillPending.Succeeded());
                REQUIRE(stillPending.booking);
                CHECK(stillPending.booking->state == AirshipFinancialState::TransferPending);
                CHECK(stillPending.booking->version == pendingResult.booking->version + 1);
                CHECK(a.lua.hooks.empty());
                continue;
            }
            // Lost control confirmation leaves World unbound, so this request must be refused.
            deliver(kMapA, clientFrame);
            const auto peerKey = bahamut::net::FormatTcpPeer(world.peer);
            REQUIRE(world.pending.at(peerKey).pendingBurstReplies == 0);
            deliver(kMapA, clientFrame);
            CHECK(world.pending.at(peerKey).pendingBurstReplies == 0);
            CHECK(world.registry.AdmissionStatusFor(kCharacter, kMapA).mapRegistrationGeneration == 0);
            deliver(kMapA, requestFrame);
            REQUIRE(world.Drain().empty());
            a.runtime.TickInventoryReload();
            const auto tick = bahamut::ipc::SteadyMillisecondsNow();
            a.channelFixture.TickPeerLiveness(tick);
            auto retry = a.Drain();
            // Liveness traffic, including idle admission hold reports, is not a retry.
            std::erase_if(retry, [](const auto& frame)
                          {
                              return bahamut::tests::harness::EnvelopeBody<bahamut::ipc::Heartbeat>(frame).has_value() ||
                                     bahamut::tests::harness::EnvelopeBody<bahamut::ipc::MapAdmissionState>(frame).has_value();
                          });
            REQUIRE(retry.size() == 3);
            CHECK(frameBytesOf(retry, std::type_identity<bahamut::ipc::SessionBeginConfirm>{}) == controlFrame);
            CHECK(frameBytesOf(retry, std::type_identity<bahamut::ipc::WorldRequestZoneChange>{}) == requestFrame);
            deliver(kMapA, frameBytesOf(retry, std::type_identity<bahamut::ipc::ClientBoundPackets>{}));
            deliver(kMapA, frameBytesOf(retry, std::type_identity<bahamut::ipc::SessionBeginConfirm>{}));
            REQUIRE(world.registry.GetZoneSession(kCharacter)->freshAirshipReload);
            REQUIRE(world.registry.GetZoneSession(kCharacter)->pendingLoginControl);
            REQUIRE(world.Drain().empty());
            // Lose the first request after binding, then retry the retained transport identity.
            a.runtime.TickInventoryReload();
            a.channelFixture.TickPeerLiveness(tick + bahamut::ipc::kIpcHeartbeatIntervalMillis);
            auto retriedRequest = a.Drain();
            std::erase_if(retriedRequest, [](const auto& frame)
                          {
                              return bahamut::tests::harness::EnvelopeBody<bahamut::ipc::Heartbeat>(frame).has_value() ||
                                     bahamut::tests::harness::EnvelopeBody<bahamut::ipc::MapAdmissionState>(frame).has_value();
                          });
            REQUIRE(retriedRequest.size() == 3);
            CHECK(frameBytesOf(retriedRequest, std::type_identity<bahamut::ipc::WorldRequestZoneChange>{}) == requestFrame);
            deliver(kMapA, frameBytesOf(retriedRequest, std::type_identity<bahamut::ipc::SessionBeginConfirm>{}));
            deliver(kMapA, frameBytesOf(retriedRequest, std::type_identity<bahamut::ipc::WorldRequestZoneChange>{}));
            const auto end = BarrierWorld::Find<bahamut::ipc::SessionEnd>(world.Drain(), kMapA);
            CHECK(end.airshipTransfer == request->airshipTransfer);
            CHECK(end.requestId == request->requestId);
            a.Pump(end);
            const auto endFrames = a.Drain();
            REQUIRE(endFrames.size() == 2);
            const auto ended = frameOf(endFrames, std::type_identity<bahamut::ipc::SessionEndConfirm>{});
            REQUIRE(ended);
            REQUIRE(ended->errorCode == 0);
            deliver(kMapA, endFrames[0]);
            // Lost EndConfirm is retried by the normal World pump after source removal.
            const auto worldTick = std::chrono::steady_clock::now() + std::chrono::seconds(2);
            world.Tick(worldTick);
            const auto repeatedEnd = BarrierWorld::Find<bahamut::ipc::SessionEnd>(world.Drain(), kMapA);
            CHECK(bahamut::ipc::ToBytes(repeatedEnd) == bahamut::ipc::ToBytes(end));
            a.Pump(repeatedEnd);
            const auto retryEndFrames = a.Drain();
            REQUIRE(retryEndFrames.size() == 2);
            deliver(kMapA, retryEndFrames[0]);
            deliver(kMapA, retryEndFrames[1]);
            terminalBegin = BarrierWorld::Find<bahamut::ipc::SessionBegin>(world.Drain(), kMapB);
            REQUIRE(terminalBegin.isLogin);
            REQUIRE(terminalBegin.airshipTransfer == request->airshipTransfer);
            // Lost destination Begin is retried without recreating a source session.
            world.Tick(worldTick + std::chrono::seconds(2));
            const auto repeatedBegin = BarrierWorld::Find<bahamut::ipc::SessionBegin>(world.Drain(), kMapB);
            CHECK(bahamut::ipc::ToBytes(repeatedBegin) == bahamut::ipc::ToBytes(terminalBegin));
            REQUIRE_FALSE(a.runtime.Sessions().Contains(kCharacter));
            REQUIRE(a.lua.hooks.empty());
            b.Pump(terminalBegin);
        }
        const auto finalFrames = b.Drain();
        REQUIRE(finalFrames.size() == 2);
        const auto finalConfirm = frameOf(finalFrames, std::type_identity<bahamut::ipc::SessionBeginConfirm>{});
        REQUIRE(finalConfirm);
        REQUIRE(finalConfirm->errorCode == 0);
        CHECK_FALSE(finalConfirm->reloadOnly);
        CHECK(finalConfirm->airshipTransfer == terminalBegin.airshipTransfer);
        CHECK_FALSE(b.runtime.Sessions().GetSession(kCharacter)->airshipPendingHeld);
        CHECK_FALSE(b.runtime.Sessions().GetSession(kCharacter)->loginReady);
        CHECK(b.lua.hooks.empty());
        const auto saved = ReadAirshipOutcomeFenced(kCharacter);
        REQUIRE(saved.Succeeded());
        REQUIRE(saved.booking);
        REQUIRE(saved.character);
        CHECK(saved.booking->state == AirshipFinancialState::Arrived);
        CHECK(saved.booking->version == pendingResult.booking->version + 2);
        CHECK(saved.booking->departureUtcMillis == pendingResult.booking->departureUtcMillis);
        CHECK(EncodeAirshipPaymentParts(saved.booking->paymentParts) == EncodeAirshipPaymentParts(pendingResult.booking->paymentParts));
        CHECK(saved.character->currentZoneId == destination);
        CHECK(saved.character->destinationZoneId == 0);
        world.Pump(kMapB, *finalConfirm);
        const auto released = world.Drain();
        const auto login    = BarrierWorld::Find<bahamut::ipc::ClientPacketRelay>(released, kMapB);
        CHECK_FALSE(world.registry.GetZoneSession(kCharacter)->pendingLoginControl);
        CHECK_FALSE(world.registry.GetZoneSession(kCharacter)->freshAirshipReload);
        const auto party = world.registry.GetPartySnapshot(kCharacter);
        REQUIRE(party);
        const auto peerKey = bahamut::net::FormatTcpPeer(world.peer);
        REQUIRE(world.pending.contains(peerKey));
        const auto& initialGroups = world.pending.at(peerKey).initializedWorldGroupIds;
        CHECK(std::find(initialGroups.begin(), initialGroups.end(), party->groupId) != initialGroups.end());
        CHECK_FALSE(world.pending.at(peerKey).waitForWorldGroupInit);
        // The independently scoped packet reply balances the initial Begin.
        deliver(kMapB, frameBytesOf(finalFrames, std::type_identity<bahamut::ipc::ClientBoundPackets>{}));
        for (const auto& frame : released)
        {
            if (const auto outcome = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::WorldError>(frame.payload))
            {
                auto&      map      = frame.ipp == BarrierWorld::Ipp(kMapA) ? a : b;
                const auto endpoint = frame.ipp == BarrierWorld::Ipp(kMapA) ? kMapA : kMapB;
                map.Pump(*outcome);
                for (const auto& reply : map.Drain())
                {
                    deliver(endpoint, reply);
                }
            }
            else if (const auto sync = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::PartySync>(frame.payload))
            {
                auto&      map      = frame.ipp == BarrierWorld::Ipp(kMapA) ? a : b;
                const auto endpoint = frame.ipp == BarrierWorld::Ipp(kMapA) ? kMapA : kMapB;
                map.Pump(*sync);
                for (const auto& reply : map.Drain())
                {
                    deliver(endpoint, reply);
                }
            }
        }
        b.Pump(login);
        CHECK(b.runtime.Sessions().GetSession(kCharacter)->loginReady);
        CHECK(std::count(b.lua.hooks.begin(), b.lua.hooks.end(), MapLuaHookKind::OnBeginLogin) == 1);
        CHECK(std::count(b.lua.hooks.begin(), b.lua.hooks.end(), MapLuaHookKind::OnLogin) == 1);
        CHECK(std::count(a.lua.hooks.begin(), a.lua.hooks.end(), MapLuaHookKind::OnBeginLogin) == 0);
        for (const auto& reply : b.Drain())
        {
            deliver(kMapB, reply);
        }
        const auto pending = world.pending.find(bahamut::net::FormatTcpPeer(world.peer));
        REQUIRE(pending != world.pending.end());
        CHECK(pending->second.pendingBurstReplies == 0);
        // The normal replay includes /_init, so its queued roster needs no additional wait.
        const auto& queuedPackets = world.pending.at(peerKey).backendClientSends;
        const auto  header        = std::find_if(queuedPackets.begin(), queuedPackets.end(), [&](const auto& packet)
                                                 {
                                             return bahamut::world::FindPartyGroupHeaderGroupId(std::span<const bahamut::protocol::SubPacket>(&packet, 1)) == party->groupId;
                                                 });
        REQUIRE(header != queuedPackets.end());
        const auto headerIndex = static_cast<std::size_t>(std::distance(queuedPackets.begin(), header));
        while (world.pending.at(peerKey).nextBackendClientSend <= headerIndex)
        {
            REQUIRE(bahamut::world::BuildPendingBackendResponse(world.peer, world.pending, &world.registry, &world.channels));
            CHECK_FALSE(world.pending.at(peerKey).waitForWorldGroupInit);
        }
        bahamut::protocol::ByteWriter groupPayload(32);
        REQUIRE(groupPayload.WriteUInt64(party->groupId));
        const std::string work = "/_init";
        REQUIRE(groupPayload.WriteBytes(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(work.data()), work.size())));
        REQUIRE(groupPayload.WriteUInt8(0));
        auto group = bahamut::protocol::MakeGameMessageSubPacket(static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::GroupWorkUpdate), kCharacter, groupPayload.Bytes());
        REQUIRE(group);
        group->header.targetId = kCharacter;
        const auto groupBase   = bahamut::protocol::MakeBasePacket(bahamut::protocol::ConnectionType::Zone, true, std::vector{ *group }, 13);
        REQUIRE(groupBase);
        const auto groupBytes = bahamut::protocol::SerializeBasePacket(*groupBase);
        REQUIRE(groupBytes);
        bahamut::world::PendingWorldClientPackets                          queued;
        std::unordered_map<std::string, bahamut::world::WorldPeerActivity> activity;
        static_cast<void>(bahamut::world::BuildWorldResponse(world.peer, *groupBytes, world.registry, world.routes, destination, world.peers, world.channels, queued, world.pending, activity, world.server));
        CHECK_FALSE(world.pending.at(peerKey).waitForWorldGroupInit);
        const auto& initialized = world.pending.at(peerKey).initializedWorldGroupIds;
        CHECK(std::find(initialized.begin(), initialized.end(), party->groupId) != initialized.end());
        for (const auto& frame : world.Drain())
        {
            const auto drain = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::MapDrainPendingSends>(frame.payload);
            REQUIRE(drain);
            REQUIRE(frame.ipp == BarrierWorld::Ipp(kMapB));
            b.Pump(*drain);
            for (const auto& reply : b.Drain())
            {
                deliver(kMapB, reply);
            }
        }
        CHECK(world.pending.at(peerKey).pendingBurstReplies == 0);
    }
}

} // namespace
