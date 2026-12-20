#pragma once

#include "client_session.h"
#include "route/route_table.h"
#include "world_peer.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>

namespace bahamut::world
{

inline constexpr std::string_view kWorldHealthzPath        = "/healthz";
inline constexpr std::string_view kWorldApiPath            = "/api";
inline constexpr std::string_view kWorldSessionsPath       = "/api/sessions";
inline constexpr std::string_view kWorldIpsPath            = "/api/ips";
inline constexpr std::string_view kWorldZonesPath          = "/api/zones";
inline constexpr std::string_view kWorldZonePathPattern    = R"(/api/zones/(\d+))";
inline constexpr std::string_view kWorldStatusResponseBody = "{\"status\":\"ok\"}";
inline constexpr std::string_view kWorldStatusContentType  = "application/json";

struct WorldStatusSnapshot
{
    std::uint32_t                          activeSessionCount  = 0;
    std::uint32_t                          activeUniqueIpCount = 0;
    std::map<std::uint32_t, std::uint32_t> zonePlayerCounts;
};

[[nodiscard]] WorldStatusSnapshot BuildWorldStatusSnapshot(
    const RouteTable&                                         routeTable,
    const WorldClientSessionRegistry&                         registry,
    const std::unordered_map<std::string, std::uint32_t>&     peerSessions,
    const std::unordered_map<std::string, WorldPeerActivity>& peerActivity);

using WorldStatusProvider = std::function<WorldStatusSnapshot()>;

[[nodiscard]] WorldStatusProvider MakeCachedWorldStatusProvider(
    WorldStatusProvider                 provider,
    std::chrono::steady_clock::duration ttl);

// statusProvider is required; the status routes call it unconditionally.
struct WorldHttpConfig
{
    std::string         bindHost = "127.0.0.1";
    std::uint16_t       bindPort = 0;
    WorldStatusProvider statusProvider;
};

class WorldHttpServer
{
public:
    explicit WorldHttpServer(WorldHttpConfig config);
    ~WorldHttpServer();

    [[nodiscard]] bool ListenInBackground();
    void               Stop();

    [[nodiscard]] std::uint16_t BoundPort() const noexcept;

private:
    [[nodiscard]] bool Bind();

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace bahamut::world
