#include "harness/scoped_ipc_fixture.h"
#include "map_runtime.h"
#include "map_runtime_movement.h"
#include "protocol/opcodes.h"
#include "zone/zone_record.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <type_traits>
#include <utility>

namespace bahamut::world
{

struct WorldIpcServerTestAccess
{
    static void ObservePlans(IpcServer& server, std::function<void(const WorldBackendSessionPlan&)> observer)
    {
        server.backendPlanObserver_ = std::move(observer);
    }

    static void QueueRecruitmentWithScope(IpcServer& server, WorldIpcContext& context, const WorldRecruitmentWork& work, const bahamut::ipc::IpcScope& scope)
    {
        auto*       previousContext = server.context_;
        const auto* previousScope   = server.dispatchScope_;
        server.context_             = &context;
        server.dispatchScope_       = &scope;
        server.QueueRecruitmentDecision(work);
        server.dispatchScope_ = previousScope;
        server.context_       = previousContext;
    }
};

} // namespace bahamut::world

namespace bahamut::tests::harness
{
namespace
{

crypto::IpcNonceGenerator Nonces(std::uint8_t first)
{
    return crypto::IpcNonceGenerator([value = first](std::span<std::uint8_t> bytes) mutable
                                     {
                                         std::fill(bytes.begin(), bytes.end(), 0);
                                         bytes.front() = value++;
                                         return true;
                                     });
}

crypto::IpcNonceGenerator AssociationNonce()
{
    return crypto::IpcNonceGenerator([](std::span<std::uint8_t> bytes)
                                     {
                                         std::fill(bytes.begin(), bytes.end(), 0);
                                         bytes.front() = 3;
                                         return true;
                                     });
}

std::vector<ipc::Ipp> RoutePeers(const world::RouteTable& routes)
{
    std::vector<ipc::Ipp> peers;
    for (const auto& server : routes.ZoneServers())
    {
        const auto& endpoint = server.Endpoint();
        if (const auto ip = ipc::ParseIp(endpoint.serverIp))
        {
            peers.emplace_back(*ip, endpoint.serverPort);
        }
    }
    return peers;
}

std::shared_ptr<ipc::IpcTransport> ConfiguredTransport(common::IpcPolicy policy, bool router, const ipc::Ipp& peer, ipc::IpcTransport::Clock clock)
{
    auto transport = std::make_shared<ipc::IpcTransport>(policy, router, nullptr, std::move(clock));
    REQUIRE(transport->ConfigurePeer(peer));
    return transport;
}

} // namespace

ipc::PeerNonce ScopedIpcFixture::Nonce(std::uint8_t value)
{
    ipc::PeerNonce nonce{};
    nonce.front() = value;
    return nonce;
}

ScopedIpcFixture::ScopedIpcFixture(map::MapRuntime& runtime, common::IpcPolicy policy)
: worldTransport(ConfiguredTransport(policy, true, mapPeer, [this]
                                     {
                                         return now;
                                     }))
, mapTransport(ConfiguredTransport(policy, false, worldPeer, [this]
                                   {
                                       return now;
                                   }))
, worldChannel(*worldTransport)
, mapChannel(*mapTransport)
, server(worldChannel, Nonces(3))
, client(runtime, mapChannel, Nonces(2))
, dealer("inproc://scoped-ipc-fixture", mapPeer.RawIpp(), worldPeer, mapTransport)
{
    dealer.SetSendOperation([this](const ipc::Ipp&, std::span<const std::uint8_t> bytes)
                            {
                                attempts.emplace_back(bytes.begin(), bytes.end());
                                const auto result = send ? send(bytes) : ipc::SendResult::Accepted;
                                if (result == ipc::SendResult::Accepted)
                                {
                                    accepted.emplace_back(bytes.begin(), bytes.end());
                                    REQUIRE(worldTransport->Receive(mapPeer, bytes));
                                }
                                return result;
                            });
    REQUIRE(dealer.Open(sockets_));
}

ScopedIpcFixture::~ScopedIpcFixture()
{
    dealer.Close();
}

void ScopedIpcFixture::FlushWorld()
{
    static_cast<void>(worldTransport->FlushOutbound(now, [this](const ipc::Ipp& peer, std::span<const std::uint8_t> bytes)
                                                    {
                                                        REQUIRE(peer == mapPeer);
                                                        REQUIRE(mapTransport->Receive(worldPeer, bytes));
                                                        return ipc::SendResult::Accepted;
                                                    }));
}

void ScopedIpcFixture::FlushMap()
{
    dealer.FlushOutbound(now);
}

void ScopedIpcFixture::Pump(world::WorldIpcContext& context)
{
    server.PumpIncoming(context, now, [](const std::string&)
                        {
                        });
    client.PumpIncoming(now);
}

void ScopedIpcFixture::Establish(world::WorldIpcContext& context)
{
    client.PumpIncoming(now);
    FlushMap();
    server.PumpIncoming(context, now, [](const std::string&)
                        {
                        });
    FlushWorld();
    client.PumpIncoming(now);
    FlushMap();
    server.PumpIncoming(context, now, [](const std::string&)
                        {
                        });
    FlushWorld();
    Pump(context);
    REQUIRE(context.registry.CaptureIpcPeerScope({ mapPeer.IpString(), mapPeer.Port() }).peerIncarnation == Nonce(3));
    FlushWorld();
    client.PumpIncoming(now);
    FlushMap();
    server.PumpIncoming(context, now, [](const std::string&)
                        {
                        });
    attempts.clear();
    accepted.clear();
}

ScopedMapEndpoint::ScopedMapEndpoint(map::MapRuntime& runtime)
: transport({}, false, nullptr, [this]
            {
                return now;
            })
, channel(transport)
, peers(ipc::IpcPeer::Role::Map, channel, std::vector{ peer }, Nonces(2))
, client(runtime, channel)
, runtime_(runtime)
{
    REQUIRE(transport.ConfigurePeer(peer));
    REQUIRE(peers.Start(peer, now));
    REQUIRE(peers.ProcessBootstrap(peer, { { ipc::MessageScope::Bootstrap }, ipc::PeerChallenge{ ScopedIpcFixture::Nonce(2), ScopedIpcFixture::Nonce(3) } }, now));
    REQUIRE(peers.ProcessBootstrap(peer, { { ipc::MessageScope::Bootstrap }, ipc::PeerEstablished{ ScopedIpcFixture::Nonce(2), ScopedIpcFixture::Nonce(3) } }, now));
    REQUIRE(client.BindAssociation(peers, peer));
}

ipc::IpcScope ScopedMapEndpoint::Attach(std::uint32_t sessionId, std::uint64_t generation, std::uint64_t attachment)
{
    auto* session = runtime_.Sessions().GetSession(sessionId);
    REQUIRE(session != nullptr);
    if (generation == 0)
    {
        generation = session->worldRegistrationGeneration != 0 ? session->worldRegistrationGeneration : session->registrationGeneration;
    }
    session->worldRegistrationGeneration = generation;
    const ipc::IpcScope scope{ ipc::MessageScope::Session, sessionId, generation, attachment, ScopedIpcFixture::Nonce(3) };
    REQUIRE(client.BindSession(scope));
    scopes_.insert_or_assign({ sessionId, generation }, scope);
    return scope;
}

void ScopedMapEndpoint::AttachExisting()
{
    for (const auto id : runtime_.Sessions().SessionIds())
    {
        static_cast<void>(Attach(id));
    }
}

void ScopedMapEndpoint::UseWorldRegistry(const world::WorldClientSessionRegistry& registry)
{
    registry_ = &registry;
}

std::vector<std::uint8_t> ScopedMapEndpoint::Encode(ipc::AnyMessage message)
{
    ipc::IpcScope scope{ ipc::MessageScope::Peer, 0, 0, 0, ScopedIpcFixture::Nonce(3) };
    std::visit([&]<typename Message>(const Message& body)
               {
                   if (ipc::ScopeOf(ipc::kMessageTypeV<Message>) != ipc::MessageScope::Session)
                   {
                       return;
                   }
                   if constexpr (requires { body.sessionId; })
                   {
                       std::uint64_t generation = 1;
                       if (const auto* session = runtime_.Sessions().GetSession(body.sessionId))
                       {
                           generation = session->worldRegistrationGeneration;
                       }
                       if constexpr (requires { body.worldRegistrationGeneration; })
                       {
                           generation = body.worldRegistrationGeneration;
                       }
                       REQUIRE(generation != 0);
                       const auto key = std::pair{ body.sessionId, generation };
                       if (registry_ && (std::is_same_v<Message, ipc::SessionBegin> ||
                                         (!runtime_.Sessions().Contains(body.sessionId) && !scopes_.contains(key))))
                       {
                           scope = registry_->CaptureIpcScope(body.sessionId);
                           if (const auto* retiring = registry_->GetRetiringMapOwner(body.sessionId);
                               retiring && retiring->registrationGeneration == generation)
                           {
                               scope = retiring->attachmentScope;
                           }
                           if (scope.kind == ipc::MessageScope::Session && scope.worldRegistrationGeneration == generation)
                           {
                               scopes_.insert_or_assign(key, scope);
                           }
                           else
                           {
                               const auto found = scopes_.try_emplace(key, ipc::IpcScope{ ipc::MessageScope::Session, body.sessionId, generation, 1, ScopedIpcFixture::Nonce(3) }).first;
                               scope            = found->second;
                           }
                       }
                       else
                       {
                           const auto found = scopes_.try_emplace(key, ipc::IpcScope{ ipc::MessageScope::Session, body.sessionId, generation, 1, ScopedIpcFixture::Nonce(3) }).first;
                           scope            = found->second;
                       }
                   }
               },
               message);
    if (const auto* begin = std::get_if<ipc::SessionBegin>(&message))
    {
        scope = beginScopes_.try_emplace(ipc::ToBytes(*begin), scope).first->second;
    }
    if (const auto* result = std::get_if<ipc::WorldError>(&message))
    {
        const auto captured = runtime_.Movement().CaptureZoneRequestResultScope(*result);
        if (captured.kind == ipc::MessageScope::Session)
        {
            scope = captured;
        }
    }
    const auto encoded = ipc::EncodeEnvelope(scope, message);
    REQUIRE(encoded);
    return *encoded;
}

bool ScopedMapEndpoint::Receive(std::vector<std::uint8_t> bytes)
{
    return transport.Receive(peer, bytes);
}

void ScopedMapEndpoint::Deliver(ipc::AnyMessage message)
{
    REQUIRE(Receive(Encode(std::move(message))));
    PumpIncoming(now);
}

void ScopedMapEndpoint::PumpIncoming(std::uint64_t millis)
{
    now = millis;
    ipc::Ipp         source;
    ipc::IpcEnvelope envelope;
    while (channel.TryReceive(source, envelope))
    {
        static_cast<void>(client.ProcessValidatedEnvelope(peers, source, envelope, now, [this](const auto& from, const auto& received)
                                                          {
                                                              return client.DispatchScopedEnvelope(from, received);
                                                          }));
    }
}

void ScopedMapEndpoint::TickPeerLiveness(std::uint64_t millis)
{
    now = millis;
    client.CheckAssociationTimeout(peers, now);
    if (const auto fault = peers.Closure(peer))
    {
        static_cast<void>(client.CloseAssociation(peers, *fault));
    }
    client.TickPeerLiveness(now);
}

bool ScopedMapEndpoint::TryTakePublished(std::vector<std::uint8_t>& bytes)
{
    if (published_.empty())
    {
        static_cast<void>(transport.FlushOutbound(now, [&](const auto&, std::span<const std::uint8_t> frame)
                                                  {
                                                      const auto decoded = ipc::DecodeEnvelope(frame);
                                                      REQUIRE(decoded);
                                                      if (decoded->scope.kind != ipc::MessageScope::Bootstrap)
                                                      {
                                                          published_.emplace_back(frame.begin(), frame.end());
                                                      }
                                                      return ipc::SendResult::Accepted;
                                                  }));
    }
    if (published_.empty())
    {
        return false;
    }
    bytes = std::move(published_.front());
    published_.pop_front();
    return true;
}

void ScopedMapEndpoint::Pump(const ipc::IpcScope& scope, ipc::AnyMessage message)
{
    REQUIRE(client.ProcessValidatedEnvelope(peers, peer, { scope, std::move(message) }, now, [this](const auto& source, const auto& envelope)
                                            {
                                                return client.DispatchScopedEnvelope(source, envelope);
                                            }));
}

std::vector<ipc::IpcEnvelope> ScopedMapEndpoint::TakePublished()
{
    std::vector<ipc::IpcEnvelope> result;
    while (!published_.empty())
    {
        const auto envelope = ipc::DecodeEnvelope(published_.front());
        REQUIRE(envelope);
        result.push_back(*envelope);
        published_.pop_front();
    }
    static_cast<void>(transport.FlushOutbound(now, [&](const auto&, std::span<const std::uint8_t> bytes)
                                              {
                                                  const auto envelope = ipc::DecodeEnvelope(bytes);
                                                  REQUIRE(envelope);
                                                  if (envelope->scope.kind != ipc::MessageScope::Bootstrap)
                                                  {
                                                      result.push_back(*envelope);
                                                  }
                                                  return ipc::SendResult::Accepted;
                                              }));
    return result;
}

ScopedWorldEndpoint::ScopedWorldEndpoint(const world::RouteTable& routes)
: transport({}, true, nullptr, []
            {
                return std::uint64_t{ 1000 };
            })
, channel(transport)
, peers(ipc::IpcPeer::Role::World, channel, RoutePeers(routes), AssociationNonce())
, server(channel)
, configured_(RoutePeers(routes))
{
    for (const auto& peer : configured_)
    {
        REQUIRE(transport.ConfigurePeer(peer));
    }
}

ScopedWorldEndpoint::ScopedWorldEndpoint(const world::RouteTable& routes, common::IpcPolicy policy)
: transport(policy, true, nullptr, []
            {
                return std::uint64_t{ 1000 };
            })
, channel(transport)
, peers(ipc::IpcPeer::Role::World, channel, RoutePeers(routes), AssociationNonce())
, server(channel)
, configured_(RoutePeers(routes))
{
    for (const auto& peer : configured_)
    {
        REQUIRE(transport.ConfigurePeer(peer));
    }
}

void ScopedWorldEndpoint::BindRegistry(world::WorldClientSessionRegistry& registry, const world::RouteTable& routes)
{
    for (const auto& peer : RoutePeers(routes))
    {
        const ZoneEndpoint endpoint{ peer.IpString(), peer.Port() };
        if (registry.CaptureIpcPeerScope(endpoint).kind != ipc::MessageScope::Peer)
        {
            registry.BindIpcAssociation(endpoint, ScopedIpcFixture::Nonce(3));
        }
    }
}

void ScopedWorldEndpoint::Establish(world::WorldIpcContext& context)
{
    for (const auto& peer : configured_)
    {
        const auto nonce = ScopedIpcFixture::Nonce(3);
        REQUIRE(peers.ProcessBootstrap(peer, { { ipc::MessageScope::Bootstrap }, ipc::PeerHello{ ScopedIpcFixture::Nonce(2) } }, 1000));
        REQUIRE(peers.ProcessBootstrap(peer, { { ipc::MessageScope::Bootstrap }, ipc::PeerReady{ ScopedIpcFixture::Nonce(2), nonce } }, 1000));
        static_cast<void>(transport.FlushOutbound(1000, [](const auto&, auto)
                                                  {
                                                      return ipc::SendResult::Accepted;
                                                  }));
        peers.Tick(1000);
        REQUIRE(server.BindAssociation(peers, peer));
        context.registry.BindIpcAssociation({ peer.IpString(), peer.Port() }, nonce);
        for (const auto id : context.registry.SessionIdsRoutedTo({ peer.IpString(), peer.Port() }))
        {
            const auto scope = context.registry.CaptureIpcScope(id);
            if (scope.kind == ipc::MessageScope::Session)
            {
                REQUIRE(server.BindSession(peer, scope));
            }
        }
    }
}

std::vector<std::uint8_t> ScopedWorldEndpoint::Encode(world::WorldIpcContext& context, const ipc::Ipp& peer, ipc::AnyMessage message)
{
    const ZoneEndpoint endpoint{ peer.IpString(), peer.Port() };
    auto               scope = context.registry.CaptureIpcPeerScope(endpoint);
    if (scope.kind != ipc::MessageScope::Peer)
    {
        scope = { ipc::MessageScope::Peer, 0, 0, 0, ScopedIpcFixture::Nonce(3) };
    }
    std::visit([&]<typename Message>(const Message& body)
               {
                   if (ipc::ScopeOf(ipc::kMessageTypeV<Message>) != ipc::MessageScope::Session)
                   {
                       return;
                   }
                   if constexpr (requires { body.sessionId; })
                   {
                       scope = context.registry.CaptureIpcScope(body.sessionId);
                       if (const auto* retiring = context.registry.GetRetiringMapOwner(body.sessionId);
                           retiring && retiring->currentRoute == endpoint)
                       {
                           scope = retiring->attachmentScope;
                       }
                       if (scope.kind != ipc::MessageScope::Session)
                       {
                           scope = { ipc::MessageScope::Session, body.sessionId, 1, 1, ScopedIpcFixture::Nonce(3) };
                       }
                       if constexpr (requires { body.worldRegistrationGeneration; })
                       {
                           if (body.worldRegistrationGeneration != 0)
                           {
                               scope.worldRegistrationGeneration = body.worldRegistrationGeneration;
                           }
                       }
                       if constexpr (std::is_same_v<Message, ipc::WorldRequestZoneChange>)
                       {
                           for (const auto* owner : { context.registry.GetZoneSession(body.sessionId), context.registry.GetRetiringMapOwner(body.sessionId) })
                           {
                               if (!owner)
                               {
                                   continue;
                               }
                               const auto matches = [&](const auto& request)
                               {
                                   return ipc::ToBytes(request) == ipc::ToBytes(body);
                               };
                               if (owner->zoneRequestSource == endpoint &&
                                   ((owner->pendingZoneRequest && matches(*owner->pendingZoneRequest)) ||
                                    (owner->arrivingZoneRequest && matches(*owner->arrivingZoneRequest))))
                               {
                                   scope = owner->zoneRequestSourceScope;
                               }
                               for (const auto& terminal : owner->terminalZoneRequests)
                               {
                                   if (terminal.source == endpoint && matches(terminal.request))
                                   {
                                       scope = terminal.scope;
                                   }
                               }
                           }
                       }
                       if (const auto* owner = context.registry.GetIpcSessionOwner(scope, true);
                           owner && owner->currentRoute == endpoint)
                       {
                           REQUIRE(server.BindSession(peer, scope));
                       }
                   }
               },
               message);
    const auto encoded = ipc::EncodeEnvelope(scope, message);
    REQUIRE(encoded);
    return *encoded;
}

bool ScopedWorldEndpoint::Receive(ipc::IppMessage message)
{
    return transport.Receive(message.ipp, message.payload);
}

void ScopedWorldEndpoint::PumpIncoming(world::WorldIpcContext& context, std::uint64_t millis)
{
    server.TickScopedOwners(context, millis);
    ipc::Ipp         source;
    ipc::IpcEnvelope envelope;
    while (channel.TryReceive(source, envelope))
    {
        static_cast<void>(server.ProcessValidatedEnvelope(context, peers, source, envelope, millis, [this](const auto& from, const auto& received)
                                                          {
                                                              return server.DispatchScopedEnvelope(from, received);
                                                          }));
    }
    server.TickScopedOwners(context, millis);
}

bool ScopedWorldEndpoint::TryTakePublished(ipc::IppMessage& message)
{
    if (published_.empty())
    {
        static_cast<void>(transport.FlushOutbound(1000, [&](const auto& peer, std::span<const std::uint8_t> bytes)
                                                  {
                                                      const auto decoded = ipc::DecodeEnvelope(bytes);
                                                      REQUIRE(decoded);
                                                      if (decoded->scope.kind != ipc::MessageScope::Bootstrap)
                                                      {
                                                          published_.push_back({ peer, { bytes.begin(), bytes.end() } });
                                                      }
                                                      return ipc::SendResult::Accepted;
                                                  }));
    }
    if (published_.empty())
    {
        return false;
    }
    message = std::move(published_.front());
    published_.pop_front();
    return true;
}

std::vector<ipc::IpcEnvelope> ScopedWorldEndpoint::TakePublished()
{
    std::vector<ipc::IpcEnvelope> result;
    static_cast<void>(transport.FlushOutbound(1000, [&](const auto&, std::span<const std::uint8_t> bytes)
                                              {
                                                  const auto envelope = ipc::DecodeEnvelope(bytes);
                                                  REQUIRE(envelope);
                                                  result.push_back(*envelope);
                                                  return ipc::SendResult::Accepted;
                                              }));
    return result;
}

void ScopedWorldEndpoint::PumpIncomingRetained(world::WorldIpcContext& context, std::uint64_t millis)
{
    server.TickScopedOwners(context, millis);
    ipc::Ipp                 source;
    ipc::IpcEnvelope         envelope;
    ipc::IncomingReservation reservation;
    while (channel.TryReceive(source, envelope, reservation))
    {
        static_cast<void>(server.ProcessValidatedEnvelope(context, peers, source, envelope, millis, [this](const auto& from, const auto& received)
                                                          {
                                                              return server.DispatchScopedEnvelope(from, received);
                                                          },
                                                          std::move(reservation)));
    }
    server.TickScopedOwners(context, millis);
}

void ScopedWorldEndpoint::QueueRecruitmentWithScope(world::WorldIpcContext& context, const world::WorldRecruitmentWork& work, const ipc::IpcScope& scope)
{
    world::WorldIpcServerTestAccess::QueueRecruitmentWithScope(server, context, work, scope);
}

world::WorldBackendSessionPlan CompletePartyInvite(
    world::WorldClientSessionRegistry& registry, const ipc::GroupInviteResult& message, world::RecruitmentTime now)
{
    const auto staged = registry.ApplyBackendGroupInviteResult(message);
    if (!staged.recruitmentWork)
    {
        return staged;
    }
    REQUIRE(staged.recruitmentWork->partyInvite);
    std::vector<ServerZoneRecord> records;
    const auto                    relation = *staged.recruitmentWork->partyInvite;
    for (const auto actor : { relation.inviterActorId, relation.inviteeActorId })
    {
        const auto* session = registry.GetZoneSession(actor);
        REQUIRE(session);
        REQUIRE(session->currentRoute);
        if (std::none_of(records.begin(), records.end(), [&](const auto& record)
                         {
                             return record.id == session->currentZoneId;
                         }))
        {
            records.push_back({ session->currentZoneId, *session->currentRoute });
        }
    }
    const auto built = world::BuildRouteTable(records);
    REQUIRE(built.table);
    ScopedWorldEndpoint                                                   endpoint(*built.table);
    std::unordered_map<std::string, std::uint32_t>                        sessions;
    std::unordered_map<std::string, world::WorldPeerChannel>              channels;
    std::unordered_map<std::string, world::DeferredBackendClientResponse> pending;
    world::WorldIpcContext                                                context{ registry, *built.table, sessions, channels, pending };
    endpoint.Establish(context);
    const auto millis = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count());
    for (const auto actor : { relation.inviterActorId, relation.inviteeActorId })
    {
        const auto* session = registry.GetZoneSession(actor);
        const auto  key     = std::to_string(actor);
        sessions[key]       = actor;
        channels[key]       = { world::WorldClientChannel::Zone, actor };
        const ipc::Ipp peer{ ipc::ParseIp(session->currentRoute->serverIp).value(), session->currentRoute->serverPort };
        REQUIRE(endpoint.Receive({ peer, endpoint.Encode(context, peer, ipc::SessionBeginConfirm{ actor, 0 }) }));
    }
    endpoint.PumpIncomingRetained(context, millis);
    static_cast<void>(endpoint.TakePublished());
    pending.clear();
    return endpoint.CompleteRecruitment(context, message, millis);
}

world::WorldBackendSessionPlan ScopedWorldEndpoint::CompleteRecruitment(world::WorldIpcContext& context, ipc::AnyMessage input, std::uint64_t millis)
{
    world::WorldBackendSessionPlan result;
    world::WorldIpcServerTestAccess::ObservePlans(server, [&](const auto& plan)
                                                  {
                                                      result.sessionId = plan.sessionId;
                                                      result.action    = plan.action;
                                                      if (plan.error != world::WorldBackendSessionError::None)
                                                      {
                                                          result.error = plan.error;
                                                      }
                                                      if (plan.backendSend)
                                                      {
                                                          result.backendSends.push_back(*plan.backendSend);
                                                      }
                                                      result.backendSends.insert(result.backendSends.end(), plan.backendSends.begin(), plan.backendSends.end());
                                                      result.clientPacketSends.insert(result.clientPacketSends.end(), plan.clientPacketSends.begin(), plan.clientPacketSends.end());
                                                  });

    struct ResetObserver
    {
        world::IpcServer& server;

        ~ResetObserver()
        {
            world::WorldIpcServerTestAccess::ObservePlans(server, {});
        }
    } reset{ server };

    const auto  sessionId = std::visit([](const auto& body) -> std::uint32_t
                                       {
                                          if constexpr (requires { body.sessionId; })
                                          {
                                              return body.sessionId;
                                          }
                                          else
                                          {
                                              return 0;
                                          }
                                       },
                                       input);
    const auto* owner     = context.registry.GetZoneSession(sessionId);
    REQUIRE(owner != nullptr);
    REQUIRE(owner->currentRoute);
    const ipc::Ipp peer{ ipc::ParseIp(owner->currentRoute->serverIp).value(), owner->currentRoute->serverPort };
    REQUIRE(Receive({ peer, Encode(context, peer, std::move(input)) }));
    PumpIncomingRetained(context, millis);
    for (std::size_t turn = 0; turn < 16; ++turn)
    {
        bool            replied = false;
        ipc::IppMessage published;
        while (TryTakePublished(published))
        {
            const auto envelope = ipc::DecodeEnvelope(published.payload);
            REQUIRE(envelope);
            const auto* command = std::get_if<ipc::RecruitmentStatusCommand>(&envelope->message);
            if (!command)
            {
                continue;
            }
            ipc::RecruitmentStatusResult reply{
                command->operationId, command->stage, command->listingKey, command->targetRoles, command->poster, command->applicant
            };
            reply.status = command->phase == ipc::kRecruitmentStatusAcquire ? ipc::kRecruitmentStatusHeld : ipc::kRecruitmentStatusReleased;
            if (reply.status == ipc::kRecruitmentStatusHeld)
            {
                reply.posterLocalGeneration    = (command->targetRoles & ipc::kRecruitmentStatusPoster) != 0 ? 1 : 0;
                reply.applicantLocalGeneration = (command->targetRoles & ipc::kRecruitmentStatusApplicant) != 0 ? 1 : 0;
            }
            const auto bytes = ipc::EncodeEnvelope(envelope->scope, reply);
            REQUIRE(bytes);
            REQUIRE(Receive({ published.ipp, *bytes }));
            replied = true;
        }
        PumpIncomingRetained(context, millis);
        if (!replied)
        {
            return result;
        }
    }
    FAIL("recruitment scripted peers did not settle");
    return result;
}

RecruitmentMapEndpoint::RecruitmentMapEndpoint(map::MapRuntime& runtime)
: transport(ConfiguredTransport({}, false, peer, []
                                {
                                    return std::uint64_t{ 1000 };
                                }))
, channel(*transport)
, client(runtime, channel, Nonces(2))
{
    client.PumpIncoming(1000);
    static_cast<void>(TakePublished());
    Queue({ { ipc::MessageScope::Bootstrap }, ipc::PeerChallenge{ ScopedIpcFixture::Nonce(2), ScopedIpcFixture::Nonce(3) } });
    Pump();
    static_cast<void>(TakePublished());
    Queue({ { ipc::MessageScope::Bootstrap }, ipc::PeerEstablished{ ScopedIpcFixture::Nonce(2), ScopedIpcFixture::Nonce(3) } });
    Pump();
    static_cast<void>(TakePublished());
}

void RecruitmentMapEndpoint::Queue(const ipc::IpcEnvelope& envelope)
{
    const auto bytes = ipc::EncodeEnvelope(envelope.scope, envelope.message);
    REQUIRE(bytes);
    REQUIRE(transport->Receive(peer, *bytes));
}

void RecruitmentMapEndpoint::Pump()
{
    client.PumpIncoming(1000);
}

std::vector<ipc::IpcEnvelope> RecruitmentMapEndpoint::TakePublished()
{
    std::vector<ipc::IpcEnvelope> result;
    static_cast<void>(transport->FlushOutbound(1000, [&](const auto&, std::span<const std::uint8_t> bytes)
                                               {
                                                   const auto envelope = ipc::DecodeEnvelope(bytes);
                                                   REQUIRE(envelope);
                                                   if (envelope->scope.kind != ipc::MessageScope::Bootstrap && !std::holds_alternative<ipc::Heartbeat>(envelope->message))
                                                   {
                                                       result.push_back(*envelope);
                                                   }
                                                   return ipc::SendResult::Accepted;
                                               }));
    return result;
}

RecruitmentContentFixture::RecruitmentContentFixture(map::MapRuntime& runtime, std::vector<std::uint32_t> zones)
: routes([&]()
         {
             std::vector<ServerZoneRecord> records;
             for (const auto zone : zones)
             {
                 records.push_back({ zone, ZoneEndpoint{ "127.0.0.1", 1989 } });
             }
             const auto built = world::BuildRouteTable(records);
             REQUIRE(built.table);
             return *built.table;
         }())
, context{ registry, routes, sessions, channels, pending }
, endpoint(runtime)
{
    endpoint.Establish(context);
}

world::WorldClientSessionPlan RecruitmentContentFixture::Admit(std::uint32_t actor, std::uint32_t zone)
{
    std::vector<std::uint8_t> payload(0x20, 0);
    auto                      digits = std::to_string(actor);
    digits.insert(digits.begin(), 12 - digits.size(), '0');
    std::copy(digits.begin(), digits.end(), payload.begin() + 4);
    const auto sessionFrame = protocol::MakeDirectSubPacket(static_cast<std::uint16_t>(protocol::ClientSubPacketType::SessionId), 0, payload);
    REQUIRE(sessionFrame);
    auto admitted = registry.ApplySessionId(*sessionFrame, protocol::ConnectionType::Zone, zone, routes);
    REQUIRE(admitted.Succeeded());
    const auto key = std::to_string(actor);
    sessions[key]  = actor;
    channels[key]  = { world::WorldClientChannel::Zone, actor, admitted.admissionCredential, admitted.connectionGeneration };
    return admitted;
}

ipc::IpcScope RecruitmentContentFixture::Begin(std::uint32_t actor, std::uint32_t zone)
{
    const auto admitted = Admit(actor, zone);
    REQUIRE(admitted.backendSend);
    REQUIRE(std::holds_alternative<ipc::SessionBegin>(admitted.backendSend->message));
    static_cast<void>(endpoint.server.DispatchScopedBackendSends(context, std::vector<world::BackendSend>{ *admitted.backendSend }));
    Settle();
    const auto scope = registry.CaptureIpcScope(actor);
    REQUIRE(scope.kind == ipc::MessageScope::Session);
    static_cast<void>(TakeMap());
    return scope;
}

void RecruitmentContentFixture::Settle()
{
    for (unsigned turn = 0; turn < 16; ++turn)
    {
        endpoint.FlushWorld();
        endpoint.client.PumpIncoming(endpoint.now);
        endpoint.FlushMap();
        endpoint.server.PumpIncoming(context, endpoint.now, [](const std::string&)
                                     {
                                     });
        if (endpoint.worldTransport->Usage(endpoint.mapPeer, false).messages == 0 &&
            endpoint.mapTransport->Usage(endpoint.worldPeer, false).messages == 0)
        {
            return;
        }
    }
    FAIL("content admission did not settle");
}

void RecruitmentContentFixture::Queue(const ipc::IpcScope& scope, ipc::AnyMessage message)
{
    REQUIRE(endpoint.worldChannel.Publish(endpoint.mapPeer, { scope, std::move(message) }) == ipc::PublicationResult::Queued);
    endpoint.FlushWorld();
    endpoint.client.PumpIncoming(endpoint.now);
}

void RecruitmentContentFixture::Relay(std::uint32_t actor, const protocol::SubPacket& packet)
{
    const auto bytes = protocol::SerializeSubPacket(packet);
    REQUIRE(bytes);
    Queue(registry.CaptureIpcScope(actor), ipc::ClientPacketRelay{ actor, *bytes, false });
}

std::vector<ipc::IpcEnvelope> RecruitmentContentFixture::TakeMap()
{
    endpoint.FlushMap();
    std::vector<ipc::IpcEnvelope> result;
    for (const auto& bytes : endpoint.accepted)
    {
        const auto envelope = ipc::DecodeEnvelope(bytes);
        REQUIRE(envelope);
        if (envelope->scope.kind != ipc::MessageScope::Bootstrap && !std::holds_alternative<ipc::Heartbeat>(envelope->message))
        {
            result.push_back(*envelope);
        }
    }
    endpoint.accepted.clear();
    return result;
}

ipc::RecruitmentStatusCommand RecruitmentContentFixture::Acquire(std::uint32_t poster, std::uint32_t applicant, std::uint8_t roles, std::uint8_t expectedStatus)
{
    const auto binding = [&](std::uint32_t actor)
    {
        const auto scope = registry.CaptureIpcScope(actor);
        REQUIRE(scope.kind == ipc::MessageScope::Session);
        return ipc::RecruitmentStatusBinding{ actor, scope.worldRegistrationGeneration, scope.attachmentGeneration };
    };
    ipc::RecruitmentStatusCommand command{ nextOperation_++, ipc::kRecruitmentStatusAcceptance, 7, roles, binding(poster), binding(applicant), ipc::kRecruitmentStatusAcquire };
    Queue(registry.CaptureIpcPeerScope({ endpoint.mapPeer.IpString(), endpoint.mapPeer.Port() }), command);
    const auto replies = TakeMap();
    REQUIRE(replies.size() == 1);
    const auto* result = std::get_if<ipc::RecruitmentStatusResult>(&replies.front().message);
    REQUIRE(result);
    REQUIRE(result->status == expectedStatus);
    CHECK(result->restrictedRoles == (expectedStatus == ipc::kRecruitmentStatusRestricted ? roles : 0));
    REQUIRE(endpoint.client.GameplayHeld() == (expectedStatus == ipc::kRecruitmentStatusHeld));
    return command;
}

std::vector<ipc::IpcEnvelope> RecruitmentContentFixture::Release(const ipc::RecruitmentStatusCommand& command, map::MapEngine& engine, std::uint64_t now)
{
    auto release  = command;
    release.phase = ipc::kRecruitmentStatusRelease;
    Queue(registry.CaptureIpcPeerScope({ endpoint.mapPeer.IpString(), endpoint.mapPeer.Port() }), release);
    REQUIRE(endpoint.client.GameplayResuming());
    static_cast<void>(engine.ResumeGameplayTurn(now, endpoint.client));
    REQUIRE_FALSE(endpoint.client.GameplayHeld());
    const auto replies = TakeMap();
    REQUIRE_FALSE(replies.empty());
    const auto* result = std::get_if<ipc::RecruitmentStatusResult>(&replies.back().message);
    REQUIRE(result);
    CHECK(result->operationId == command.operationId);
    CHECK(result->status == ipc::kRecruitmentStatusReleased);
    return replies;
}

} // namespace bahamut::tests::harness
