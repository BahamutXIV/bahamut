#include "world_engine.h"

#include "application.h"
#include "client_session.h"
#include "deferred_backend_response.h"
#include "env.h"
#include "http_server.h"
#include "ipc/ipc_liveness.h"
#include "ipc_server.h"
#include "ipp.h"
#include "listener_handlers.h"
#include "log/log.h"
#include "net/base_packet_frame.h"
#include "net/tcp_listener.h"
#include "route/character_zone.h"
#include "route/route_table.h"
#include "service/ipc_endpoint.h"
#include "service_init.h"
#include "settings.h"
#include "world_peer.h"
#include "zmq/channel.h"
#include "zmq/zmq_service.h"

#include <algorithm>
#include <chrono>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace bahamut::world
{
namespace
{

inline constexpr std::size_t kWorldReadByteLimit          = 4096;
inline constexpr std::size_t kWorldUnlimitedFollowUpReads = 0;
// Base packet size is uint16_t, so one frame cannot exceed this buffer.
inline constexpr std::size_t kWorldFrameBufferByteLimit = 0x10000;

inline constexpr std::chrono::milliseconds kReactorPollInterval{ 25 };

// Map queues tick output (combat results, mob movement, status) per session and only
// releases it on a drain. A client standing still in combat sends nothing for seconds,
// so world drains every zoned session on this cadence instead of waiting for its next
// packet.
inline constexpr std::chrono::milliseconds kPendingSendDrainInterval{ 100 };

inline constexpr std::chrono::seconds kSessionSweepInterval{ 5 };

// The session, address and zone status routes may lag live state by up to this
// long; that window is the freshness contract.
inline constexpr std::chrono::seconds kWorldStatusCacheTtl{ 1 };

// Zone handed to the packet processor when the request names no character zone.
inline constexpr std::uint32_t kDefaultZoneId = 193;

inline constexpr std::string_view kSessionIdleTimeoutMsKey     = "world.SESSION_IDLE_TIMEOUT_MS";
inline constexpr std::uint64_t    kDefaultSessionIdleTimeoutMs = 60000;

inline constexpr std::uint64_t kMinSessionIdleTimeoutMs = 10000;

inline constexpr std::string_view kSessionLinkDeadGraceMsKey     = "world.SESSION_LINKDEAD_GRACE_MS";
inline constexpr std::uint64_t    kDefaultSessionLinkDeadGraceMs = 5000;

inline constexpr std::uint64_t kMaxSessionLinkDeadGraceMs = 60000;

inline constexpr std::size_t kWorldTcpQueuedResponseByteLimit      = 1048576;
inline constexpr std::size_t kWorldPendingBackendResponseByteLimit = 1048576;

// Liveness keys Ipp, while routed-session teardown requires ZoneEndpoint.
struct KnownMapEndpoint
{
    bahamut::ipc::Ipp     ipp;
    bahamut::ZoneEndpoint zoneEndpoint;
};

[[nodiscard]] std::vector<KnownMapEndpoint> CollectKnownMapEndpoints(const RouteTable& routeTable)
{
    std::vector<KnownMapEndpoint> endpoints;
    for (const ZoneServer& zoneServer : routeTable.ZoneServers())
    {
        const bahamut::ZoneEndpoint&       zoneEndpoint = zoneServer.Endpoint();
        const std::optional<std::uint32_t> ip           = bahamut::ipc::ParseIp(zoneEndpoint.serverIp);
        if (!ip.has_value())
        {
            continue;
        }

        const bahamut::ipc::Ipp ipp(*ip, zoneEndpoint.serverPort);
        const bool              alreadyKnown = std::any_of(
            endpoints.begin(),
            endpoints.end(),
            [&ipp](const KnownMapEndpoint& known)
            {
                return known.ipp == ipp;
            });
        if (!alreadyKnown)
        {
            endpoints.push_back(KnownMapEndpoint{ ipp, zoneEndpoint });
        }
    }

    return endpoints;
}

// Peers with a response still in flight are skipped: their exchange already ends in a drain.
void DispatchIdlePendingSendDrains(IpcServer& ipcServer, WorldIpcContext& context)
{
    for (const auto& [peerKey, channel] : context.peerChannels)
    {
        if (!context.registry.IsCurrentPeer(channel) || context.pendingBackendResponses.contains(peerKey))
        {
            continue;
        }
        const auto drain = BuildPendingSendDrainBackendSend(channel.ownedSessionId,
                                                            context.registry.GetZoneSession(channel.ownedSessionId),
                                                            channel.channel == WorldClientChannel::Zone);
        if (drain)
        {
            static_cast<void>(ipcServer.PublishBackendSend(context, *drain));
        }
    }
}

} // namespace

WorldClientSessionRegistry ComposeWorldClientSessionRegistry(
    const WorldConfig& config)
{
    WorldClientSessionRegistry registry(
        WorldAdmissionConfig{
            .required               = true,
            .resolveCharacterZone   = true,
            .serverId               = config.serverId,
            .claimCharacterSessions = true,
            .requireEstablishedMap  = true },
        WorldClientSessionRegistry::WithLinkshellManager{},
        WorldClientSessionRegistry::WithRetainerManager{});
    return registry;
}

struct WorldEngine::Impl
{
    WorldConfig config;
    std::mutex  worldMutex;

    std::optional<RouteTable>       routeTable;
    std::optional<WorldRuntimeInit> dbInit;

    WorldClientSessionRegistry                                     registry;
    std::unordered_map<std::string, std::uint32_t>                 peerSessions;
    std::unordered_map<std::string, WorldPeerChannel>              peerChannels;
    std::unordered_map<std::string, DeferredBackendClientResponse> pendingBackendResponses;
    PendingWorldClientPackets                                      pendingWorldClientPackets;
    std::unordered_map<std::string, WorldPeerActivity>             peerActivity;
    std::uint32_t                                                  currentZoneId = kDefaultZoneId;

    // Destruction order keeps channel-owned queues alive through IpcServer teardown.
    std::unique_ptr<bahamut::ipc::ZmqService> ipcService;
    std::unique_ptr<IpcServer>                ipcServer;

    std::unique_ptr<bahamut::net::TcpListener> listener;
    std::unique_ptr<WorldHttpServer>           httpServer;

    explicit Impl(WorldConfig configIn)
    : config(std::move(configIn))
    , registry(ComposeWorldClientSessionRegistry(config))
    {
    }

    [[nodiscard]] int InitProduction()
    {
        dbInit = InitWorldRuntime();
        if (!dbInit->Succeeded())
        {
            std::string reason;
            if (!dbInit->databaseStatus.Succeeded())
            {
                reason = dbInit->databaseStatus.message;
            }
            else if (!dbInit->routeTableLoad.dbStatus.message.empty())
            {
                reason = dbInit->routeTableLoad.dbStatus.message;
            }
            else
            {
                reason = "zones did not produce a usable route table";
            }
            ShowErrorFmt("route table: unavailable: {}", reason);

            return 1;
        }

        routeTable = std::move(dbInit->routeTableLoad.table);
        bahamut::LogDatabaseReady(*dbInit);
        ShowInfoFmt(
            "route table: {} zone(s) across {} map endpoint(s)",
            routeTable->ZoneCount(),
            routeTable->ZoneServerCount());
        ShowInfoFmt("route table: default zone {}", currentZoneId);
        return 0;
    }

    [[nodiscard]] int RunListener()
    {
        const std::optional<bahamut::common::IpcEndpointConfig> ipcEndpoint =
            bahamut::common::ReadIpcEndpointConfig();
        if (!ipcEndpoint.has_value())
        {
            return 1;
        }
        const std::string ipcEndpointString = ipcEndpoint->EndpointString();

        const bahamut::common::IpcPolicy policy;
        const auto                       knownMapEndpoints = CollectKnownMapEndpoints(*routeTable);
        std::vector<bahamut::ipc::Ipp>   knownMapIpps;
        for (const auto& endpoint : knownMapEndpoints)
        {
            knownMapIpps.push_back(endpoint.ipp);
        }
        ipcService = std::make_unique<bahamut::ipc::ZmqService>(policy, "world-ipc-io");
        bahamut::ipc::Channel ipcChannel =
            ipcService->RegisterRouter(ipcEndpointString, knownMapIpps);
        if (!ipcService->WaitForOpenEndpoints(std::chrono::milliseconds(2000)))
        {
            ShowErrorFmt("ipc: router endpoint unavailable: {}", ipcEndpointString);
            return 1;
        }
        ipcServer = std::make_unique<IpcServer>(ipcChannel);
        ipcServer->SetWorldIncarnation(registry.WorldIncarnation());
        ShowInfoFmt("ipc: router endpoint {}", ipcEndpointString);

        bahamut::net::TcpListenerConfig listenerConfig;
        listenerConfig.address =
            bahamut::common::ResolveBindHost(config.descriptor.defaultEndpoint.address);
        listenerConfig.port                  = config.descriptor.defaultEndpoint.port;
        listenerConfig.firstReadByteLimit    = kWorldReadByteLimit;
        listenerConfig.followUpReadByteLimit = kWorldReadByteLimit;
        listenerConfig.maxFollowUpReads      = kWorldUnlimitedFollowUpReads;
        listenerConfig.onEvent               = LogWorldListenerEvent;

        listenerConfig.queuedResponseByteLimit = kWorldTcpQueuedResponseByteLimit;

        auto responder =
            [this](
                const bahamut::net::TcpPeer&  peer,
                std::span<const std::uint8_t> bytes)
            -> std::optional<std::vector<std::uint8_t>>
        {
            std::lock_guard<std::mutex>              lock(worldMutex);
            bool                                     closePeer = false;
            std::optional<std::vector<std::uint8_t>> response  = BuildWorldResponse(
                peer,
                bytes,
                registry,
                *routeTable,
                currentZoneId,
                peerSessions,
                peerChannels,
                pendingWorldClientPackets,
                pendingBackendResponses,
                peerActivity,
                *ipcServer,
                &closePeer);
            if (closePeer)
            {
                listener->ClosePeer(peer);
            }
            return response;
        };
        auto postResponseResponder =
            [this](
                const bahamut::net::TcpPeer& peer)
            -> std::optional<std::vector<std::uint8_t>>
        {
            std::lock_guard<std::mutex> lock(worldMutex);
            const std::string           peerKey = bahamut::net::FormatTcpPeer(peer);
            if (const auto identity = peerChannels.find(peerKey); identity != peerChannels.end())
            {
                if (!registry.IsCurrentPeer(identity->second))
                {
                    listener->ClosePeer(peer);
                    return std::nullopt;
                }
                if (registry.IsWaitingForSave(identity->second))
                {
                    static_cast<void>(RefreshWorldPeerActivity(
                        peerActivity, peerKey, peer, SteadyMillisecondsNow(), peerChannels, peerSessions, registry));
                    bool            closePeer = false;
                    WorldIpcContext ipcContext{ registry, *routeTable, peerSessions, peerChannels, pendingBackendResponses, kWorldPendingBackendResponseByteLimit };
                    auto            response = BuildWaitingWorldAdmissionResponse(
                        peer, identity->second, registry, *routeTable, pendingBackendResponses, *ipcServer, ipcContext, closePeer);
                    if (closePeer)
                    {
                        listener->ClosePeer(peer);
                    }
                    return response;
                }
            }
            if (std::optional<std::vector<std::uint8_t>> response =
                    BuildPendingWorldClientResponse(
                        peer, pendingWorldClientPackets, registry, &peerChannels, &pendingBackendResponses);
                response.has_value())
            {
                return response;
            }
            return BuildPendingBackendResponse(
                peer, pendingBackendResponses, &registry, &peerChannels);
        };
        listenerConfig.firstReadResponder    = responder;
        listenerConfig.followUpResponder     = responder;
        listenerConfig.postResponseResponder = postResponseResponder;
        // TCP reads are accumulated and dispatched once per complete base packet.
        listenerConfig.frameDecoder         = bahamut::net::MeasureBasePacketTcpFrame;
        listenerConfig.frameBufferByteLimit = kWorldFrameBufferByteLimit;

        listenerConfig.onEvent =
            [this](const bahamut::net::TcpListenerEvent& event)
        {
            if (event.kind == bahamut::net::TcpListenerEventKind::Accepted)
            {
                // Seed peers that connect but never send so idle sweeps can see them.
                const std::string           peerKey = bahamut::net::FormatTcpPeer(event.peer);
                std::lock_guard<std::mutex> lock(worldMutex);
                pendingWorldClientPackets.erase(peerKey);
                peerActivity[peerKey] = WorldPeerActivity{ event.peer, SteadyMillisecondsNow() };
            }
            else if (event.kind == bahamut::net::TcpListenerEventKind::ClientDisconnected || event.kind == bahamut::net::TcpListenerEventKind::Error)
            {
                const std::string           peerKey = bahamut::net::FormatTcpPeer(event.peer);
                std::lock_guard<std::mutex> lock(worldMutex);
                pendingWorldClientPackets.erase(peerKey);
                WorldBackendSessionPlan disconnectPlan = HandleWorldPeerDisconnect(
                    peerKey,
                    registry,
                    peerSessions,
                    peerChannels,
                    pendingBackendResponses,
                    peerActivity);
                if (disconnectPlan.backendSend.has_value())
                {
                    disconnectPlan.backendSends.insert(
                        disconnectPlan.backendSends.begin(), std::move(*disconnectPlan.backendSend));
                }
                WorldIpcContext context{ registry, *routeTable, peerSessions, peerChannels, pendingBackendResponses, kWorldPendingBackendResponseByteLimit };
                static_cast<void>(ipcServer->DispatchScopedBackendSends(context, disconnectPlan.backendSends));
            }
            LogWorldListenerEvent(event);
        };

        listener                                           = std::make_unique<bahamut::net::TcpListener>(std::move(listenerConfig));
        bahamut::net::TcpListenerStartResult listenerStart = listener->Start();
        if (!listenerStart.Succeeded())
        {
            ShowErrorFmt("listener: unavailable: {}", listenerStart.message);
            return 1;
        }

        const std::uint64_t configuredIdleTimeoutMs =
            bahamut::settings::Contains(kSessionIdleTimeoutMsKey)
                ? bahamut::settings::Get<std::uint64_t>(kSessionIdleTimeoutMsKey)
                : kDefaultSessionIdleTimeoutMs;
        const std::uint64_t sessionIdleTimeoutMs =
            std::max(configuredIdleTimeoutMs, kMinSessionIdleTimeoutMs);
        if (sessionIdleTimeoutMs != configuredIdleTimeoutMs)
        {
            ShowWarningFmt(
                "settings: {} = {} is below the {}ms floor; clamping up so live idle connections are not swept",
                kSessionIdleTimeoutMsKey,
                configuredIdleTimeoutMs,
                kMinSessionIdleTimeoutMs);
        }
        const std::uint64_t configuredLinkDeadGraceMs =
            bahamut::settings::Contains(kSessionLinkDeadGraceMsKey)
                ? bahamut::settings::Get<std::uint64_t>(kSessionLinkDeadGraceMsKey)
                : kDefaultSessionLinkDeadGraceMs;
        const std::uint64_t sessionLinkDeadGraceMs =
            std::min(configuredLinkDeadGraceMs, kMaxSessionLinkDeadGraceMs);
        if (sessionLinkDeadGraceMs != configuredLinkDeadGraceMs)
        {
            ShowWarningFmt(
                "settings: {} = {} is above the {}ms ceiling; clamping down so dead sessions do not linger in the zone",
                kSessionLinkDeadGraceMsKey,
                configuredLinkDeadGraceMs,
                kMaxSessionLinkDeadGraceMs);
        }
        std::chrono::steady_clock::time_point lastIdleSweep = std::chrono::steady_clock::now();
        std::chrono::steady_clock::time_point lastDrainPoll = lastIdleSweep;

        ShowInfoFmt("The world-server is ready to work after {:.2f} seconds...", bahamut::common::Application::SecondsSinceStart());
        while (!bahamut::common::Application::CloseRequested())
        {
            listener->RunFor(kReactorPollInterval);

            const std::chrono::steady_clock::time_point sweepNow = std::chrono::steady_clock::now();
            if (sweepNow - lastIdleSweep >= kSessionSweepInterval)
            {
                lastIdleSweep = sweepNow;

                std::vector<bahamut::net::TcpPeer> idlePeers;
                {
                    std::lock_guard<std::mutex> lock(worldMutex);
                    WorldIdleSweepPlan          sweepPlan = PlanWorldIdleSweep(
                        SteadyMillisecondsNow(),
                        peerActivity,
                        sessionIdleTimeoutMs,
                        sessionLinkDeadGraceMs,
                        peerChannels,
                        peerSessions);
                    idlePeers = std::move(sweepPlan.peersToClose);

                    std::vector<BackendSend> linkDeadSends = ApplyLinkDeadMarks(
                        sweepPlan.peerKeysToMark, peerActivity, peerChannels, peerSessions, registry);

                    if (!linkDeadSends.empty())
                    {
                        WorldIpcContext context{ registry, *routeTable, peerSessions, peerChannels, pendingBackendResponses, kWorldPendingBackendResponseByteLimit };
                        static_cast<void>(ipcServer->DispatchScopedBackendSends(context, linkDeadSends));
                    }
                }

                for (const bahamut::net::TcpPeer& idlePeer : idlePeers)
                {
                    listener->ClosePeer(idlePeer);
                }
            }

            std::vector<bahamut::net::TcpPeer> pendingResponseLimitExceededPeers;
            {
                std::lock_guard<std::mutex> lock(worldMutex);
                WorldIpcContext             ipcContext{
                    registry,
                    *routeTable,
                    peerSessions,
                    peerChannels,
                    pendingBackendResponses,
                    kWorldPendingBackendResponseByteLimit
                };
                ipcServer->PumpIncoming(ipcContext, bahamut::ipc::SteadyMillisecondsNow(), [this](const std::string& key)
                                        {
                                            if (const auto activity = peerActivity.find(key); activity != peerActivity.end())
                                            {
                                                listener->ClosePeer(activity->second.peer);
                                            }
                                            pendingWorldClientPackets.erase(key);
                                        });

                for (const auto& [peerKey, identity] : peerChannels)
                {
                    if (!registry.IsCurrentPeer(identity))
                    {
                        pendingBackendResponses.erase(peerKey);
                        pendingWorldClientPackets.erase(peerKey);
                        if (const auto activity = peerActivity.find(peerKey); activity != peerActivity.end())
                        {
                            pendingResponseLimitExceededPeers.push_back(activity->second.peer);
                        }
                    }
                }

                if (sweepNow - lastDrainPoll >= kPendingSendDrainInterval)
                {
                    lastDrainPoll = sweepNow;
                    DispatchIdlePendingSendDrains(*ipcServer, ipcContext);
                }

                for (const WorldPendingResponseLimitExceeded& breach : SweepPendingBackendResponseLimits(
                         pendingBackendResponses, peerActivity, kWorldPendingBackendResponseByteLimit))
                {
                    if (breach.peer.has_value())
                    {
                        ShowWarningFmt(
                            "listener: pending backend response bytes for {} exceeded cap: heldBytes={} limit={}; dropping pending entries and closing the connection",
                            breach.peerKey,
                            breach.heldBytes,
                            kWorldPendingBackendResponseByteLimit);
                        pendingResponseLimitExceededPeers.push_back(*breach.peer);
                    }
                    else
                    {
                        ShowWarningFmt(
                            "listener: pending backend response bytes for {} exceeded cap: heldBytes={} limit={}; dropped pending entries but no tracked peer to close",
                            breach.peerKey,
                            breach.heldBytes,
                            kWorldPendingBackendResponseByteLimit);
                    }
                }
            }

            for (const bahamut::net::TcpPeer& breachPeer : pendingResponseLimitExceededPeers)
            {
                listener->ClosePeer(breachPeer);
            }

            listener->KickDeferredResponses();
        }

        {
            std::lock_guard<std::mutex> lock(worldMutex);
            ipcServer->Shutdown();
        }
        listener->Stop();
        listener->Run();

        const bahamut::net::TcpListenerStats listenerStats = listener->Stats();
        ShowInfoFmt(
            "listener stats: highWaterQueuedBytes {} capCloses {}",
            listenerStats.highWaterQueuedResponseBytes,
            listenerStats.queuedResponseCapCloses);
        return 0;
    }

    [[nodiscard]] bool StartHttpServer()
    {
        if (!config.httpEnabled)
        {
            return true;
        }

        WorldHttpConfig httpConfig;
        httpConfig.bindHost = config.httpBindHost;
        httpConfig.bindPort = config.httpBindPort;
        httpConfig.statusProvider =
            MakeCachedWorldStatusProvider(
                [this]
                {
                    std::lock_guard<std::mutex> lock(worldMutex);
                    return BuildWorldStatusSnapshot(*routeTable, registry, peerSessions, peerActivity);
                },
                kWorldStatusCacheTtl);

        httpServer = std::make_unique<WorldHttpServer>(std::move(httpConfig));
        if (!httpServer->ListenInBackground())
        {
            ShowErrorFmt(
                "http: failed to bind {}:{}",
                config.httpBindHost,
                config.httpBindPort);
            return false;
        }

        ShowInfoFmt("http: listening on {}:{}", config.httpBindHost, httpServer->BoundPort());
        return true;
    }
};

WorldEngine::WorldEngine(WorldConfig config)
: impl_(std::make_unique<Impl>(std::move(config)))
{
}

WorldEngine::~WorldEngine() = default;

int WorldEngine::Run()
{
    if (const int initResult = impl_->InitProduction(); initResult != 0)
    {
        return initResult;
    }

    if (!impl_->StartHttpServer())
    {
        return 1;
    }

    const int result = impl_->RunListener();
    if (impl_->httpServer != nullptr)
    {
        impl_->httpServer->Stop();
    }
    return result;
}

} // namespace bahamut::world
