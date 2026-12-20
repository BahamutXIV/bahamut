#pragma once

#include "ipc_client.h"
#include "map_engine.h"
#include "protocol/sub_packet.h"
#include "world/ipc_server.h"
#include "zmq/dealer_endpoint.h"

#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

namespace bahamut::tests::harness
{

world::WorldBackendSessionPlan CompletePartyInvite(
    world::WorldClientSessionRegistry& registry, const ipc::GroupInviteResult& message, world::RecruitmentTime now = world::WorldPartyManager::Clock::now());

template <typename Message>
std::optional<Message> EnvelopeBody(std::span<const std::uint8_t> bytes)
{
    const auto envelope = ipc::DecodeEnvelope(bytes);
    if (envelope)
    {
        if (const auto* body = std::get_if<Message>(&envelope->message))
        {
            return *body;
        }
    }
    return std::nullopt;
}

// Runs the production pumps and the endpoint send adapter with an instance clock.
class ScopedIpcFixture
{
public:
    explicit ScopedIpcFixture(map::MapRuntime& runtime, common::IpcPolicy policy = {});
    ~ScopedIpcFixture();

    std::uint64_t                                                 now = 1000;
    const ipc::Ipp                                                mapPeer{ ipc::ParseIp("127.0.0.1").value(), 1989 };
    const ipc::Ipp                                                worldPeer{ ipc::ParseIp("127.0.0.1").value(), 54990 };
    std::shared_ptr<ipc::IpcTransport>                            worldTransport;
    std::shared_ptr<ipc::IpcTransport>                            mapTransport;
    ipc::Channel                                                  worldChannel;
    ipc::Channel                                                  mapChannel;
    world::IpcServer                                              server;
    map::IpcClient                                                client;
    ipc::DealerEndpoint                                           dealer;
    std::vector<std::vector<std::uint8_t>>                        attempts;
    std::vector<std::vector<std::uint8_t>>                        accepted;
    std::function<ipc::SendResult(std::span<const std::uint8_t>)> send;

    void                  Establish(world::WorldIpcContext& context);
    void                  Pump(world::WorldIpcContext& context);
    void                  FlushWorld();
    void                  FlushMap();
    static ipc::PeerNonce Nonce(std::uint8_t value);

private:
    zmq::context_t sockets_{ 1 };
};

class ScopedMapEndpoint
{
public:
    explicit ScopedMapEndpoint(map::MapRuntime& runtime);
    ipc::IpcScope                 Attach(std::uint32_t sessionId, std::uint64_t generation = 0, std::uint64_t attachment = 1);
    void                          Pump(const ipc::IpcScope& scope, ipc::AnyMessage message);
    std::vector<ipc::IpcEnvelope> TakePublished();
    void                          AttachExisting();
    void                          UseWorldRegistry(const world::WorldClientSessionRegistry& registry);
    std::vector<std::uint8_t>     Encode(ipc::AnyMessage message);
    bool                          Receive(std::vector<std::uint8_t> bytes);
    void                          Deliver(ipc::AnyMessage message);
    void                          PumpIncoming(std::uint64_t millis = 1000);
    void                          TickPeerLiveness(std::uint64_t millis);
    bool                          TryTakePublished(std::vector<std::uint8_t>& bytes);

    std::uint64_t     now = 1000;
    const ipc::Ipp    peer{ 1 };
    ipc::IpcTransport transport;
    ipc::Channel      channel;
    ipc::IpcPeer      peers;
    map::IpcClient    client;

private:
    map::MapRuntime&                                                 runtime_;
    const world::WorldClientSessionRegistry*                         registry_ = nullptr;
    std::map<std::pair<std::uint32_t, std::uint64_t>, ipc::IpcScope> scopes_;
    std::map<std::vector<std::uint8_t>, ipc::IpcScope>               beginScopes_;
    std::deque<std::vector<std::uint8_t>>                            published_;
};

class ScopedWorldEndpoint
{
public:
    explicit ScopedWorldEndpoint(const world::RouteTable& routes);
    ScopedWorldEndpoint(const world::RouteTable& routes, common::IpcPolicy policy);
    void                           Establish(world::WorldIpcContext& context);
    std::vector<ipc::IpcEnvelope>  TakePublished();
    static void                    BindRegistry(world::WorldClientSessionRegistry& registry, const world::RouteTable& routes);
    std::vector<std::uint8_t>      Encode(world::WorldIpcContext& context, const ipc::Ipp& peer, ipc::AnyMessage message);
    bool                           Receive(ipc::IppMessage message);
    void                           PumpIncoming(world::WorldIpcContext& context, std::uint64_t millis = 1000);
    bool                           TryTakePublished(ipc::IppMessage& message);
    world::WorldBackendSessionPlan CompleteRecruitment(world::WorldIpcContext& context, ipc::AnyMessage input, std::uint64_t millis);
    void                           PumpIncomingRetained(world::WorldIpcContext& context, std::uint64_t millis);
    void                           QueueRecruitmentWithScope(world::WorldIpcContext& context, const world::WorldRecruitmentWork& work, const ipc::IpcScope& scope);

    ipc::IpcTransport transport;
    ipc::Channel      channel;
    ipc::IpcPeer      peers;
    world::IpcServer  server;

private:
    std::vector<ipc::Ipp>       configured_;
    std::deque<ipc::IppMessage> published_;
};

// Uses the production Map pump, including retained ingress and release replay.
class RecruitmentMapEndpoint
{
public:
    explicit RecruitmentMapEndpoint(map::MapRuntime& runtime);
    void                          Queue(const ipc::IpcEnvelope& envelope);
    void                          Pump();
    std::vector<ipc::IpcEnvelope> TakePublished();

    const ipc::Ipp                     peer{ 1 };
    std::shared_ptr<ipc::IpcTransport> transport;
    ipc::Channel                       channel;
    map::IpcClient                     client;
};

class RecruitmentContentFixture
{
public:
    RecruitmentContentFixture(map::MapRuntime& runtime, std::vector<std::uint32_t> zones);
    world::WorldClientSessionPlan Admit(std::uint32_t actor, std::uint32_t zone);
    ipc::IpcScope                 Begin(std::uint32_t actor, std::uint32_t zone);
    void                          Settle();
    void                          Queue(const ipc::IpcScope& scope, ipc::AnyMessage message);
    void                          Relay(std::uint32_t actor, const protocol::SubPacket& packet);
    ipc::RecruitmentStatusCommand Acquire(std::uint32_t poster, std::uint32_t applicant, std::uint8_t roles = ipc::kRecruitmentStatusPoster, std::uint8_t expectedStatus = ipc::kRecruitmentStatusHeld);
    std::vector<ipc::IpcEnvelope> Release(const ipc::RecruitmentStatusCommand& command, map::MapEngine& engine, std::uint64_t now);
    std::vector<ipc::IpcEnvelope> TakeMap();

    world::RouteTable                                                     routes;
    world::WorldClientSessionRegistry                                     registry;
    std::unordered_map<std::string, std::uint32_t>                        sessions;
    std::unordered_map<std::string, world::WorldPeerChannel>              channels;
    std::unordered_map<std::string, world::DeferredBackendClientResponse> pending;
    world::WorldIpcContext                                                context;
    ScopedIpcFixture                                                      endpoint;

private:
    std::uint64_t nextOperation_ = 1;
};

} // namespace bahamut::tests::harness
