#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "harness/require.h"
#include "ipp.h"
#include "service/ipc_endpoint.h"
#include "service/service_descriptor.h"

namespace
{

TEST_CASE("Service descriptors expose lobby world and map with their ports", "[common][service]")
{
    std::optional<bahamut::ServiceDescriptor> lobby = bahamut::GetServiceDescriptor(bahamut::ServiceKind::Lobby);
    std::optional<bahamut::ServiceDescriptor> world = bahamut::GetServiceDescriptor(bahamut::ServiceKind::World);
    std::optional<bahamut::ServiceDescriptor> map   = bahamut::GetServiceDescriptor(bahamut::ServiceKind::Map);

    BAHAMUT_REQUIRE((lobby.has_value() && world.has_value() && map.has_value()), "all service descriptors should exist");

    BAHAMUT_REQUIRE(lobby->defaultEndpoint.port == 54994, "lobby default port should be preserved");
    BAHAMUT_REQUIRE(world->defaultEndpoint.port == 54992, "world default port should be preserved");
    BAHAMUT_REQUIRE(map->defaultEndpoint.port == 1989, "map default port should be preserved");
}

} // namespace

TEST_CASE("IPC policy uses fixed consistent capacities", "[common][ipc][service]")
{
    const bahamut::common::IpcPolicy policy;
    CHECK(bahamut::common::IsValidIpcPolicy(policy));
    CHECK(policy.maxMessageBytes == 4194304);
    CHECK(policy.queueBytesPerPeer == 67108864);
    CHECK(policy.queueBytesTotal == 268435456);
    CHECK(policy.queueMessagesPerPeer == 65536);
    CHECK(policy.queueMessagesTotal == 131072);
    CHECK(policy.stallTimeoutMillis == 10000);
    auto tooSmall              = policy;
    tooSmall.queueBytesPerPeer = policy.maxMessageBytes + 7;
    CHECK_FALSE(bahamut::common::IsValidIpcPolicy(tooSmall));
}

TEST_CASE("IPC host accepts IPv4 literals and resolvable names", "[common][ipc][service]")
{
    CHECK(bahamut::common::ResolveIpcHostIp("10.1.2.3") == bahamut::ipc::ParseIp("10.1.2.3"));
    CHECK(bahamut::common::ResolveIpcHostIp("localhost") == bahamut::ipc::ParseIp("127.0.0.1"));
    CHECK_FALSE(bahamut::common::ResolveIpcHostIp("").has_value());
    CHECK_FALSE(bahamut::common::ResolveIpcHostIp("bahamut.invalid").has_value());
}
