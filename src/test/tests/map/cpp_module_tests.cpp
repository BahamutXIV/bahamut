#include <catch2/catch_test_macros.hpp>

#include "cpp_module.h"
#include "harness/require.h"
#include "harness/scoped_ipc_fixture.h"
#include "harness/starter_actions.h"

#include "harness/test_application.h"
#include "harness/test_char.h"
#include "ipc.h"
#include "ipc_client.h"
#include "map/map_diagnostics.h"
#include "map_runtime.h"
#include "protocol/sub_packet.h"
#include "zmq/channel.h"

#include <array>
#include <concurrentqueue.h>
#include <cstdint>
#include <optional>
#include <string_view>

namespace
{

class MacroProbeModule final : public bahamut::map::CppModule
{
public:
    static inline int                             initCalls       = 0;
    static inline int                             tickCalls       = 0;
    static inline int                             incomingCalls   = 0;
    static inline int                             outgoingCalls   = 0;
    static inline std::uint64_t                   lastTickMillis  = 0;
    static inline std::uint32_t                   lastIncomingId  = 0;
    static inline std::uint32_t                   lastOutgoingId  = 0;
    static inline const bahamut::map::MapRuntime* lastInitRuntime = nullptr;
    static inline const bahamut::map::MapRuntime* lastTickRuntime = nullptr;

    void OnInit(bahamut::map::MapRuntime& runtime) override
    {
        ++initCalls;
        lastInitRuntime = &runtime;
    }

    void OnMapTick(bahamut::map::MapRuntime& runtime, std::uint64_t nowMillis) override
    {
        ++tickCalls;
        lastTickRuntime = &runtime;
        lastTickMillis  = nowMillis;
    }

    void OnIncomingSubPacket(const bahamut::protocol::SubPacket& packet) override
    {
        ++incomingCalls;
        lastIncomingId = packet.header.sourceId;
    }

    void OnOutgoingSubPacket(const bahamut::protocol::SubPacket& packet) override
    {
        ++outgoingCalls;
        lastOutgoingId = packet.header.sourceId;
    }
};

class BareModule final : public bahamut::map::CppModule
{
};

bahamut::map::SeededMapRuntime MakeTestRuntime(bahamut::map::ZoneRegistry& zoneRegistry)
{
    return bahamut::map::SeededMapRuntime(zoneRegistry);
}

TEST_CASE("C++ module host reports modules once the probe module is registered", "[map][cpp-module]")
{
    BAHAMUT_REQUIRE(bahamut::map::HasCppModules(), "HasCppModules should be true once at least the probe module is registered");
}

TEST_CASE("C++ module init reaches the probe once with the runtime", "[map][cpp-module]")
{
    bahamut::map::ZoneRegistry     zoneRegistry = bahamut::test::ProductionZoneRegistry();
    bahamut::map::SeededMapRuntime runtime      = MakeTestRuntime(zoneRegistry);

    const int before = MacroProbeModule::initCalls;
    bahamut::map::RunCppModuleInit(runtime);

    BAHAMUT_REQUIRE(MacroProbeModule::initCalls == before + 1, "RunCppModuleInit should reach the probe exactly once");
    BAHAMUT_REQUIRE(MacroProbeModule::lastInitRuntime == &runtime, "RunCppModuleInit should pass the runtime reference through");
}

TEST_CASE("C++ module tick reaches the probe once with the time and runtime", "[map][cpp-module]")
{
    bahamut::map::ZoneRegistry     zoneRegistry = bahamut::test::ProductionZoneRegistry();
    bahamut::map::SeededMapRuntime runtime      = MakeTestRuntime(zoneRegistry);

    constexpr std::uint64_t kNowMillis = 123456789ULL;
    const int               before     = MacroProbeModule::tickCalls;
    bahamut::map::RunCppModuleTick(runtime, kNowMillis);

    BAHAMUT_REQUIRE(MacroProbeModule::tickCalls == before + 1, "RunCppModuleTick should reach the probe exactly once");
    BAHAMUT_REQUIRE(MacroProbeModule::lastTickMillis == kNowMillis, "RunCppModuleTick should pass nowMillis through");
    BAHAMUT_REQUIRE(MacroProbeModule::lastTickRuntime == &runtime, "RunCppModuleTick should pass the runtime reference through");
}

TEST_CASE("C++ module incoming notification reaches the probe once with the packet", "[map][cpp-module]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::MakeDirectSubPacket(0x1234, 777);
    BAHAMUT_REQUIRE(packet.has_value(), "incoming test packet should build");

    const int                                   before = MacroProbeModule::incomingCalls;
    std::array<bahamut::protocol::SubPacket, 1> packets{ *packet };
    bahamut::map::NotifyCppModulesIncoming(packets);

    BAHAMUT_REQUIRE(MacroProbeModule::incomingCalls == before + 1, "NotifyCppModulesIncoming should reach the probe exactly once");
    BAHAMUT_REQUIRE(MacroProbeModule::lastIncomingId == 777, "NotifyCppModulesIncoming should pass the packet through");
}

TEST_CASE("C++ module outgoing notification reaches the probe once with the packet", "[map][cpp-module]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::MakeDirectSubPacket(0x5678, 888);
    BAHAMUT_REQUIRE(packet.has_value(), "outgoing test packet should build");

    const int                                   before = MacroProbeModule::outgoingCalls;
    std::array<bahamut::protocol::SubPacket, 1> packets{ *packet };
    bahamut::map::NotifyCppModulesOutgoing(packets);

    BAHAMUT_REQUIRE(MacroProbeModule::outgoingCalls == before + 1, "NotifyCppModulesOutgoing should reach the probe exactly once");
    BAHAMUT_REQUIRE(MacroProbeModule::lastOutgoingId == 888, "NotifyCppModulesOutgoing should pass the packet through");
}

TEST_CASE("C++ module drain poll fans drained client sends out as outgoing only", "[map][cpp-module]")
{
    bahamut::map::ZoneRegistry     zoneRegistry = bahamut::test::ProductionZoneRegistry();
    bahamut::map::SeededMapRuntime runtime      = MakeTestRuntime(zoneRegistry);

    constexpr std::uint32_t kOwnerSessionId = 0x200;
    constexpr std::uint16_t kMarkerOpcode   = 0x0150;
    auto                    character       = bahamut::test::TestChar::Create(bahamut::test::MakeTestCharacter(2, kOwnerSessionId, "ModuleProbe"));
    REQUIRE(runtime.ProcessSessionBegin({ kOwnerSessionId, true, 0, 1 }).Succeeded());
    bahamut::tests::harness::ScopedMapEndpoint  endpoint(runtime);
    const auto                                  scope = endpoint.Attach(kOwnerSessionId, 1);
    std::optional<bahamut::protocol::SubPacket> seed =
        bahamut::protocol::MakeGameMessageSubPacket(kMarkerOpcode, 0);
    BAHAMUT_REQUIRE(seed.has_value(), "wiring test marker packet should build");
    std::vector<bahamut::protocol::SubPacket> sends;
    sends.push_back(*seed);
    runtime.AppendPendingSessionSends(kOwnerSessionId, std::move(sends));

    const int incomingBefore = MacroProbeModule::incomingCalls;
    const int outgoingBefore = MacroProbeModule::outgoingCalls;

    endpoint.Pump(scope, bahamut::ipc::MapDrainPendingSends{ kOwnerSessionId });
    const auto response = endpoint.TakePublished();
    REQUIRE(response.size() == 1);
    CHECK(response.front().scope == scope);
    BAHAMUT_REQUIRE(MacroProbeModule::incomingCalls == incomingBefore, "a drain poll is a typed control message with no synthesized incoming SubPacket, so it must not fan incoming out to modules");
    BAHAMUT_REQUIRE(MacroProbeModule::outgoingCalls > outgoingBefore, "the ipc path should still fan drained client sends out to modules");
}

TEST_CASE("Default C++ module hooks accept every call without failing", "[map][cpp-module]")
{
    bahamut::map::ZoneRegistry     zoneRegistry = bahamut::test::ProductionZoneRegistry();
    bahamut::map::SeededMapRuntime runtime      = MakeTestRuntime(zoneRegistry);

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::MakeDirectSubPacket(1, 1);
    BAHAMUT_REQUIRE(packet.has_value(), "no-op test packet should build");

    BareModule bare;
    bare.OnInit(runtime);
    bare.OnMapTick(runtime, 0);
    bare.OnIncomingSubPacket(*packet);
    bare.OnOutgoingSubPacket(*packet);
}

} // namespace

BAHAMUT_REGISTER_CPP_MODULE(MacroProbeModule)
