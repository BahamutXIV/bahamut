#include "http_server.h"

#include <httplib.h>

#include <atomic>
#include <charconv>
#include <chrono>
#include <limits>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_set>
#include <utility>

namespace bahamut::world
{
namespace
{

[[nodiscard]] std::string SerializeZoneCounts(
    const std::map<std::uint32_t, std::uint32_t>& counts)
{
    std::string body  = "{";
    bool        first = true;
    for (const auto& [zoneId, count] : counts)
    {
        if (!first)
        {
            body += ',';
        }
        first = false;
        body += '\"';
        body += std::to_string(zoneId);
        body += "\":";
        body += std::to_string(count);
    }
    body += '}';
    return body;
}

[[nodiscard]] bool ParseZoneId(std::string_view text, std::uint32_t& zoneId)
{
    std::uint64_t                parsed = 0;
    const std::from_chars_result result = std::from_chars(
        text.data(), text.data() + text.size(), parsed);
    if (result.ec != std::errc() || result.ptr != text.data() + text.size() ||
        parsed > std::numeric_limits<std::uint32_t>::max())
    {
        return false;
    }

    zoneId = static_cast<std::uint32_t>(parsed);
    return true;
}

void SetJson(httplib::Response& response, std::string body, int status = 200)
{
    response.status = status;
    response.set_content(std::move(body), std::string(kWorldStatusContentType));
}

} // namespace

WorldStatusSnapshot BuildWorldStatusSnapshot(
    const RouteTable&                                         routeTable,
    const WorldClientSessionRegistry&                         registry,
    const std::unordered_map<std::string, std::uint32_t>&     peerSessions,
    const std::unordered_map<std::string, WorldPeerActivity>& peerActivity)
{
    WorldStatusSnapshot snapshot;

    for (const ZoneServer& zoneServer : routeTable.ZoneServers())
    {
        for (std::uint32_t zoneId : zoneServer.OwnedZoneIds())
        {
            snapshot.zonePlayerCounts.emplace(zoneId, 0);
        }
    }

    std::unordered_set<std::uint32_t> activeSessionIds;
    std::unordered_set<std::string>   activeIpAddresses;
    for (const auto& [peerKey, sessionId] : peerSessions)
    {
        if (registry.GetZoneSession(sessionId) == nullptr)
        {
            continue;
        }

        activeSessionIds.insert(sessionId);
        const auto activity = peerActivity.find(peerKey);
        if (activity != peerActivity.end())
        {
            activeIpAddresses.insert(activity->second.peer.address);
        }
    }

    snapshot.activeSessionCount  = static_cast<std::uint32_t>(activeSessionIds.size());
    snapshot.activeUniqueIpCount = static_cast<std::uint32_t>(activeIpAddresses.size());
    for (std::uint32_t sessionId : activeSessionIds)
    {
        const WorldSession* session = registry.GetZoneSession(sessionId);
        if (session == nullptr)
        {
            continue;
        }

        auto zone = snapshot.zonePlayerCounts.find(session->currentZoneId);
        if (zone == snapshot.zonePlayerCounts.end())
        {
            continue;
        }
        ++zone->second;
    }

    return snapshot;
}

WorldStatusProvider MakeCachedWorldStatusProvider(
    WorldStatusProvider                 provider,
    std::chrono::steady_clock::duration ttl)
{
    auto cacheMutex = std::make_shared<std::mutex>();
    auto cached     = std::make_shared<std::optional<WorldStatusSnapshot>>();
    auto refreshed  = std::make_shared<std::chrono::steady_clock::time_point>();

    return [provider = std::move(provider), cacheMutex, cached, refreshed, ttl]
    {
        std::lock_guard<std::mutex> lock(*cacheMutex);
        const auto                  now = std::chrono::steady_clock::now();
        if (cached->has_value() && now - *refreshed < ttl)
        {
            return **cached;
        }

        *cached    = provider();
        *refreshed = std::chrono::steady_clock::now();
        return **cached;
    };
}

struct WorldHttpServer::Impl
{
    WorldHttpConfig            config;
    httplib::Server            server;
    std::atomic<std::uint16_t> boundPort{ 0 };
    std::atomic<bool>          listenerExited{ false };
    std::thread                listenerThread;
    std::mutex                 lifecycleMutex;

    explicit Impl(WorldHttpConfig configIn)
    : config(std::move(configIn))
    {
    }
};

WorldHttpServer::WorldHttpServer(WorldHttpConfig config)
: impl_(std::make_unique<Impl>(std::move(config)))
{
    impl_->server.Get(
        std::string(kWorldHealthzPath),
        [](const httplib::Request&, httplib::Response& response)
        {
            SetJson(response, std::string(kWorldStatusResponseBody));
        });

    impl_->server.Get(
        std::string(kWorldApiPath),
        [](const httplib::Request&, httplib::Response& response)
        {
            SetJson(response, std::string(kWorldStatusResponseBody));
        });

    impl_->server.Get(
        std::string(kWorldSessionsPath),
        [this](const httplib::Request&, httplib::Response& response)
        {
            SetJson(response, std::to_string(impl_->config.statusProvider().activeSessionCount));
        });

    impl_->server.Get(
        std::string(kWorldIpsPath),
        [this](const httplib::Request&, httplib::Response& response)
        {
            SetJson(response, std::to_string(impl_->config.statusProvider().activeUniqueIpCount));
        });

    impl_->server.Get(
        std::string(kWorldZonesPath),
        [this](const httplib::Request&, httplib::Response& response)
        {
            SetJson(response, SerializeZoneCounts(impl_->config.statusProvider().zonePlayerCounts));
        });

    impl_->server.Get(
        std::string(kWorldZonePathPattern),
        [this](const httplib::Request& request, httplib::Response& response)
        {
            std::uint32_t zoneId = 0;
            if (!ParseZoneId(request.matches[1].str(), zoneId))
            {
                response.status = 404;
                return;
            }

            const WorldStatusSnapshot snapshot = impl_->config.statusProvider();
            const auto                zone     = snapshot.zonePlayerCounts.find(zoneId);
            if (zone == snapshot.zonePlayerCounts.end())
            {
                response.status = 404;
                return;
            }

            SetJson(response, std::to_string(zone->second));
        });
}

WorldHttpServer::~WorldHttpServer()
{
    Stop();
}

bool WorldHttpServer::Bind()
{
    if (impl_->config.bindPort == 0)
    {
        const int bound = impl_->server.bind_to_any_port(impl_->config.bindHost);
        if (bound <= 0)
        {
            return false;
        }
        impl_->boundPort.store(static_cast<std::uint16_t>(bound));
        return true;
    }

    if (!impl_->server.bind_to_port(impl_->config.bindHost, impl_->config.bindPort))
    {
        return false;
    }
    impl_->boundPort.store(impl_->config.bindPort);
    return true;
}

bool WorldHttpServer::ListenInBackground()
{
    std::lock_guard<std::mutex> lock(impl_->lifecycleMutex);
    if (impl_->listenerThread.joinable() || impl_->server.is_running())
    {
        return false;
    }

    if (impl_->boundPort.load() == 0 && !Bind())
    {
        return false;
    }

    impl_->listenerExited.store(false);
    impl_->listenerThread = std::thread(
        [this]
        {
            impl_->server.listen_after_bind();
            impl_->listenerExited.store(true);
        });

    while (!impl_->server.is_running() && !impl_->listenerExited.load())
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    if (impl_->server.is_running())
    {
        return true;
    }

    if (impl_->listenerThread.joinable())
    {
        impl_->listenerThread.join();
    }
    impl_->boundPort.store(0);
    return false;
}

void WorldHttpServer::Stop()
{
    std::lock_guard<std::mutex> lock(impl_->lifecycleMutex);
    impl_->server.stop();
    if (impl_->listenerThread.joinable())
    {
        impl_->listenerThread.join();
    }
    impl_->boundPort.store(0);
}

std::uint16_t WorldHttpServer::BoundPort() const noexcept
{
    return impl_->boundPort.load();
}

} // namespace bahamut::world
