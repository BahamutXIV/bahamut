#include <catch2/catch_test_macros.hpp>

#include "harness/packet_opcode.h"
#include "harness/scoped_ipc_fixture.h"
#include "harness/starter_actions.h"
#include "harness/zone_registry_fixture.h"

#include "actor/static_actors.h"
#include "cpp_module.h"
#include "fixtures/log_capture.h"
#include "harness/character_interface_database.h"
#include "harness/event_packet_harness.h"
#include "harness/require.h"
#include "ipc.h"
#include "ipc_client.h"
#include "log/log.h"
#include "log/logging_settings.h"
#include "lua/lua_host.h"
#include "lua/lua_host_runtime.h"
#include "map/map_diagnostics.h"
#include "map_runtime.h"
#include "map_runtime_inventory.h"
#include "map_runtime_movement.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/c2s/0x0002_unknown_0x02.h"
#include "protocol/game/c2s/0x00ca_position_update.h"
#include "protocol/game/s2c/0x0001_pong.h"
#include "protocol/game/s2c/0x0131_end_event.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"
#include "settings.h"
#include "world/client_session.h"
#include "world/ipc_server.h"
#include "zmq/channel.h"
#include "zone/zone_record.h"
#include "zone/zone_registry.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{

std::optional<bahamut::protocol::SubPacket> MakeWorldFixtureSessionIdFrame(std::uint32_t sessionId)
{
    std::vector<std::uint8_t> payload(0x20, 0);
    auto                      digits = std::to_string(sessionId);
    digits.insert(digits.begin(), 12 - digits.size(), '0');
    std::copy(digits.begin(), digits.end(), payload.begin() + 0x04);
    return bahamut::protocol::MakeDirectSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::SessionId), 0, payload);
}

bahamut::world::RouteTable MakeWorldFixtureRoutes()
{
    return std::move(*bahamut::world::BuildRouteTable(std::vector<bahamut::ServerZoneRecord>{
                                                          { 23001, bahamut::ZoneEndpoint{ "127.0.0.1", 1989 } }, { 184, bahamut::ZoneEndpoint{ "127.0.0.2", 1989 } } })
                          .table);
}

bahamut::ipc::SessionBegin MakeWorldFixtureBegin(std::uint32_t sessionId)
{
    // This producer interface uses the supported noncredential registry fixture.
    bahamut::world::WorldClientSessionRegistry world;
    const auto                                 routes = MakeWorldFixtureRoutes();
    bahamut::tests::harness::ScopedWorldEndpoint::BindRegistry(world, routes);
    const auto sessionFrame = MakeWorldFixtureSessionIdFrame(sessionId);
    REQUIRE(sessionFrame.has_value());
    const auto admitted = world.ApplySessionId(*sessionFrame, bahamut::protocol::ConnectionType::Zone, 23001, routes);
    REQUIRE(admitted.Succeeded());
    REQUIRE(admitted.backendSend.has_value());
    return std::get<bahamut::ipc::SessionBegin>(admitted.backendSend->message);
}

bahamut::map::CharacterCore MakeCharacter(std::uint32_t zoneId = 23001)
{
    bahamut::map::CharacterCore character;
    character.id                        = 0x100;
    character.name                      = "Aldric";
    character.currentZoneId             = zoneId;
    character.tribe                     = 1;
    character.parameters.mainSkill      = bahamut::ClassId::Thm;
    character.parameters.mainSkillLevel = 17;
    character.classLevels.thm           = 17;
    character.currentJob                = bahamut::ClassId::Thm;
    return character;
}

std::optional<std::vector<std::uint8_t>> MakeStream(
    const std::vector<bahamut::protocol::SubPacket>& packets)
{
    std::vector<std::uint8_t> stream;
    for (const bahamut::protocol::SubPacket& packet : packets)
    {
        std::optional<std::vector<std::uint8_t>> bytes = bahamut::protocol::SerializeSubPacket(packet);
        if (!bytes.has_value())
        {
            return std::nullopt;
        }

        stream.insert(stream.end(), bytes->begin(), bytes->end());
    }

    return stream;
}

std::optional<bahamut::protocol::SubPacket> BuildUnknown0x02ReceivePacket(
    std::uint32_t sessionId,
    std::uint32_t unknown)
{
    std::vector<std::uint8_t> payload(bahamut::protocol::map::kUnknown0x02ReceivePayloadSize, 0);
    payload[bahamut::protocol::map::kUnknown0x02ReceiveUnknownOffset]     = static_cast<std::uint8_t>(unknown & 0xFF);
    payload[bahamut::protocol::map::kUnknown0x02ReceiveUnknownOffset + 1] = static_cast<std::uint8_t>((unknown >> 8) & 0xFF);
    payload[bahamut::protocol::map::kUnknown0x02ReceiveUnknownOffset + 2] = static_cast<std::uint8_t>((unknown >> 16) & 0xFF);
    payload[bahamut::protocol::map::kUnknown0x02ReceiveUnknownOffset + 3] = static_cast<std::uint8_t>((unknown >> 24) & 0xFF);

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Unknown0x02),
        sessionId,
        payload);
}

std::optional<bahamut::protocol::SubPacket> BuildPingPacket(
    std::uint32_t sessionId,
    std::uint32_t pingTime)
{
    bahamut::protocol::ByteWriter payload(4);
    if (!payload.WriteUInt32(pingTime))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Ping),
        sessionId,
        payload.Bytes());
}

std::optional<bahamut::protocol::SubPacket> BuildPositionUpdatePacket(
    std::uint32_t sessionId,
    float         x,
    float         y,
    float         z)
{
    bahamut::protocol::ByteWriter payload(0x1A);
    if (!payload.WriteUInt64(0) || !payload.WriteFloat32(x) || !payload.WriteFloat32(y) ||
        !payload.WriteFloat32(z) || !payload.WriteFloat32(0.0F) || !payload.WriteUInt16(0))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::PositionUpdate),
        sessionId,
        payload.Bytes());
}

class ZoneRequestRuntime final : public bahamut::map::IMapLuaRuntime
{
public:
    std::uint32_t destinationZone = 184;

    bahamut::map::MapLuaRuntimeStatus CallPlayerHook(
        bahamut::map::MapLuaHookKind hook, bahamut::map::MapSession& session, std::uint32_t zone, std::string_view) override
    {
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
        change.destinationZoneId   = destinationZone;
        change.spawnType           = 1;
        change.destinationPosition = { 1.0F, 2.0F, 3.0F, 4.0F };
        status.runtimeActions.push_back(change);
        return status;
    }
};

class RequestPublicationProbe final : public bahamut::map::CppModule
{
public:
    inline static std::function<void()> beforePublication;

    void OnOutgoingSubPacket(const bahamut::protocol::SubPacket&) override
    {
        if (beforePublication)
        {
            std::exchange(beforePublication, {})();
        }
    }
};

BAHAMUT_REGISTER_CPP_MODULE(RequestPublicationProbe)

struct RequestPublicationProbeScope
{
    ~RequestPublicationProbeScope()
    {
        RequestPublicationProbe::beforePublication = {};
    }
};

struct RequestMapEndpoint
{
    bahamut::map::ZoneRegistry                  zones;
    ZoneRequestRuntime                          lua;
    bahamut::map::SeededMapRuntime              runtime{ zones, lua };
    bahamut::tests::harness::ScopedMapEndpoint  channelFixture{ runtime };
    bahamut::tests::harness::ScopedMapEndpoint& incoming = channelFixture;
    bahamut::tests::harness::ScopedMapEndpoint& outgoing = channelFixture;
    bahamut::map::IpcClient&                    client   = channelFixture.client;

    explicit RequestMapEndpoint(std::vector<std::uint32_t> ids)
    : zones(MakeZoneRegistry(std::move(ids)))
    {
    }

    template <typename Message>
    void Pump(const Message& message)
    {
        REQUIRE(incoming.Receive(incoming.Encode(message)));
        channelFixture.PumpIncoming();
    }

    std::vector<std::vector<std::uint8_t>> Drain()
    {
        std::vector<std::vector<std::uint8_t>> frames;
        std::vector<std::uint8_t>              frame;
        while (outgoing.TryTakePublished(frame))
        {
            frames.push_back(std::move(frame));
        }
        return frames;
    }

    void Produce(std::uint32_t sessionId, std::uint32_t destination)
    {
        lua.destinationZone = destination;
        const auto event    = bahamut::tests::harness::BuildEventStartPacket(
            sessionId, sessionId, bahamut::map::kStaticActorIdBase | 0x00000300U, 0, 0, 2, "requestZone", { 0x0F });
        const auto ping = BuildPingPacket(sessionId, 17);
        REQUIRE(event.has_value());
        REQUIRE(ping.has_value());
        const auto stream = MakeStream({ *event, *ping });
        REQUIRE(stream.has_value());
        Pump(bahamut::ipc::ClientPacketRelay{ sessionId, *stream });
    }
};

template <typename Message>
Message TakeMapLifecycleMessage(const std::vector<std::vector<std::uint8_t>>& frames)
{
    std::optional<Message> found;
    for (const auto& frame : frames)
    {
        if (const auto parsed = bahamut::tests::harness::EnvelopeBody<Message>(frame))
        {
            REQUIRE_FALSE(found.has_value());
            found = *parsed;
        }
        else
        {
            REQUIRE(bahamut::tests::harness::EnvelopeBody<bahamut::ipc::ClientBoundPackets>(frame).has_value());
        }
    }
    REQUIRE(found.has_value());
    return *found;
}

void TakeLoginConfirmation(
    bahamut::tests::harness::ScopedMapEndpoint& outgoing, std::uint32_t sessionId)
{
    std::vector<std::uint8_t> frame;
    REQUIRE(outgoing.TryTakePublished(frame));
    const auto confirm = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::SessionBeginConfirm>(frame);
    REQUIRE(confirm.has_value());
    REQUIRE(confirm->sessionId == sessionId);
    REQUIRE(confirm->errorCode == 0);
    REQUIRE_FALSE(confirm->requestId.Valid());
    REQUIRE_FALSE(bahamut::ipc::HasAirshipTransferContext(confirm->airshipTransfer));
}

// Captures every line SendProcessedResult logs at info/debug for one
// IpcClient::PumpIncoming call, so the per-tick log tiers (no-op,
// movement-only, meaningful) can be asserted directly.
// Logging runs through spdlog's async logger (see log.cpp InitializeLog), so
// a message posted at info/debug does not reach the ostream sink until the
// logger is flushed; ShutdownLog does that flush, hence Text() is captured
// in the destructor (after ShutdownLog) rather than on demand.
class IpcLogCapture
{
public:
    IpcLogCapture(bool debugIpc, std::string& output)
    : output_(output)
    {
        bahamut::common::LogSettings settings;
        settings.debugIpc = debugIpc;
        bahamut::common::SetActiveLogSettings(settings);

        std::error_code       errorCode;
        std::filesystem::path logDir = std::filesystem::temp_directory_path() / "bahamut_ipc_client_tests";
        std::filesystem::create_directories(logDir, errorCode);
        bahamut::common::InitializeLog("ipcclientlogcapture", (logDir / "ipc-client-tests.log").string());
        bahamut::common::SetPattern(bahamut::common::ActiveLogSettings().pattern);

        capture_.emplace();
    }

    ~IpcLogCapture()
    {
        bahamut::common::ShutdownLog();
        output_ = capture_->Text();
        capture_.reset();
        bahamut::common::SetActiveLogSettings(bahamut::common::LogSettings{});
    }

    IpcLogCapture(const IpcLogCapture&)            = delete;
    IpcLogCapture& operator=(const IpcLogCapture&) = delete;

private:
    std::string&                             output_;
    std::optional<bahamut::test::LogCapture> capture_;
};

void AppendLuaNil(std::vector<std::uint8_t>& bytes)
{
    bytes.push_back(0x05);
}

void AppendLuaUInt32(std::vector<std::uint8_t>& bytes, std::uint32_t value)
{
    bytes.push_back(0x00);
    bytes.push_back(static_cast<std::uint8_t>((value >> 24) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>((value >> 16) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>(value & 0xFF));
}

void AppendLuaEnd(std::vector<std::uint8_t>& bytes)
{
    bytes.push_back(0x0F);
}

bool SubPacketsMatchIgnoringTimestamp(
    const std::vector<bahamut::protocol::SubPacket>& lhs,
    const std::vector<bahamut::protocol::SubPacket>& rhs)
{
    if (lhs.size() != rhs.size())
    {
        return false;
    }

    for (std::size_t index = 0; index < lhs.size(); ++index)
    {
        const bahamut::protocol::SubPacket& left  = lhs[index];
        const bahamut::protocol::SubPacket& right = rhs[index];

        if (left.header.type != right.header.type || left.header.sourceId != right.header.sourceId || left.header.targetId != right.header.targetId || left.payload != right.payload || left.gameMessage.has_value() != right.gameMessage.has_value())
        {
            return false;
        }

        if (left.gameMessage.has_value() && (left.gameMessage->opcode != right.gameMessage->opcode || left.gameMessage->unknown5 != right.gameMessage->unknown5 || left.gameMessage->unknown6 != right.gameMessage->unknown6))
        {
            return false;
        }
    }

    return true;
}

TEST_CASE("Map IPC SessionBegin creates the login session and a ping relay returns a Pong", "[map][ipc-client]")
{
    constexpr std::uint32_t kSessionId = 0x100;
    constexpr std::uint32_t kPingTime  = 0x11223344;

    std::optional<bahamut::protocol::SubPacket> ping = BuildPingPacket(kSessionId, kPingTime);
    BAHAMUT_REQUIRE(ping.has_value(), "ping packet should build");

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    bahamut::tests::harness::ScopedMapEndpoint channelFixture{ runtime };
    auto&                                      incoming = channelFixture;
    auto&                                      outgoing = channelFixture;
    channelFixture.AttachExisting();

    incoming.Receive(incoming.Encode(bahamut::ipc::SessionBegin{ kSessionId, true, 0, 1 }));
    channelFixture.PumpIncoming();
    TakeLoginConfirmation(outgoing, kSessionId);

    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(kSessionId);
    BAHAMUT_REQUIRE((session != nullptr && session->isLogin), "SessionBegin should create the login session");

    std::vector<std::uint8_t> sessionBeginMessage;
    BAHAMUT_REQUIRE(outgoing.TryTakePublished(sessionBeginMessage), "a bare SessionBegin should leave a ClientBoundPackets envelope");

    std::optional<bahamut::ipc::ClientBoundPackets> sessionBeginEnvelope =
        bahamut::tests::harness::EnvelopeBody<bahamut::ipc::ClientBoundPackets>(sessionBeginMessage);
    BAHAMUT_REQUIRE((sessionBeginEnvelope.has_value() && sessionBeginEnvelope->sessionId == kSessionId && sessionBeginEnvelope->stream.empty()), "a bare SessionBegin should leave an EMPTY-stream ClientBoundPackets envelope");

    std::optional<std::vector<std::uint8_t>> pingRelayStream = MakeStream({ *ping });
    BAHAMUT_REQUIRE(pingRelayStream.has_value(), "ping relay stream should build");

    incoming.Receive(incoming.Encode(
        bahamut::ipc::ClientPacketRelay{ kSessionId, *pingRelayStream }));
    channelFixture.PumpIncoming();

    std::vector<std::uint8_t> outgoingMessage;
    BAHAMUT_REQUIRE(outgoing.TryTakePublished(outgoingMessage), "ping relay should leave a ClientBoundPackets message");

    std::optional<bahamut::ipc::ClientBoundPackets> clientBound =
        bahamut::tests::harness::EnvelopeBody<bahamut::ipc::ClientBoundPackets>(outgoingMessage);
    BAHAMUT_REQUIRE((clientBound.has_value() && clientBound->sessionId == kSessionId), "outgoing message should decode as ClientBoundPackets for the triggering session");

    bahamut::protocol::SubPacketStreamParseResult ipcParsed =
        bahamut::protocol::ParseSubPacketStream(clientBound->stream);
    std::optional<bahamut::protocol::SubPacket> expectedPong =
        bahamut::protocol::map::BuildPongPacket(kSessionId, kPingTime);
    if (expectedPong.has_value() && expectedPong->header.targetId == 0)
    {
        expectedPong->header.targetId = kSessionId;
    }

    BAHAMUT_REQUIRE((ipcParsed.Succeeded() && ipcParsed.packets.size() == 1), "ipc client-bound stream should parse to exactly the Pong reply");
    BAHAMUT_REQUIRE(expectedPong.has_value(), "expected pong reference packet should build");
    BAHAMUT_REQUIRE(SubPacketsMatchIgnoringTimestamp(ipcParsed.packets, { *expectedPong }), "ipc client-bound stream should match the deterministic Pong reply (up to the wall-clock stamp)");
}

TEST_CASE("Map IPC SessionLinkDead for an unknown session leaves no envelope", "[map][ipc-client]")
{
    constexpr std::uint32_t kSessionId = 0x999;

    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    bahamut::tests::harness::ScopedMapEndpoint channelFixture{ runtime };
    auto&                                      incoming = channelFixture;
    auto&                                      outgoing = channelFixture;
    channelFixture.AttachExisting();

    incoming.Receive(incoming.Encode(bahamut::ipc::SessionLinkDead{ kSessionId, true }));
    channelFixture.PumpIncoming();

    std::vector<std::uint8_t> envelopeMessage;
    BAHAMUT_REQUIRE(!outgoing.TryTakePublished(envelopeMessage), "an unknown-session SessionLinkDead should leave zero envelopes");
}

TEST_CASE("Map IPC client packet relay reaches the runtime", "[map][ipc-client]")
{
    constexpr std::uint32_t kSessionId = 0x200;

    bahamut::map::CharacterCore sessionCharacter = MakeCharacter();
    sessionCharacter.id                          = kSessionId;
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(std::move(sessionCharacter));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    bahamut::tests::harness::ScopedMapEndpoint channelFixture{ runtime };
    auto&                                      incoming = channelFixture;
    auto&                                      outgoing = channelFixture;
    channelFixture.AttachExisting();

    incoming.Receive(incoming.Encode(bahamut::ipc::SessionBegin{ kSessionId, true, 0, 1 }));
    channelFixture.PumpIncoming();
    TakeLoginConfirmation(outgoing, kSessionId);

    std::vector<std::uint8_t> setupMessage;
    static_cast<void>(outgoing.TryTakePublished(setupMessage));

    std::optional<bahamut::protocol::SubPacket> request =
        BuildUnknown0x02ReceivePacket(kSessionId, 0x11223344);
    BAHAMUT_REQUIRE(request.has_value(), "unknown 0x02 packet should build");

    std::optional<std::vector<std::uint8_t>> requestStream = MakeStream({ *request });
    BAHAMUT_REQUIRE(requestStream.has_value(), "unknown 0x02 stream should build");

    incoming.Receive(incoming.Encode(
        bahamut::ipc::ClientPacketRelay{ kSessionId, *requestStream }));
    channelFixture.PumpIncoming();

    std::vector<std::uint8_t> outgoingMessage;
    BAHAMUT_REQUIRE(outgoing.TryTakePublished(outgoingMessage), "unknown 0x02 relay should leave a ClientBoundPackets message");

    std::optional<bahamut::ipc::ClientBoundPackets> clientBound =
        bahamut::tests::harness::EnvelopeBody<bahamut::ipc::ClientBoundPackets>(outgoingMessage);
    BAHAMUT_REQUIRE(clientBound.has_value(), "unknown 0x02 relay outgoing message should decode as ClientBoundPackets");

    bahamut::protocol::SubPacketStreamParseResult parsed =
        bahamut::protocol::ParseSubPacketStream(clientBound->stream);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(kSessionId);

    BAHAMUT_REQUIRE((parsed.Succeeded() && parsed.packets.size() == 1), "unknown 0x02 relay should produce exactly one client-bound packet");
    BAHAMUT_REQUIRE(HasOpcode(parsed.packets[0], bahamut::protocol::MapServerOpcode::Unknown0x02), "unknown 0x02 relay should queue _0x02Packet");
    BAHAMUT_REQUIRE((session != nullptr && session->lastUnknown0x02Unknown == 0x11223344), "unknown 0x02 relay should reach the runtime and store the unknown field");
}

TEST_CASE("Map IPC SessionEnd leaves a typed SessionEndConfirm and removes the session", "[map][ipc-client]")
{
    constexpr std::uint32_t kSessionId = 0x300;

    bahamut::map::CharacterCore sessionCharacter = MakeCharacter();
    sessionCharacter.id                          = kSessionId;
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(std::move(sessionCharacter));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    bahamut::tests::harness::ScopedMapEndpoint channelFixture{ runtime };
    auto&                                      incoming = channelFixture;
    auto&                                      outgoing = channelFixture;
    channelFixture.AttachExisting();

    const auto begin = MakeWorldFixtureBegin(kSessionId);
    REQUIRE(begin.worldRegistrationGeneration != 0);
    incoming.Receive(incoming.Encode(begin));
    channelFixture.PumpIncoming();
    TakeLoginConfirmation(outgoing, kSessionId);

    std::vector<std::uint8_t> setupMessage;
    static_cast<void>(outgoing.TryTakePublished(setupMessage));

    bahamut::ipc::ZoneTransferDestination destination{ 184, 1, 1.0F, 2.0F, 3.0F, 4.0F };
    incoming.Receive(incoming.Encode(bahamut::ipc::SessionEnd{ kSessionId, destination, begin.worldRegistrationGeneration, {}, { 1, 1 } }));
    channelFixture.PumpIncoming();

    std::vector<std::uint8_t>       outgoingMessage;
    bool                            foundConfirm = false;
    bahamut::ipc::SessionEndConfirm confirm{};
    while (outgoing.TryTakePublished(outgoingMessage))
    {
        std::optional<bahamut::ipc::SessionEndConfirm> parsed =
            bahamut::tests::harness::EnvelopeBody<bahamut::ipc::SessionEndConfirm>(outgoingMessage);
        if (parsed.has_value())
        {
            confirm      = *parsed;
            foundConfirm = true;
        }
    }

    BAHAMUT_REQUIRE(foundConfirm, "SessionEnd should leave a typed SessionEndConfirm on the outgoing queue");
    BAHAMUT_REQUIRE(confirm.sessionId == kSessionId, "SessionEndConfirm should carry the triggering session id");
    BAHAMUT_REQUIRE(confirm.destinationZone == 184, "SessionEndConfirm should carry the destination zone");
    BAHAMUT_REQUIRE(confirm.worldRegistrationGeneration == begin.worldRegistrationGeneration, "Map confirmation should echo the World registration identity");
    BAHAMUT_REQUIRE(!runtime.Sessions().Contains(kSessionId), "SessionEnd should remove the map session from the runtime");
}

TEST_CASE("Map IPC drops an unexpected world-bound message without runtime effect", "[map][ipc-client]")
{
    constexpr std::uint32_t kSessionId = 0x400;

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    bahamut::tests::harness::ScopedMapEndpoint channelFixture{ runtime };
    auto&                                      incoming = channelFixture;
    auto&                                      outgoing = channelFixture;
    channelFixture.AttachExisting();

    incoming.Receive(incoming.Encode(
        bahamut::ipc::PartyInvite{ kSessionId, 1, "Rogue", 0x99 }));
    channelFixture.PumpIncoming();

    std::vector<std::uint8_t> outgoingMessage;
    BAHAMUT_REQUIRE(!runtime.Sessions().Contains(kSessionId), "an unexpected map->world-only type must never reach the runtime");
    BAHAMUT_REQUIRE(!outgoing.TryTakePublished(outgoingMessage), "an unexpected map->world-only type must be dropped, not echoed back");
}

TEST_CASE("Map IPC failed TradeSync sends a world rollback then the client-bound envelope", "[map][ipc-client]")
{
    constexpr std::uint32_t kSessionId = 0x510;

    bahamut::map::CharacterCore sessionCharacter = MakeCharacter();
    sessionCharacter.id                          = kSessionId;
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(std::move(sessionCharacter));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    bahamut::tests::harness::ScopedMapEndpoint channelFixture{ runtime };
    auto&                                      incoming = channelFixture;
    auto&                                      outgoing = channelFixture;
    channelFixture.AttachExisting();

    incoming.Receive(incoming.Encode(bahamut::ipc::SessionBegin{ kSessionId, true, 0, 1 }));
    channelFixture.PumpIncoming();
    TakeLoginConfirmation(outgoing, kSessionId);

    std::vector<std::uint8_t> setupMessage;
    static_cast<void>(outgoing.TryTakePublished(setupMessage));

    incoming.Receive(incoming.Encode(
        bahamut::ipc::TradeSync{ 42, kSessionId, 0x511 }));
    channelFixture.PumpIncoming();

    std::vector<std::uint8_t> outgoingMessage;
    BAHAMUT_REQUIRE(outgoing.TryTakePublished(outgoingMessage), "a failed TradeSync should send a world rollback");

    std::optional<bahamut::ipc::TradeCancel> rollback =
        bahamut::tests::harness::EnvelopeBody<bahamut::ipc::TradeCancel>(outgoingMessage);
    BAHAMUT_REQUIRE((rollback.has_value() && rollback->sessionId == kSessionId && rollback->relationGroupId == 42), "the failed TradeSync rollback should identify the rejected relation");

    BAHAMUT_REQUIRE(outgoing.TryTakePublished(outgoingMessage), "a failed TradeSync should still leave its client-bound envelope");
    BAHAMUT_REQUIRE(bahamut::tests::harness::EnvelopeBody<bahamut::ipc::ClientBoundPackets>(outgoingMessage).has_value(), "the second failed TradeSync message should be client-bound");
    BAHAMUT_REQUIRE(!outgoing.TryTakePublished(outgoingMessage), "a failed TradeSync should leave only rollback and client-bound messages");
}

TEST_CASE("Map IPC TradeSync stamps game messages with server time", "[map][ipc-client]")
{
    constexpr std::uint32_t kHostSessionId   = 0x510;
    constexpr std::uint32_t kGuestSessionId  = 0x511;
    constexpr std::uint64_t kRelationGroupId = 0x8000000000000042ULL;

    bahamut::map::CharacterCore host = MakeCharacter();
    host.id                          = kHostSessionId;
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.emplace_back(
        bahamut::test::TestChar::Create(std::move(host)));
    bahamut::map::CharacterCore guest = MakeCharacter();
    guest.id                          = kGuestSessionId;
    characterFixtures.emplace_back(
        bahamut::test::TestChar::Create(std::move(guest)));

    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    bahamut::tests::harness::ScopedMapEndpoint channelFixture{ runtime };
    auto&                                      incoming = channelFixture;
    auto&                                      outgoing = channelFixture;
    channelFixture.AttachExisting();

    std::vector<std::uint8_t> outgoingMessage;
    for (const std::uint32_t sessionId : { kHostSessionId, kGuestSessionId })
    {
        incoming.Receive(incoming.Encode(
            bahamut::ipc::SessionBegin{ sessionId, true, 0, 1 }));
        channelFixture.PumpIncoming();
        TakeLoginConfirmation(outgoing, sessionId);
        BAHAMUT_REQUIRE(outgoing.TryTakePublished(outgoingMessage), "trade timestamp setup should emit a session envelope");
    }

    incoming.Receive(incoming.Encode(
        bahamut::ipc::TradeSync{ kRelationGroupId, kHostSessionId, kGuestSessionId }));
    channelFixture.PumpIncoming();
    BAHAMUT_REQUIRE((outgoing.TryTakePublished(outgoingMessage) && runtime.Inventory().IsTrading(kHostSessionId)), "trade timestamp setup should start the relation");

    const auto before = static_cast<std::uint32_t>(
        std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch())
            .count());
    incoming.Receive(incoming.Encode(
        bahamut::ipc::TradeSync{ kRelationGroupId, kHostSessionId, kGuestSessionId, true }));
    channelFixture.PumpIncoming();
    const auto after = static_cast<std::uint32_t>(
        std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch())
            .count());

    BAHAMUT_REQUIRE(outgoing.TryTakePublished(outgoingMessage), "trade cancellation should emit a client-bound envelope");
    std::optional<bahamut::ipc::ClientBoundPackets> envelope =
        bahamut::tests::harness::EnvelopeBody<bahamut::ipc::ClientBoundPackets>(
            outgoingMessage);
    BAHAMUT_REQUIRE(envelope.has_value(), "trade cancellation should use a client-bound envelope");

    bahamut::protocol::SubPacketStreamParseResult parsed =
        bahamut::protocol::ParseSubPacketStream(envelope->stream);
    BAHAMUT_REQUIRE((parsed.Succeeded() && !parsed.packets.empty()), "trade cancellation should contain parseable cleanup packets");

    bool foundGameMessage = false;
    for (const bahamut::protocol::SubPacket& packet : parsed.packets)
    {
        if (!packet.gameMessage.has_value())
        {
            continue;
        }
        foundGameMessage = true;
        BAHAMUT_REQUIRE((packet.gameMessage->timestamp >= before && packet.gameMessage->timestamp <= after), "TradeSync game timestamp should use current Unix seconds");
    }

    BAHAMUT_REQUIRE(foundGameMessage, "trade cancellation should include timestamped game messages");
}

TEST_CASE("Map IPC boot grace never ends sessions before the world is heard", "[map][ipc-client]")
{
    constexpr std::uint32_t kSessionId = 0xA00;

    bahamut::map::CharacterCore sessionCharacter = MakeCharacter();
    sessionCharacter.id                          = kSessionId;
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(std::move(sessionCharacter));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    static_cast<void>(runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ kSessionId, true, 0, 1 }));
    BAHAMUT_REQUIRE(runtime.Sessions().Contains(kSessionId), "boot-grace fixture session should exist before the tick");

    bahamut::tests::harness::ScopedMapEndpoint channelFixture{ runtime };
    channelFixture.AttachExisting();

    channelFixture.TickPeerLiveness(bahamut::ipc::kIpcPeerTimeoutMillis * 1000);

    BAHAMUT_REQUIRE(runtime.Sessions().Contains(kSessionId), "a client that has never heard from world must never end sessions (boot grace)");
}

TEST_CASE("Map IPC peer liveness refresh delays the timeout and then ends sessions without a confirm", "[map][ipc-client]")
{
    constexpr std::uint32_t kSessionId   = 0xA10;
    constexpr std::uint64_t kStartMillis = 1'000'000;

    bahamut::map::CharacterCore sessionCharacter = MakeCharacter();
    sessionCharacter.id                          = kSessionId;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(sessionCharacter));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry);

    bahamut::tests::harness::ScopedMapEndpoint channelFixture{ runtime };
    auto&                                      incoming = channelFixture;
    auto&                                      outgoing = channelFixture;
    channelFixture.AttachExisting();

    const auto begin = MakeWorldFixtureBegin(kSessionId);
    REQUIRE(begin.worldRegistrationGeneration != 0);
    incoming.Receive(incoming.Encode(begin));
    channelFixture.PumpIncoming(kStartMillis);
    TakeLoginConfirmation(outgoing, kSessionId);

    std::vector<std::uint8_t> setupMessage;
    static_cast<void>(outgoing.TryTakePublished(setupMessage));

    incoming.Receive(incoming.Encode(bahamut::ipc::Heartbeat{}));
    channelFixture.PumpIncoming(kStartMillis + 1);

    std::vector<std::uint8_t> heartbeatEnvelope;
    BAHAMUT_REQUIRE(!outgoing.TryTakePublished(heartbeatEnvelope), "Heartbeat must not leave a ClientBoundPackets envelope");

    channelFixture.TickPeerLiveness(kStartMillis + bahamut::ipc::kIpcPeerTimeoutMillis);
    BAHAMUT_REQUIRE(runtime.Sessions().Contains(kSessionId), "a refreshed liveness clock must not end the session at the original (pre-refresh) deadline");

    const std::size_t positionSavesBeforeTeardown =
        characterInterface.db.callsMatching(bahamut::map::kSavePlayerPositionSql).size();

    std::vector<std::uint8_t> staleHeartbeat;
    while (outgoing.TryTakePublished(staleHeartbeat))
    {
    }

    channelFixture.TickPeerLiveness(kStartMillis + 1 + bahamut::ipc::kIpcPeerTimeoutMillis);

    const std::size_t positionSavesAfterTeardown =
        characterInterface.db.callsMatching(bahamut::map::kSavePlayerPositionSql).size();

    bool                      sawSessionEndConfirm = false;
    std::vector<std::uint8_t> envelope;
    while (outgoing.TryTakePublished(envelope))
    {
        if (bahamut::tests::harness::EnvelopeBody<bahamut::ipc::SessionEndConfirm>(envelope).has_value())
        {
            sawSessionEndConfirm = true;
        }
    }

    BAHAMUT_REQUIRE(!runtime.Sessions().Contains(kSessionId), "a tick past the refreshed timeout must end every live session");
    BAHAMUT_REQUIRE(positionSavesAfterTeardown > positionSavesBeforeTeardown, "peer-loss teardown must persist the character's position, proving the real session-end path ran");
    BAHAMUT_REQUIRE(!sawSessionEndConfirm, "peer-loss teardown must not push a SessionEndConfirm onto the outbound channel");
}

TEST_CASE("Map IPC heartbeat is sent at the cadence interval", "[map][ipc-client]")
{
    constexpr std::uint64_t kStartMillis = 5'000'000;

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    bahamut::tests::harness::ScopedMapEndpoint channelFixture{ runtime };
    auto&                                      outgoing = channelFixture;
    channelFixture.AttachExisting();

    channelFixture.TickPeerLiveness(kStartMillis);

    std::vector<std::uint8_t> firstHeartbeat;
    BAHAMUT_REQUIRE(outgoing.TryTakePublished(firstHeartbeat), "the first ever tick should send a Heartbeat");
    BAHAMUT_REQUIRE(bahamut::tests::harness::EnvelopeBody<bahamut::ipc::Heartbeat>(firstHeartbeat).has_value(), "the sent message should decode as Heartbeat");

    channelFixture.TickPeerLiveness(kStartMillis + bahamut::ipc::kIpcHeartbeatIntervalMillis - 1);
    std::vector<std::uint8_t> tooSoon;
    BAHAMUT_REQUIRE(!outgoing.TryTakePublished(tooSoon), "a tick before the cadence elapses must not send another Heartbeat");

    channelFixture.TickPeerLiveness(kStartMillis + bahamut::ipc::kIpcHeartbeatIntervalMillis);
    std::vector<std::uint8_t> secondHeartbeat;
    BAHAMUT_REQUIRE(outgoing.TryTakePublished(secondHeartbeat), "a tick at the cadence boundary should send another Heartbeat");
}

// Failed hooks must still return the EndEvent already produced by the runtime.
TEST_CASE("Map IPC event start hook failure still delivers EndEvent", "[map][ipc-client]")
{
    constexpr std::uint32_t kSessionId     = 0x100;
    const std::uint32_t     commandActorId = bahamut::map::kStaticActorIdBase | 0x00007701U;

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    bahamut::lua::LuaHost      host(std::filesystem::current_path() / "scripts");

    const std::vector<bahamut::map::StaticActorEntry> staticActorEntries = {
        { commandActorId, "CheckCommand", bahamut::map::StaticActorKind::Command }
    };
    bahamut::map::StaticActorsBuildResult staticActors =
        bahamut::map::BuildStaticActors(staticActorEntries);
    BAHAMUT_REQUIRE(staticActors.Succeeded(), "event-hook-failure test static actor catalog should build");

    bahamut::map::LuaHostMapRuntime luaRuntime(
        host,
        bahamut::map::BuildMapLuaStaticActorEntries(staticActors.actors),
        {});
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    bahamut::tests::harness::ScopedMapEndpoint channelFixture{ runtime };
    auto&                                      incoming = channelFixture;
    auto&                                      outgoing = channelFixture;
    channelFixture.AttachExisting();

    incoming.Receive(incoming.Encode(bahamut::ipc::SessionBegin{ kSessionId, true, 0, 1 }));
    channelFixture.PumpIncoming();
    TakeLoginConfirmation(outgoing, kSessionId);

    std::vector<std::uint8_t> setupMessage;
    static_cast<void>(outgoing.TryTakePublished(setupMessage));

    std::vector<std::uint8_t> tail;
    AppendLuaNil(tail);
    AppendLuaNil(tail);
    AppendLuaNil(tail);
    AppendLuaNil(tail);
    AppendLuaUInt32(tail, commandActorId);
    AppendLuaEnd(tail);

    std::optional<bahamut::protocol::SubPacket> eventStart =
        bahamut::tests::harness::BuildEventStartPacket(kSessionId, kSessionId, commandActorId, 0x410, 0x510, 0, "commandContent", tail);
    BAHAMUT_REQUIRE(eventStart.has_value(), "event-hook-failure test EventStart packet should build");

    std::optional<std::vector<std::uint8_t>> eventStartStream = MakeStream({ *eventStart });
    BAHAMUT_REQUIRE(eventStartStream.has_value(), "event-hook-failure test EventStart stream should build");

    incoming.Receive(incoming.Encode(
        bahamut::ipc::ClientPacketRelay{ kSessionId, *eventStartStream }));
    channelFixture.PumpIncoming();

    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(kSessionId);

    std::vector<std::uint8_t> outgoingMessage;
    BAHAMUT_REQUIRE(outgoing.TryTakePublished(outgoingMessage), "a raising event-start hook should still leave a ClientBoundPackets envelope");

    std::vector<std::uint8_t> extraMessage;
    BAHAMUT_REQUIRE(!outgoing.TryTakePublished(extraMessage), "a raising event-start hook should leave exactly one envelope");

    std::optional<bahamut::ipc::ClientBoundPackets> clientBound =
        bahamut::tests::harness::EnvelopeBody<bahamut::ipc::ClientBoundPackets>(outgoingMessage);
    BAHAMUT_REQUIRE((clientBound.has_value() && clientBound->sessionId == kSessionId), "the failure-path envelope should decode as ClientBoundPackets for the triggering session");

    bahamut::protocol::SubPacketStreamParseResult parsed =
        bahamut::protocol::ParseSubPacketStream(clientBound->stream);

    std::optional<bahamut::protocol::SubPacket> expectedEndEvent =
        bahamut::protocol::map::BuildEndEventPacket(kSessionId, commandActorId, "commandContent", 0);
    if (expectedEndEvent.has_value())
    {
        expectedEndEvent->header.targetId = kSessionId;
    }

    BAHAMUT_REQUIRE((parsed.Succeeded() && parsed.packets.size() == 1), "a raising event-start hook should still deliver exactly one client-bound packet");
    BAHAMUT_REQUIRE(HasOpcode(parsed.packets[0], bahamut::protocol::MapServerOpcode::EndEvent), "a raising event-start hook should unlock the client with EndEvent");
    BAHAMUT_REQUIRE(expectedEndEvent.has_value(), "expected EndEvent reference packet should build");
    BAHAMUT_REQUIRE(SubPacketsMatchIgnoringTimestamp(parsed.packets, { *expectedEndEvent }), "the EndEvent should carry the request's own owner actor id and event name");
    BAHAMUT_REQUIRE((session != nullptr && session->currentEventOwner == 0 && session->currentEventName.empty()), "the session should not stay event-locked after the hook failure unlocks the client");
}

// A tick that reads nothing and produces nothing (bytesRead=0, no events, no
// sends, no zone-in work) must not log at all -- neither the info summary
// nor the debug opcode trail.
TEST_CASE("Map IPC no-op tick logs nothing", "[map][ipc-client]")
{
    constexpr std::uint32_t kSessionId = 0x500;
    auto                    character  = MakeCharacter();
    character.id                       = kSessionId;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));

    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    bahamut::tests::harness::ScopedMapEndpoint channelFixture{ runtime };
    auto&                                      incoming = channelFixture;
    channelFixture.Deliver(bahamut::ipc::SessionBegin{ kSessionId, true, 0, 1 });
    static_cast<void>(channelFixture.TakePublished());

    std::string capturedText;
    {
        IpcLogCapture capture(/*debugIpc=*/true, capturedText);

        incoming.Receive(incoming.Encode(bahamut::ipc::MapDrainPendingSends{ kSessionId }));
        channelFixture.PumpIncoming();
    }

    BAHAMUT_REQUIRE(capturedText.empty(), "a no-op drain tick (nothing pending) must log nothing at any level");
}

// A tick whose only events are bare position updates, with nothing sent to
// the client or world, must log nothing at info (the --full-hex debug trail
// already covers this when wanted); the debug opcode trail must also stay
// suppressed since it has no opcodes to report.
TEST_CASE("Map IPC movement-only tick logs nothing at info", "[map][ipc-client]")
{
    constexpr std::uint32_t kSessionId = 0x510;

    bahamut::map::CharacterCore sessionCharacter = MakeCharacter();
    sessionCharacter.id                          = kSessionId;
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(std::move(sessionCharacter));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    bahamut::tests::harness::ScopedMapEndpoint channelFixture{ runtime };
    auto&                                      incoming = channelFixture;
    auto&                                      outgoing = channelFixture;
    channelFixture.AttachExisting();

    incoming.Receive(incoming.Encode(bahamut::ipc::SessionBegin{ kSessionId, true, 0, 1 }));
    channelFixture.PumpIncoming();
    TakeLoginConfirmation(outgoing, kSessionId);

    std::vector<std::uint8_t> setupMessage;
    static_cast<void>(outgoing.TryTakePublished(setupMessage));

    std::optional<bahamut::protocol::SubPacket> positionUpdate =
        BuildPositionUpdatePacket(kSessionId, 1.0F, 2.0F, 3.0F);
    BAHAMUT_REQUIRE(positionUpdate.has_value(), "position update packet should build");

    std::optional<std::vector<std::uint8_t>> positionStream = MakeStream({ *positionUpdate });
    BAHAMUT_REQUIRE(positionStream.has_value(), "position update stream should build");

    std::string capturedText;
    {
        // debugIpc on: proves the opcode trail is suppressed because it has
        // nothing to report, not merely because the debug category is off.
        IpcLogCapture capture(/*debugIpc=*/true, capturedText);

        incoming.Receive(incoming.Encode(
            bahamut::ipc::ClientPacketRelay{ kSessionId, *positionStream }));
        channelFixture.PumpIncoming();
    }

    BAHAMUT_REQUIRE(capturedText.find("ipc: request from") == std::string::npos, "a movement-only tick must not log the info summary line");
    BAHAMUT_REQUIRE(capturedText.find("ipc: opcode trail") == std::string::npos, "a movement-only tick must not log the opcode trail (nothing to report)");
}

// A tick that actually sends something to the client must log a compact
// info line naming only the non-zero fields -- proving both that the line
// still appears when it matters and that zero-valued fields (backendSends,
// zoneInPlans, etc.) are omitted.
TEST_CASE("Map IPC meaningful tick logs a compact line with zero fields omitted", "[map][ipc-client]")
{
    constexpr std::uint32_t kSessionId = 0x520;

    bahamut::map::CharacterCore sessionCharacter = MakeCharacter();
    sessionCharacter.id                          = kSessionId;
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(std::move(sessionCharacter));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    bahamut::tests::harness::ScopedMapEndpoint channelFixture{ runtime };
    auto&                                      incoming = channelFixture;
    auto&                                      outgoing = channelFixture;
    channelFixture.AttachExisting();

    incoming.Receive(incoming.Encode(bahamut::ipc::SessionBegin{ kSessionId, true, 0, 1 }));
    channelFixture.PumpIncoming();
    TakeLoginConfirmation(outgoing, kSessionId);

    std::vector<std::uint8_t> setupMessage;
    static_cast<void>(outgoing.TryTakePublished(setupMessage));

    std::optional<bahamut::protocol::SubPacket> request =
        BuildUnknown0x02ReceivePacket(kSessionId, 0x11223344);
    BAHAMUT_REQUIRE(request.has_value(), "unknown 0x02 packet should build");

    std::optional<std::vector<std::uint8_t>> requestStream = MakeStream({ *request });
    BAHAMUT_REQUIRE(requestStream.has_value(), "unknown 0x02 stream should build");

    std::string capturedText;
    {
        IpcLogCapture capture(/*debugIpc=*/false, capturedText);

        incoming.Receive(incoming.Encode(
            bahamut::ipc::ClientPacketRelay{ kSessionId, *requestStream }));
        channelFixture.PumpIncoming();
    }

    BAHAMUT_REQUIRE(capturedText.find("ipc: request from") != std::string::npos, "a tick that sends something to the client must log the info summary line");
    BAHAMUT_REQUIRE(capturedText.find("clientSends=1") != std::string::npos, "the summary line must report the one client send");
    BAHAMUT_REQUIRE(capturedText.find("backendSends=") == std::string::npos, "a zero-valued field (backendSends) must be omitted from the summary line");
    BAHAMUT_REQUIRE(capturedText.find("zoneInPlans=") == std::string::npos, "a zero-valued field (zoneInPlans) must be omitted from the summary line");
    BAHAMUT_REQUIRE(capturedText.find("zoneInIntents=") == std::string::npos, "a zero-valued field (zoneInIntents) must be omitted from the summary line");
    BAHAMUT_REQUIRE(capturedText.find("deferredZoneInIntents=") == std::string::npos, "a zero-valued field (deferredZoneInIntents) must be omitted from the summary line");
}

} // namespace

TEST_CASE("actual World producers traverse typed Map End and World confirmation", "[map][ipc][session][ipc-client]")
{
    constexpr std::uint32_t sessionId = 0x300;
    auto                    character = MakeCharacter();
    character.id                      = sessionId;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
    auto                                                      zones = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zones);
    bahamut::world::WorldClientSessionRegistry                world;
    const auto                                                routes       = MakeWorldFixtureRoutes();
    const auto                                                sessionFrame = MakeWorldFixtureSessionIdFrame(sessionId);
    REQUIRE(sessionFrame.has_value());
    bahamut::tests::harness::ScopedWorldEndpoint::BindRegistry(world, routes);
    const auto admit = [&]()
    {
        const auto plan = world.ApplySessionId(*sessionFrame, bahamut::protocol::ConnectionType::Zone, 23001, routes);
        REQUIRE(plan.Succeeded());
        REQUIRE(plan.backendSend.has_value());
        return std::get<bahamut::ipc::SessionBegin>(plan.backendSend->message);
    };
    bahamut::tests::harness::ScopedMapEndpoint channelFixture{ runtime };
    auto&                                      incoming = channelFixture;
    auto&                                      outgoing = channelFixture;
    channelFixture.AttachExisting();
    const auto pump = [&](const auto& message)
    {
        incoming.Receive(incoming.Encode(message));
        channelFixture.PumpIncoming();
    };
    const auto drain = [&]()
    {
        std::vector<std::uint8_t> ignored;
        while (outgoing.TryTakePublished(ignored))
        {
        }
    };
    const auto confirmSessionEnd = [&](const bahamut::ipc::SessionEnd& end)
    {
        pump(end);
        std::optional<bahamut::ipc::SessionEndConfirm> confirmation;
        std::vector<std::uint8_t>                      frame;
        while (outgoing.TryTakePublished(frame))
        {
            if (const auto parsed = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::SessionEndConfirm>(frame))
            {
                REQUIRE_FALSE(confirmation.has_value());
                confirmation = parsed;
            }
        }
        REQUIRE(confirmation.has_value());
        CHECK(confirmation->worldRegistrationGeneration == end.worldRegistrationGeneration);
        CHECK(confirmation->errorCode == 0U);
        CHECK(confirmation->destinationZone == end.destination.destinationZoneId);
        REQUIRE(world.ApplyBackendSessionEndConfirm(*confirmation, routes).Succeeded());
    };
    // A World registration that never reaches this Map still needs a no-writer confirmation.
    static_cast<void>(admit());
    const auto absentTeardown = world.ApplyClientDisconnect(sessionId);
    REQUIRE(absentTeardown.backendSend.has_value());
    confirmSessionEnd(std::get<bahamut::ipc::SessionEnd>(absentTeardown.backendSend->message));
    CHECK_FALSE(runtime.Sessions().Contains(sessionId));

    const auto oldBegin = admit();
    pump(oldBegin);
    drain();
    const auto oldTeardown = world.ApplyClientDisconnect(sessionId);
    REQUIRE(oldTeardown.backendSend.has_value());
    const auto oldEnd = std::get<bahamut::ipc::SessionEnd>(oldTeardown.backendSend->message);
    confirmSessionEnd(oldEnd);
    CHECK_FALSE(runtime.Sessions().Contains(sessionId));

    const auto currentBegin = admit();
    REQUIRE(currentBegin.worldRegistrationGeneration != oldBegin.worldRegistrationGeneration);
    const bahamut::ipc::ZoneTransferDestination destination{ 184, 1, 1.0F, 2.0F, 3.0F, 4.0F };
    const auto                                  transfer = world.ApplyBackendWorldRequestZoneChange({ sessionId, destination, 0, {}, { 1, 2 }, currentBegin.worldRegistrationGeneration }, routes);
    REQUIRE(transfer.backendSend.has_value());
    const auto currentEnd = std::get<bahamut::ipc::SessionEnd>(transfer.backendSend->message);
    pump(currentBegin);
    drain();
    const auto* current = runtime.Sessions().GetSession(sessionId);
    REQUIRE(current != nullptr);
    const auto localGeneration = current->registrationGeneration;
    CHECK(current->worldRegistrationGeneration == currentBegin.worldRegistrationGeneration);
    CHECK(localGeneration != currentBegin.worldRegistrationGeneration);
    const auto savesBefore = dbInterface.db.callsMatching(bahamut::map::kSavePlayerPositionSql).size();
    pump(oldEnd);
    REQUIRE(runtime.Sessions().GetSession(sessionId) != nullptr);
    CHECK(runtime.Sessions().GetSession(sessionId)->registrationGeneration == localGeneration);
    CHECK(runtime.Sessions().GetSession(sessionId)->worldRegistrationGeneration == currentBegin.worldRegistrationGeneration);
    CHECK(dbInterface.db.callsMatching(bahamut::map::kSavePlayerPositionSql).size() == savesBefore);
    std::vector<std::uint8_t> unexpected;
    // World counts replies, so the stale End gets one empty scoped reply. This runtime leaves session
    // ownership off, so it also gets no confirmation; the stalled-session tests cover ownership on.
    REQUIRE(outgoing.TryTakePublished(unexpected));
    const auto staleReply = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::ClientBoundPackets>(unexpected);
    REQUIRE(staleReply.has_value());
    CHECK(staleReply->sessionId == sessionId);
    CHECK(staleReply->stream.empty());
    CHECK_FALSE(outgoing.TryTakePublished(unexpected));

    pump(currentEnd);
    CHECK_FALSE(runtime.Sessions().Contains(sessionId));
    CHECK(dbInterface.db.callsMatching(bahamut::map::kSavePlayerPositionSql).size() > savesBefore);
    std::vector<std::uint8_t> confirmationFrame;
    while (outgoing.TryTakePublished(unexpected))
    {
        if (bahamut::tests::harness::EnvelopeBody<bahamut::ipc::SessionEndConfirm>(unexpected).has_value())
        {
            REQUIRE(confirmationFrame.empty());
            confirmationFrame = unexpected;
        }
        else
        {
            const auto reply = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::ClientBoundPackets>(unexpected);
            REQUIRE(reply.has_value());
            CHECK(reply->sessionId == sessionId);
        }
    }
    REQUIRE_FALSE(confirmationFrame.empty());
    const auto confirmation = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::SessionEndConfirm>(confirmationFrame);
    REQUIRE(confirmation.has_value());
    CHECK(confirmation->worldRegistrationGeneration == currentEnd.worldRegistrationGeneration);
    CHECK(confirmation->destinationZone == 184);
    CHECK_FALSE(outgoing.TryTakePublished(unexpected));

    bahamut::tests::harness::ScopedWorldEndpoint                                   worldChannelFixture{ routes };
    auto&                                                                          worldIncoming = worldChannelFixture;
    auto&                                                                          worldOutgoing = worldChannelFixture;
    std::unordered_map<std::string, std::uint32_t>                                 peers;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              channels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pending;
    bahamut::world::WorldIpcContext                                                context{ world, routes, peers, channels, pending };
    worldChannelFixture.Establish(context);
    const bahamut::ipc::Ipp mapA(bahamut::ipc::ParseIp("127.0.0.1").value(), 1989);
    const bahamut::ipc::Ipp mapB(bahamut::ipc::ParseIp("127.0.0.2").value(), 1989);
    worldIncoming.Receive(bahamut::ipc::IppMessage{ mapA, confirmationFrame });
    worldChannelFixture.PumpIncoming(context);
    bahamut::ipc::IppMessage emitted;
    REQUIRE(worldOutgoing.TryTakePublished(emitted));
    CHECK(emitted.ipp == mapB);
    const auto destinationBegin = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::SessionBegin>(emitted.payload);
    REQUIRE(destinationBegin.has_value());
    CHECK(destinationBegin->worldRegistrationGeneration == currentBegin.worldRegistrationGeneration);
    CHECK_FALSE(destinationBegin->isLogin);
    CHECK(world.GetZoneSession(sessionId)->currentRoute == bahamut::ZoneEndpoint{ "127.0.0.2", 1989 });
    CHECK_FALSE(world.GetZoneSession(sessionId)->pendingRoute.has_value());
    CHECK_FALSE(worldOutgoing.TryTakePublished(emitted));
}

TEST_CASE("Map request publication completes only through exact World admission", "[map][ipc][session][ipc-client]")
{
    constexpr std::uint32_t sessionId = 0x330;
    auto                    character = MakeCharacter();
    character.id                      = sessionId;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase                      dbInterface(std::move(character));
    RequestMapEndpoint                                                             a({ 23001 });
    RequestMapEndpoint                                                             b({ 184 });
    bahamut::world::WorldClientSessionRegistry                                     world;
    const auto                                                                     routes = std::move(*bahamut::world::BuildRouteTable(std::vector<bahamut::ServerZoneRecord>{
                                                                                                                                           { 23001, bahamut::ZoneEndpoint{ "127.0.0.1", 1989 } },
                                                                                                                                           { 166, bahamut::ZoneEndpoint{ "127.0.0.1", 1989 } },
                                                                                                                                           { 184, bahamut::ZoneEndpoint{ "127.0.0.2", 1989 } } })
                                                                                                           .table);
    bahamut::tests::harness::ScopedWorldEndpoint                                   channelFixture{ routes };
    auto&                                                                          incoming = channelFixture;
    auto&                                                                          outgoing = channelFixture;
    std::unordered_map<std::string, std::uint32_t>                                 peers;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              channels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pending;
    bahamut::world::WorldIpcContext                                                context{ world, routes, peers, channels, pending };
    channelFixture.Establish(context);
    const bahamut::ipc::Ipp mapA(bahamut::ipc::ParseIp("127.0.0.1").value(), 1989);
    const bahamut::ipc::Ipp mapB(bahamut::ipc::ParseIp("127.0.0.2").value(), 1989);
    a.channelFixture.UseWorldRegistry(world);
    b.channelFixture.UseWorldRegistry(world);
    const auto pumpWorld = [&](const auto& source, const auto& message)
    {
        REQUIRE(incoming.Receive({ source, incoming.Encode(context, source, message) }));
        channelFixture.PumpIncoming(context);
    };
    const auto takeWorld = [&]<typename Message>(const bahamut::ipc::Ipp& target)
    {
        bahamut::ipc::IppMessage frame;
        REQUIRE(outgoing.TryTakePublished(frame));
        REQUIRE(frame.ipp == target);
        const auto message = bahamut::tests::harness::EnvelopeBody<Message>(frame.payload);
        REQUIRE(message.has_value());
        return *message;
    };
    const auto noWorldOutput = [&]()
    {
        bahamut::ipc::IppMessage frame;
        REQUIRE_FALSE(outgoing.TryTakePublished(frame));
    };
    std::optional<bahamut::ipc::SessionEndConfirm> firstEndConfirm;
    bool                                           replayedTerminalSuccess = false;
    const auto                                     finish                  = [&](const bahamut::ipc::WorldRequestZoneChange& request,
                                                                                 RequestMapEndpoint&                         source,
                                                                                 const bahamut::ipc::Ipp&                    sourceIpp,
                                                                                 RequestMapEndpoint&                         target,
                                                                                 const bahamut::ipc::Ipp&                    targetIpp)
    {
        const auto end = takeWorld.template operator()<bahamut::ipc::SessionEnd>(sourceIpp);
        REQUIRE(end.requestId == request.requestId);
        if (firstEndConfirm && firstEndConfirm->destinationZone == end.destination.destinationZoneId)
        {
            REQUIRE(firstEndConfirm->worldRegistrationGeneration == end.worldRegistrationGeneration);
            REQUIRE(firstEndConfirm->requestId != end.requestId);
            pumpWorld(sourceIpp, *firstEndConfirm);
            noWorldOutput();
            REQUIRE(world.GetZoneSession(sessionId)->pendingZoneRequest->requestId == request.requestId);
        }
        source.Pump(end);
        const auto endConfirm = TakeMapLifecycleMessage<bahamut::ipc::SessionEndConfirm>(source.Drain());
        REQUIRE(endConfirm.requestId == request.requestId);
        if (!firstEndConfirm)
        {
            firstEndConfirm = endConfirm;
        }
        REQUIRE(source.runtime.Movement().HasQueuedZoneRequest(sessionId, 0));
        pumpWorld(sourceIpp, endConfirm);
        const auto begin = takeWorld.template operator()<bahamut::ipc::SessionBegin>(targetIpp);
        REQUIRE(begin.requestId == request.requestId);
        noWorldOutput();
        REQUIRE(source.runtime.Movement().HasQueuedZoneRequest(sessionId, 0));
        target.Pump(begin);
        const auto beginConfirm = TakeMapLifecycleMessage<bahamut::ipc::SessionBeginConfirm>(target.Drain());
        REQUIRE(beginConfirm.requestId == request.requestId);
        REQUIRE(beginConfirm.errorCode == 0);
        REQUIRE(target.runtime.Movement().HasQueuedZoneRequest(sessionId, 0));
        pumpWorld(targetIpp, beginConfirm);
        std::optional<bahamut::ipc::WorldError> lostDestinationReceipt;
        for (const auto& endpoint : { sourceIpp, targetIpp })
        {
            const auto result = takeWorld.template operator()<bahamut::ipc::WorldError>(endpoint);
            REQUIRE(result.errorCode == bahamut::ipc::kWorldZoneChangeSucceeded);
            REQUIRE(result.requestId == request.requestId);
            REQUIRE(result.sessionGeneration == request.sessionGeneration);
            REQUIRE(result.airshipTransfer == request.airshipTransfer);
            if (endpoint == targetIpp && !replayedTerminalSuccess)
            {
                lostDestinationReceipt = result;
            }
            else
            {
                (endpoint == sourceIpp ? source : target).Pump(result);
            }
        }
        if (lostDestinationReceipt)
        {
            REQUIRE_FALSE(world.GetZoneSession(sessionId)->arrivingZoneRequest.has_value());
            REQUIRE_FALSE(source.runtime.Movement().HasQueuedZoneRequest(sessionId, 0));
            REQUIRE(target.runtime.Movement().HasQueuedZoneRequest(sessionId, 0));
            pumpWorld(targetIpp, beginConfirm);
            for (const auto& endpoint : { sourceIpp, targetIpp })
            {
                const auto replay = takeWorld.template operator()<bahamut::ipc::WorldError>(endpoint);
                REQUIRE(bahamut::ipc::ToBytes(replay) == bahamut::ipc::ToBytes(*lostDestinationReceipt));
                (endpoint == sourceIpp ? source : target).Pump(replay);
            }
            replayedTerminalSuccess = true;
        }
        static_cast<void>(source.Drain());
        static_cast<void>(target.Drain());
        REQUIRE_FALSE(source.runtime.Movement().HasQueuedZoneRequest(sessionId, 0));
        REQUIRE_FALSE(target.runtime.Movement().HasQueuedZoneRequest(sessionId, 0));
        noWorldOutput();
        return begin;
    };
    const auto sessionFrame = MakeWorldFixtureSessionIdFrame(sessionId);
    REQUIRE(sessionFrame.has_value());
    const auto login = world.ApplySessionId(*sessionFrame, bahamut::protocol::ConnectionType::Zone, 23001, routes);
    REQUIRE(login.backendSend.has_value());
    a.Pump(std::get<bahamut::ipc::SessionBegin>(login.backendSend->message));
    const auto loginConfirm = TakeMapLifecycleMessage<bahamut::ipc::SessionBeginConfirm>(a.Drain());
    REQUIRE(loginConfirm.errorCode == 0);
    REQUIRE_FALSE(loginConfirm.requestId.Valid());
    pumpWorld(mapA, loginConfirm);
    noWorldOutput();
    const auto generation = world.GetZoneSession(sessionId)->registrationGeneration;

    SECTION("same endpoint explicitly acknowledges the retained published request")
    {
        a.Produce(sessionId, 166);
        const auto request = TakeMapLifecycleMessage<bahamut::ipc::WorldRequestZoneChange>(a.Drain());
        REQUIRE(request.requestId.Valid());
        REQUIRE(a.runtime.Movement().HasQueuedZoneRequest(sessionId, request.sessionGeneration));
        pumpWorld(mapA, request);
        const auto result = takeWorld.template operator()<bahamut::ipc::WorldError>(mapA);
        REQUIRE(result.errorCode == bahamut::ipc::kWorldZoneChangeSucceeded);
        REQUIRE(result.requestId == request.requestId);
        REQUIRE(result.sessionGeneration == request.sessionGeneration);
        a.Pump(result);
        REQUIRE_FALSE(a.runtime.Movement().HasQueuedZoneRequest(sessionId, 0));
        noWorldOutput();
    }
    SECTION("same generation return rejects dropped requests and delayed admission")
    {
        a.Produce(sessionId, 184);
        const auto first = TakeMapLifecycleMessage<bahamut::ipc::WorldRequestZoneChange>(a.Drain());
        REQUIRE(first.requestId.Valid());
        pumpWorld(mapA, first);
        const auto firstBegin = finish(first, a, mapA, b, mapB);
        b.Produce(sessionId, 23001);
        const auto back = TakeMapLifecycleMessage<bahamut::ipc::WorldRequestZoneChange>(b.Drain());
        REQUIRE(back.requestId != first.requestId);
        pumpWorld(mapB, back);
        const auto backBegin = finish(back, b, mapB, a, mapA);
        REQUIRE(backBegin.worldRegistrationGeneration == firstBegin.worldRegistrationGeneration);
        REQUIRE(backBegin.worldRegistrationGeneration == generation);
        const auto callsBeforeReplay = dbInterface.db.calls().size();
        b.Pump(firstBegin);
        const auto replayConfirm = TakeMapLifecycleMessage<bahamut::ipc::SessionBeginConfirm>(b.Drain());
        REQUIRE(replayConfirm.requestId == firstBegin.requestId);
        REQUIRE(replayConfirm.errorCode != 0);
        REQUIRE_FALSE(b.runtime.Sessions().Contains(sessionId));
        REQUIRE(dbInterface.db.calls().size() == callsBeforeReplay);

        a.Produce(sessionId, 184);
        const auto next = TakeMapLifecycleMessage<bahamut::ipc::WorldRequestZoneChange>(a.Drain());
        REQUIRE(next.requestId != first.requestId);
        REQUIRE(next.destination.destinationZoneId == first.destination.destinationZoneId);
        pumpWorld(mapA, first);
        const auto replay = takeWorld.template operator()<bahamut::ipc::WorldError>(mapA);
        REQUIRE(replay.requestId == first.requestId);
        a.Pump(replay);
        static_cast<void>(a.Drain());
        REQUIRE(a.runtime.Movement().HasQueuedZoneRequest(sessionId, next.sessionGeneration));
        pumpWorld(mapA, next);
        const auto nextBegin = finish(next, a, mapA, b, mapB);
        REQUIRE(nextBegin.worldRegistrationGeneration == generation);
    }
    SECTION("failed or held destination admission ends the generic World session")
    {
        a.Produce(sessionId, 184);
        const auto request = TakeMapLifecycleMessage<bahamut::ipc::WorldRequestZoneChange>(a.Drain());
        pumpWorld(mapA, request);
        const auto end = takeWorld.template operator()<bahamut::ipc::SessionEnd>(mapA);
        a.Pump(end);
        pumpWorld(mapA, TakeMapLifecycleMessage<bahamut::ipc::SessionEndConfirm>(a.Drain()));
        const auto begin = takeWorld.template operator()<bahamut::ipc::SessionBegin>(mapB);
        bahamut::ipc::SessionBeginConfirm     failure;
        RequestMapEndpoint                    unavailable({});
        unavailable.channelFixture.UseWorldRegistry(world);
        bool absentDestination = false;
        SECTION("missing destination zone")
        {
            absentDestination = true;
            unavailable.Pump(begin);
            failure = TakeMapLifecycleMessage<bahamut::ipc::SessionBeginConfirm>(unavailable.Drain());
            REQUIRE_FALSE(unavailable.runtime.Sessions().Contains(sessionId));
        }
        SECTION("held replacement admission")
        {
            REQUIRE(b.runtime.ProcessSessionBegin({ sessionId, true, 0, begin.worldRegistrationGeneration }).Succeeded());
            auto* held = b.runtime.Sessions().GetSession(sessionId);
            REQUIRE(held != nullptr);
            const auto heldGeneration    = held->registrationGeneration;
            held->resourceMedicineSaving = true;
            b.Pump(begin);
            failure = TakeMapLifecycleMessage<bahamut::ipc::SessionBeginConfirm>(b.Drain());
            REQUIRE(b.runtime.Sessions().GetSession(sessionId)->registrationGeneration == heldGeneration);
            b.runtime.Sessions().GetSession(sessionId)->resourceMedicineSaving = false;
        }
        REQUIRE(failure.requestId == request.requestId);
        REQUIRE(failure.airshipTransfer == request.airshipTransfer);
        REQUIRE(failure.errorCode != 0);
        pumpWorld(mapB, failure);
        // No Begin retry exists, so World ends the session and releases the destination writer.
        REQUIRE(world.GetZoneSession(sessionId) == nullptr);
        REQUIRE(world.GetRetiringMapOwner(sessionId) != nullptr);
        const auto release = takeWorld.template operator()<bahamut::ipc::SessionEnd>(mapB);
        REQUIRE(release.requestId == request.requestId);
        REQUIRE(release.destination.destinationZoneId == 0);
        noWorldOutput();
        REQUIRE(a.runtime.Movement().HasQueuedZoneRequest(sessionId, 0));
        if (absentDestination)
        {
            unavailable.Pump(release);
            pumpWorld(mapB, TakeMapLifecycleMessage<bahamut::ipc::SessionEndConfirm>(unavailable.Drain()));
            const auto result = takeWorld.template operator()<bahamut::ipc::WorldError>(mapA);
            REQUIRE(result.requestId == request.requestId);
            REQUIRE(result.errorCode == bahamut::ipc::kWorldZoneChangeSucceeded);
            a.Pump(result);
            REQUIRE_FALSE(a.runtime.Movement().HasQueuedZoneRequest(sessionId, 0));
            REQUIRE(world.GetRetiringMapOwner(sessionId) == nullptr);
            noWorldOutput();
        }
    }
    SECTION("absent destination session end fences the delayed real Begin")
    {
        a.Produce(sessionId, 184);
        const auto request = TakeMapLifecycleMessage<bahamut::ipc::WorldRequestZoneChange>(a.Drain());
        pumpWorld(mapA, request);
        a.Pump(takeWorld.template operator()<bahamut::ipc::SessionEnd>(mapA));
        pumpWorld(mapA, TakeMapLifecycleMessage<bahamut::ipc::SessionEndConfirm>(a.Drain()));
        const auto begin                                 = takeWorld.template operator()<bahamut::ipc::SessionBegin>(mapB);
        const auto                            disconnect = world.ApplyClientDisconnect(sessionId);
        REQUIRE(disconnect.backendSend.has_value());
        const auto end = std::get<bahamut::ipc::SessionEnd>(disconnect.backendSend->message);
        REQUIRE(end.requestId == begin.requestId);
        b.Pump(end);
        pumpWorld(mapB, TakeMapLifecycleMessage<bahamut::ipc::SessionEndConfirm>(b.Drain()));
        const auto result = takeWorld.template operator()<bahamut::ipc::WorldError>(mapA);
        REQUIRE(result.requestId == request.requestId);
        a.Pump(result);
        REQUIRE_FALSE(a.runtime.Movement().HasQueuedZoneRequest(sessionId, 0));
        const auto callsBeforeReplay = dbInterface.db.calls().size();
        b.Pump(begin);
        const auto replayConfirm = TakeMapLifecycleMessage<bahamut::ipc::SessionBeginConfirm>(b.Drain());
        REQUIRE(replayConfirm.requestId == begin.requestId);
        REQUIRE(replayConfirm.errorCode != 0);
        REQUIRE_FALSE(b.runtime.Sessions().Contains(sessionId));
        REQUIRE(dbInterface.db.calls().size() == callsBeforeReplay);
        noWorldOutput();
    }
    SECTION("old identical refusal cannot consume a newer origin in one local registration")
    {
        a.Produce(sessionId, 999);
        const auto first = TakeMapLifecycleMessage<bahamut::ipc::WorldRequestZoneChange>(a.Drain());
        pumpWorld(mapA, first);
        const auto oldError = takeWorld.template operator()<bahamut::ipc::WorldError>(mapA);
        REQUIRE(oldError.errorCode == bahamut::ipc::kWorldErrorZoneChangeMissingRoute);
        a.Pump(oldError);
        static_cast<void>(a.Drain());
        const bahamut::map::CharacterPosition origin{ 11.0F, 12.0F, 13.0F, 1.0F };
        REQUIRE(a.runtime.Movement().MovePlayerWithinZone(sessionId, origin).Succeeded());
        a.Produce(sessionId, 999);
        const auto next = TakeMapLifecycleMessage<bahamut::ipc::WorldRequestZoneChange>(a.Drain());
        REQUIRE(next.sessionGeneration == first.sessionGeneration);
        REQUIRE(next.destination.destinationZoneId == first.destination.destinationZoneId);
        REQUIRE(next.requestId != first.requestId);
        const bahamut::map::CharacterPosition staged{ 21.0F, 22.0F, 23.0F, 2.0F };
        REQUIRE(a.runtime.Movement().MovePlayerWithinZone(sessionId, staged).Succeeded());
        a.Pump(oldError);
        static_cast<void>(a.Drain());
        REQUIRE(a.runtime.Movement().HasQueuedZoneRequest(sessionId, next.sessionGeneration));
        REQUIRE(a.runtime.Sessions().GetSession(sessionId)->character->position.x == staged.x);
        pumpWorld(mapA, next);
        const auto currentError = takeWorld.template operator()<bahamut::ipc::WorldError>(mapA);
        REQUIRE(currentError.requestId == next.requestId);
        a.Pump(currentError);
        REQUIRE_FALSE(a.runtime.Movement().HasQueuedZoneRequest(sessionId, 0));
        const auto& restored = a.runtime.Sessions().GetSession(sessionId)->character->position;
        REQUIRE(restored.x == origin.x);
        REQUIRE(restored.y == origin.y);
        REQUIRE(restored.z == origin.z);
        REQUIRE(restored.rotation == origin.rotation);
        noWorldOutput();
    }
    SECTION("publication callback cannot send a replaced registration's request")
    {
        const auto                   oldGeneration = a.runtime.Sessions().GetSession(sessionId)->registrationGeneration;
        RequestPublicationProbeScope scope;
        bool                         callbackRan   = false;
        RequestPublicationProbe::beforePublication = [&]()
        {
            callbackRan = true;
            REQUIRE(a.runtime.Movement().HasQueuedZoneRequest(sessionId, oldGeneration));
            static_cast<void>(a.runtime.ProcessSessionBegin(std::get<bahamut::ipc::SessionBegin>(login.backendSend->message)));
        };
        a.Produce(sessionId, 184);
        REQUIRE(callbackRan);
        for (const auto& frame : a.Drain())
        {
            REQUIRE(bahamut::tests::harness::EnvelopeBody<bahamut::ipc::ClientBoundPackets>(frame).has_value());
        }
        REQUIRE(a.runtime.Sessions().GetSession(sessionId)->registrationGeneration != oldGeneration);
        REQUIRE_FALSE(a.runtime.Movement().HasQueuedZoneRequest(sessionId, oldGeneration));
    }
}

TEST_CASE("The map marks its PartySync reply unsolicited and no other reply", "[map][ipc][party][ipc-client]")
{
    constexpr std::uint32_t        kSessionId       = 0x100;
    bahamut::test::TestChar        characterFixture = bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry     zoneRegistry     = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    bahamut::tests::harness::ScopedMapEndpoint channelFixture{ runtime };
    auto&                                      incoming = channelFixture;
    auto&                                      outgoing = channelFixture;
    channelFixture.AttachExisting();

    incoming.Receive(incoming.Encode(bahamut::ipc::SessionBegin{ kSessionId, true, 0, 1 }));
    channelFixture.PumpIncoming();
    TakeLoginConfirmation(outgoing, kSessionId);
    std::vector<std::uint8_t> sent;
    REQUIRE(outgoing.TryTakePublished(sent));
    const auto begin = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::ClientBoundPackets>(sent);
    REQUIRE(begin.has_value());
    CHECK_FALSE(begin->unsolicited);

    bahamut::ipc::PartySync sync;
    sync.sessionId      = kSessionId;
    sync.partyGroupId   = 7;
    sync.ownerActorId   = kSessionId;
    sync.memberActorIds = { kSessionId };
    incoming.Receive(incoming.Encode(sync));
    channelFixture.PumpIncoming();
    REQUIRE(outgoing.TryTakePublished(sent));
    const auto reply = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::ClientBoundPackets>(sent);
    REQUIRE(reply.has_value());
    CHECK(reply->sessionId == kSessionId);
    CHECK(reply->unsolicited);
}

TEST_CASE("Map IPC closure settles before replacement activation", "[map][ipc-client]")
{
    using namespace bahamut::ipc;
    constexpr std::uint32_t kSessionId = 0xA10;
    auto                    character  = MakeCharacter();
    character.id                       = kSessionId;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
    auto                                                      zones = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zones);
    const auto                                                begin = MakeWorldFixtureBegin(kSessionId);
    REQUIRE(runtime.ProcessSessionBegin(begin).error == bahamut::map::MapRuntimeError::None);

    std::uint64_t          now = 1000;
    const Ipp              peer(1);
    const std::vector<Ipp> configured{ peer };
    IpcTransport           transport({}, false, {}, [&]
                                     {
                               return now;
                                     });
    REQUIRE(transport.ConfigurePeer(peer));
    Channel                            channel(transport);
    bahamut::crypto::IpcNonceGenerator nonces([value = std::uint8_t{ 2 }](std::span<std::uint8_t> bytes) mutable
                                              {
                                                  std::fill(bytes.begin(), bytes.end(), 0);
                                                  bytes.front() = value++;
                                                  return true;
                                              });
    IpcPeer                            peers(IpcPeer::Role::Map, channel, configured, std::move(nonces));
    auto                               nonce = [](std::uint8_t value)
    {
        PeerNonce result{};
        result[0] = value;
        return result;
    };
    auto bootstrap = [](AnyMessage message)
    {
        return IpcEnvelope{ { MessageScope::Bootstrap }, std::move(message) };
    };
    REQUIRE(peers.Start(peer, now));
    REQUIRE(peers.ProcessBootstrap(peer, bootstrap(PeerChallenge{ nonce(2), nonce(3) }), now));
    REQUIRE(peers.ProcessBootstrap(peer, bootstrap(PeerEstablished{ nonce(2), nonce(3) }), now));
    bahamut::map::IpcClient client(runtime, channel);
    REQUIRE(client.BindAssociation(peers, peer));
    IpcScope scope{ MessageScope::Session, kSessionId, begin.worldRegistrationGeneration, 1, nonce(3) };
    REQUIRE(client.BindSession(scope));
    const auto savesBefore = dbInterface.db.callsMatching(bahamut::map::kSavePlayerPositionSql).size();
    dbInterface.db.onFailure(std::string(bahamut::map::kSavePlayerPositionSql), 2013);
    peers.Close(peer, nonce(3), IpcFaultReason::Stall);
    const auto fault = peers.Closure(peer);
    REQUIRE(fault);
    CHECK_FALSE(client.CloseAssociation(peers, *fault));
    CHECK(dbInterface.db.callsMatching(bahamut::map::kSavePlayerPositionSql).size() > savesBefore);
    CHECK(peers.Closure(peer).has_value());
    CHECK_FALSE(peers.Start(peer, now));
    CHECK_FALSE(client.BindSession(scope));
    std::size_t delivered = 0;
    const auto  dispatch  = [&](const Ipp&, const IpcEnvelope&)
    {
        ++delivered;
        return true;
    };
    const IpcEnvelope old{ { MessageScope::Peer, 0, 0, 0, nonce(3) }, Heartbeat{} };
    CHECK_FALSE(client.ProcessValidatedEnvelope(peers, peer, old, now, dispatch));
    CHECK(delivered == 0);

    client.TickPeerLiveness(now);
    const auto savesAfterFailure = dbInterface.db.callsMatching(bahamut::map::kSavePlayerPositionSql).size();
    dbInterface.db.onUpdate(std::string(bahamut::map::kSavePlayerPositionSql), 1);
    CHECK_FALSE(client.CloseAssociation(peers, *fault));
    client.TickPeerLiveness(now + kIpcHeartbeatIntervalMillis - 1);
    CHECK_FALSE(client.CloseAssociation(peers, *fault));
    CHECK(dbInterface.db.callsMatching(bahamut::map::kSavePlayerPositionSql).size() == savesAfterFailure);
    CHECK_FALSE(peers.Start(peer, now));
    now += kIpcHeartbeatIntervalMillis;
    client.TickPeerLiveness(now);
    REQUIRE(client.CloseAssociation(peers, *fault));
    CHECK(dbInterface.db.callsMatching(bahamut::map::kSavePlayerPositionSql).size() > savesAfterFailure);
    CHECK_FALSE(peers.Closure(peer));
    CHECK(runtime.Sessions().Count() == 0);
    static_cast<void>(transport.FlushOutbound(now, [](const Ipp&, std::span<const std::uint8_t>)
                                              {
                                                  return SendResult::Accepted;
                                              }));
    peers.Tick(now);
    REQUIRE(transport.BeginReopen());
    REQUIRE(peers.Start(peer, now));
    REQUIRE(peers.ProcessBootstrap(peer, bootstrap(PeerChallenge{ nonce(4), nonce(5) }), now));
    REQUIRE(peers.ProcessBootstrap(peer, bootstrap(PeerEstablished{ nonce(4), nonce(5) }), now));
    REQUIRE(client.BindAssociation(peers, peer));
    REQUIRE(runtime.ProcessSessionBegin(begin).error == bahamut::map::MapRuntimeError::None);
    scope.peerIncarnation = nonce(5);
    REQUIRE(client.BindSession(scope));
    const auto savesAfter = dbInterface.db.callsMatching(bahamut::map::kSavePlayerPositionSql).size();
    CHECK_FALSE(client.CloseAssociation(peers, *fault));
    CHECK(runtime.Sessions().Contains(kSessionId));
    CHECK(dbInterface.db.callsMatching(bahamut::map::kSavePlayerPositionSql).size() == savesAfter);
    CHECK_FALSE(client.ProcessValidatedEnvelope(peers, peer, old, now + 1, dispatch));
    auto oldScope            = scope;
    oldScope.peerIncarnation = nonce(3);
    const auto markLinkDead  = [&](const Ipp& source, const IpcEnvelope& envelope)
    {
        client.HandleMessage_SessionLinkDead(source, std::get<SessionLinkDead>(envelope.message));
        return true;
    };
    CHECK_FALSE(client.ProcessValidatedEnvelope(peers, peer, { oldScope, SessionLinkDead{ kSessionId, true } }, now, markLinkDead));
    CHECK_FALSE(runtime.Sessions().GetSession(kSessionId)->isLinkDead);
    REQUIRE(client.ProcessValidatedEnvelope(peers, peer, { scope, SessionLinkDead{ kSessionId, true } }, now, markLinkDead));
    CHECK(runtime.Sessions().GetSession(kSessionId)->isLinkDead);
    const IpcEnvelope current{ { MessageScope::Peer, 0, 0, 0, nonce(5) }, Heartbeat{} };
    REQUIRE(client.ProcessValidatedEnvelope(peers, peer, current, now, dispatch));
    CHECK(delivered == 1);
    CHECK_FALSE(client.ProcessValidatedEnvelope(peers, peer, old, now + 1, dispatch));
    client.CheckAssociationTimeout(peers, now + kIpcPeerTimeoutMillis);
    CHECK(peers.Closure(peer).has_value());
}

namespace
{

struct ScopedMapIpcFixture
{
    bahamut::ipc::Ipp          peer{ 1 };
    bahamut::ipc::IpcTransport transport{ {}, false, {}, []
                                          {
                                              return std::uint64_t{ 1000 };
                                          } };
    bahamut::ipc::Channel   channel{ transport };
    bahamut::ipc::IpcPeer   peers;
    bahamut::map::IpcClient client;

    static bahamut::ipc::PeerNonce Nonce(std::uint8_t value)
    {
        bahamut::ipc::PeerNonce nonce{};
        nonce[0] = value;
        return nonce;
    }

    explicit ScopedMapIpcFixture(bahamut::map::MapRuntime& runtime)
    : peers(bahamut::ipc::IpcPeer::Role::Map, channel, std::vector{ peer }, bahamut::crypto::IpcNonceGenerator([](std::span<std::uint8_t> bytes)
                                                                                                               {
                                                                                                                   std::fill(bytes.begin(), bytes.end(), 0);
                                                                                                                   bytes.front() = 2;
                                                                                                                   return true;
                                                                                                               }))
    , client(runtime, channel)
    {
        using namespace bahamut::ipc;
        REQUIRE(transport.ConfigurePeer(peer));
        REQUIRE(peers.Start(peer, 1000));
        REQUIRE(peers.ProcessBootstrap(peer, { { MessageScope::Bootstrap }, PeerChallenge{ Nonce(2), Nonce(3) } }, 1000));
        REQUIRE(peers.ProcessBootstrap(peer, { { MessageScope::Bootstrap }, PeerEstablished{ Nonce(2), Nonce(3) } }, 1000));
        REQUIRE(client.BindAssociation(peers, peer));
    }

    bahamut::ipc::IpcScope Scope(std::uint64_t generation, std::uint64_t attachment = 1) const
    {
        return { bahamut::ipc::MessageScope::Session, 0x100, generation, attachment, Nonce(3) };
    }

    bool Dispatch(const bahamut::ipc::IpcScope& scope, bahamut::ipc::AnyMessage message)
    {
        return client.ProcessValidatedEnvelope(peers, peer, { scope, std::move(message) }, 1000, [&](const auto& source, const auto& envelope)
                                               {
                                                   return client.DispatchScopedEnvelope(source, envelope);
                                               });
    }

    std::vector<bahamut::ipc::IpcEnvelope> TakePublished()
    {
        std::vector<bahamut::ipc::IpcEnvelope> published;
        static_cast<void>(transport.FlushOutbound(1000, [&](const auto&, std::span<const std::uint8_t> bytes)
                                                  {
                                                      const auto envelope = bahamut::ipc::DecodeEnvelope(bytes);
                                                      REQUIRE(envelope);
                                                      if (envelope->scope.kind != bahamut::ipc::MessageScope::Bootstrap)
                                                      {
                                                          published.push_back(*envelope);
                                                      }
                                                      return bahamut::ipc::SendResult::Accepted;
                                                  }));
        return published;
    }
};

} // namespace

namespace
{

struct RecruitmentMapIngress
{
    bahamut::world::WorldClientSessionRegistry                                     registry;
    bahamut::world::RouteTable                                                     routes = MakeWorldFixtureRoutes();
    std::unordered_map<std::string, std::uint32_t>                                 sessions;
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              channels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pending;
    bahamut::world::WorldIpcContext                                                context{ registry, routes, sessions, channels, pending };
    bahamut::tests::harness::ScopedIpcFixture                                      endpoint;

    explicit RecruitmentMapIngress(bahamut::map::MapRuntime& runtime)
    : endpoint(runtime)
    {
        endpoint.Establish(context);
        endpoint.accepted.clear();
    }

    bahamut::ipc::IpcScope PeerScope() const
    {
        return { bahamut::ipc::MessageScope::Peer, 0, 0, 0, endpoint.Nonce(3) };
    }

    void Queue(const bahamut::ipc::IpcScope& scope, bahamut::ipc::AnyMessage message)
    {
        REQUIRE(endpoint.worldChannel.Publish(endpoint.mapPeer, { scope, std::move(message) }) == bahamut::ipc::PublicationResult::Queued);
        endpoint.FlushWorld();
    }

    void Pump()
    {
        endpoint.client.PumpIncoming(endpoint.now);
    }

    std::vector<bahamut::ipc::IpcEnvelope> Drain()
    {
        endpoint.FlushMap();
        std::vector<bahamut::ipc::IpcEnvelope> result;
        for (const auto& bytes : endpoint.accepted)
        {
            const auto envelope = bahamut::ipc::DecodeEnvelope(bytes);
            REQUIRE(envelope);
            if (envelope->scope.kind != bahamut::ipc::MessageScope::Bootstrap &&
                !std::holds_alternative<bahamut::ipc::Heartbeat>(envelope->message))
            {
                result.push_back(*envelope);
            }
        }
        endpoint.accepted.clear();
        return result;
    }

    bahamut::ipc::IpcScope Begin(std::uint32_t sessionId)
    {
        const auto sessionFrame = MakeWorldFixtureSessionIdFrame(sessionId);
        REQUIRE(sessionFrame);
        const auto admitted = registry.ApplySessionId(*sessionFrame, bahamut::protocol::ConnectionType::Zone, 23001, routes);
        REQUIRE(admitted.backendSend);
        const auto scope = registry.CaptureIpcScope(sessionId);
        REQUIRE(scope.kind == bahamut::ipc::MessageScope::Session);
        Queue(scope, admitted.backendSend->message);
        Pump();
        static_cast<void>(Drain());
        return scope;
    }

    static bahamut::ipc::RecruitmentStatusBinding Binding(const bahamut::ipc::IpcScope& scope)
    {
        return { scope.sessionId, scope.worldRegistrationGeneration, scope.attachmentGeneration };
    }

    static bahamut::ipc::RecruitmentStatusCommand Command(const bahamut::ipc::IpcScope& poster,
                                                          const bahamut::ipc::IpcScope& applicant)
    {
        using namespace bahamut::ipc;
        return { 1, kRecruitmentStatusAcceptance, 7, kRecruitmentStatusPoster | kRecruitmentStatusApplicant, Binding(poster), Binding(applicant), kRecruitmentStatusAcquire };
    }
};

} // namespace

TEST_CASE("recruitment barriers defer gameplay and apply PartySync before replay", "[map][ipc][recruitment][ipc-client]")
{
    using namespace bahamut::ipc;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(MakeCharacter());
    auto                                                      other = MakeCharacter();
    other.id                                                        = 0x200;
    other.name                                                      = "Recruit";
    dbInterface.db.AddCharacter(std::move(other));
    auto                           zones = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zones);
    RecruitmentMapIngress          fixture(runtime);
    const auto                     poster    = fixture.Begin(0x100);
    const auto                     applicant = fixture.Begin(0x200);
    // SessionBegin leaves movement locked until zone-in completes.
    runtime.Sessions().GetSession(0x100)->updatesLocked = false;
    auto command                                        = fixture.Command(poster, applicant);
    fixture.Queue(fixture.PeerScope(), command);
    fixture.Pump();
    auto replies = fixture.Drain();
    REQUIRE(replies.size() == 1);
    const auto held = std::get<RecruitmentStatusResult>(replies.front().message);
    REQUIRE(held.status == kRecruitmentStatusHeld);
    REQUIRE(fixture.endpoint.client.GameplayHeld());
    CHECK(fixture.endpoint.mapTransport->Usage(fixture.endpoint.worldPeer, true).messages == 0);
    CHECK(held.posterLocalGeneration == runtime.Sessions().GetSession(0x100)->registrationGeneration);
    CHECK(held.applicantLocalGeneration == runtime.Sessions().GetSession(0x200)->registrationGeneration);
    fixture.Queue(fixture.PeerScope(), command);
    fixture.Pump();
    replies = fixture.Drain();
    REQUIRE(replies.size() == 1);
    CHECK(std::get<RecruitmentStatusResult>(replies.front().message) == held);

    const auto move = BuildPositionUpdatePacket(0x100, 13.0F, 0.0F, 17.0F);
    REQUIRE(move);
    const auto stream = MakeStream({ *move });
    REQUIRE(stream);
    const auto initial = runtime.Sessions().GetSession(0x100)->character->position;
    const auto calls   = dbInterface.db.calls().size();
    fixture.Queue(poster, ClientPacketRelay{ 0x100, *stream });
    PartySync sync;
    sync.sessionId      = 0x100;
    sync.partyGroupId   = 7;
    sync.ownerActorId   = 0x100;
    sync.memberActorIds = { 0x100, 0x200 };
    fixture.Queue(poster, sync);
    const auto retainedUsage = fixture.endpoint.mapTransport->Usage(fixture.endpoint.worldPeer, true);
    REQUIRE(retainedUsage.messages == 2);
    REQUIRE(retainedUsage.bytes > 0);
    fixture.Pump();
    CHECK(fixture.Drain().empty());
    CHECK(runtime.Sessions().GetSession(0x100)->character->position.x == initial.x);
    CHECK_FALSE(runtime.Sessions().GetSession(0x100)->currentParty);
    CHECK(dbInterface.db.calls().size() == calls);
    CHECK(fixture.endpoint.mapTransport->Usage(fixture.endpoint.worldPeer, true).messages == 2);
    CHECK(fixture.endpoint.mapTransport->Usage(fixture.endpoint.worldPeer, true).bytes == retainedUsage.bytes);

    SECTION("state precedes one immutable gameplay replay")
    {
        command.phase = kRecruitmentStatusRelease;
        fixture.Queue(fixture.PeerScope(), command);
        fixture.Pump();
        CHECK(fixture.Drain().empty());
        REQUIRE(fixture.endpoint.client.GameplayHeld());
        REQUIRE(fixture.endpoint.client.GameplayResuming());
        CHECK(fixture.endpoint.mapTransport->Usage(fixture.endpoint.worldPeer, true).bytes == retainedUsage.bytes);
        fixture.endpoint.client.ResumeGameplayTurn([]
                                                   {
                                                   });
        replies = fixture.Drain();
        REQUIRE(replies.size() == 3);
        CHECK(std::get<ClientBoundPackets>(replies[0].message).unsolicited);
        CHECK_FALSE(std::get<ClientBoundPackets>(replies[1].message).unsolicited);
        CHECK(std::get<RecruitmentStatusResult>(replies[2].message).status == kRecruitmentStatusReleased);
        REQUIRE(runtime.Sessions().GetSession(0x100)->currentParty);
        CHECK(runtime.Sessions().GetSession(0x100)->character->position.x == 13.0F);
        CHECK_FALSE(fixture.endpoint.client.GameplayHeld());
        CHECK(fixture.endpoint.mapTransport->Usage(fixture.endpoint.worldPeer, true).messages == 0);
        CHECK(fixture.endpoint.mapTransport->Usage(fixture.endpoint.worldPeer, true).bytes == 0);
        fixture.Pump();
        CHECK(fixture.Drain().empty());

        command.phase = kRecruitmentStatusAcquire;
        fixture.Queue(fixture.PeerScope(), command);
        fixture.Pump();
        replies = fixture.Drain();
        REQUIRE(replies.size() == 1);
        CHECK(std::get<RecruitmentStatusResult>(replies[0].message).status == kRecruitmentStatusUnavailable);
        CHECK_FALSE(fixture.endpoint.client.GameplayHeld());
    }

    SECTION("successful End discards the old captured gameplay")
    {
        fixture.Queue(poster, SessionEnd{ 0x100, {}, poster.worldRegistrationGeneration });
        command.phase = kRecruitmentStatusRelease;
        fixture.Queue(fixture.PeerScope(), command);
        fixture.Pump();
        fixture.endpoint.client.ResumeGameplayTurn([]
                                                   {
                                                   });
        replies = fixture.Drain();
        CHECK_FALSE(runtime.Sessions().Contains(0x100));
        CHECK(std::count_if(replies.begin(), replies.end(), [](const auto& reply)
                            {
                                const auto* client = std::get_if<ClientBoundPackets>(&reply.message);
                                return client && !client->unsolicited;
                            }) == 1);
        CHECK(std::any_of(replies.begin(), replies.end(), [](const auto& reply)
                          {
                              return std::holds_alternative<SessionEndConfirm>(reply.message);
                          }));
        CHECK_FALSE(fixture.endpoint.client.GameplayHeld());
        CHECK(fixture.endpoint.mapTransport->Usage(fixture.endpoint.worldPeer, true).messages == 0);
        CHECK(fixture.endpoint.mapTransport->Usage(fixture.endpoint.worldPeer, true).bytes == 0);
    }

    SECTION("state resumption is bounded before the next Acquire")
    {
        for (std::size_t index = 0; index < IpcTransport::kBatchOperations; ++index)
        {
            fixture.Queue(poster, sync);
        }
        fixture.Pump();
        command.phase = kRecruitmentStatusRelease;
        fixture.Queue(fixture.PeerScope(), command);
        auto next        = command;
        next.operationId = 2;
        next.phase       = kRecruitmentStatusAcquire;
        fixture.Queue(fixture.PeerScope(), next);
        fixture.Pump();
        bool polled = false;
        fixture.endpoint.client.ResumeGameplayTurn([&]
                                                   {
                                                       polled = true;
                                                   });
        CHECK_FALSE(polled);
        CHECK(fixture.endpoint.client.GameplayHeld());
        CHECK(fixture.endpoint.mapTransport->Usage(fixture.endpoint.worldPeer, true).messages == 3);
        replies = fixture.Drain();
        REQUIRE(replies.size() == IpcTransport::kBatchOperations);
        CHECK(std::all_of(replies.begin(), replies.end(), [](const auto& reply)
                          {
                              const auto* client = std::get_if<ClientBoundPackets>(&reply.message);
                              return client && client->unsolicited;
                          }));
        fixture.endpoint.client.ResumeGameplayTurn([&]
                                                   {
                                                       polled = true;
                                                   });
        CHECK(polled);
        CHECK(fixture.endpoint.mapTransport->Usage(fixture.endpoint.worldPeer, true).messages == 1);
        replies = fixture.Drain();
        REQUIRE(replies.size() == 3);
        CHECK(std::get<RecruitmentStatusResult>(replies.back().message).status == kRecruitmentStatusReleased);
        fixture.Pump();
        replies = fixture.Drain();
        REQUIRE(replies.size() == 1);
        CHECK(std::get<RecruitmentStatusResult>(replies.front().message).operationId == 2);
        CHECK(std::get<RecruitmentStatusResult>(replies.front().message).status == kRecruitmentStatusHeld);
        CHECK(fixture.endpoint.mapTransport->Usage(fixture.endpoint.worldPeer, true).bytes == 0);
    }

    SECTION("successful replacement drops the old captured gameplay")
    {
        const auto generation       = runtime.Sessions().GetSession(0x100)->registrationGeneration;
        auto       replacementScope = poster;
        ++replacementScope.attachmentGeneration;
        auto replacement                        = MakeWorldFixtureBegin(0x100);
        replacement.worldRegistrationGeneration = replacementScope.worldRegistrationGeneration;
        fixture.Queue(replacementScope, replacement);
        command.phase = kRecruitmentStatusRelease;
        fixture.Queue(fixture.PeerScope(), command);
        fixture.Pump();
        CHECK(runtime.Sessions().GetSession(0x100)->registrationGeneration == generation);
        fixture.endpoint.client.ResumeGameplayTurn([]
                                                   {
                                                   });
        replies             = fixture.Drain();
        const auto* current = runtime.Sessions().GetSession(0x100);
        REQUIRE(current);
        REQUIRE(current->character);
        CHECK(current->registrationGeneration != generation);
        CHECK(current->ipcScope == replacementScope);
        CHECK(current->character->position.x == initial.x);
        CHECK(std::any_of(replies.begin(), replies.end(), [&](const auto& reply)
                          {
                              const auto* confirm = std::get_if<SessionBeginConfirm>(&reply.message);
                              return confirm && confirm->errorCode == 0 && reply.scope == replacementScope;
                          }));
        CHECK_FALSE(fixture.endpoint.client.GameplayHeld());
        CHECK(fixture.endpoint.mapTransport->Usage(fixture.endpoint.worldPeer, true).messages == 0);
        CHECK(fixture.endpoint.mapTransport->Usage(fixture.endpoint.worldPeer, true).bytes == 0);
    }

    SECTION("failed future Begin preserves the captured registration")
    {
        const auto generation = runtime.Sessions().GetSession(0x100)->registrationGeneration;
        auto       failed     = MakeWorldFixtureBegin(0x100);
        failed.isLogin        = false;
        failed.requestId      = {};
        auto failedScope      = poster;
        ++failedScope.attachmentGeneration;
        failed.worldRegistrationGeneration = failedScope.worldRegistrationGeneration;
        fixture.Queue(failedScope, failed);
        command.phase = kRecruitmentStatusRelease;
        fixture.Queue(fixture.PeerScope(), command);
        fixture.Pump();
        fixture.endpoint.client.ResumeGameplayTurn([]
                                                   {
                                                   });
        replies = fixture.Drain();
        CHECK(std::any_of(replies.begin(), replies.end(), [&](const auto& reply)
                          {
                              const auto* confirm = std::get_if<SessionBeginConfirm>(&reply.message);
                              return confirm && confirm->errorCode != 0 && reply.scope == failedScope;
                          }));
        REQUIRE(runtime.Sessions().GetSession(0x100));
        CHECK(runtime.Sessions().GetSession(0x100)->registrationGeneration == generation);
        CHECK(runtime.Sessions().GetSession(0x100)->character->position.x == 13.0F);
        CHECK(runtime.Sessions().GetSession(0x100)->ipcScope == poster);
        CHECK(fixture.endpoint.mapTransport->Usage(fixture.endpoint.worldPeer, true).messages == 0);
        CHECK(fixture.endpoint.mapTransport->Usage(fixture.endpoint.worldPeer, true).bytes == 0);
    }
}

TEST_CASE("recruitment barriers survive blocked release and peer closure", "[map][ipc][recruitment][ipc-client]")
{
    using namespace bahamut::ipc;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(MakeCharacter());
    auto                                                      zones = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zones);
    RecruitmentMapIngress                                     fixture(runtime);
    const auto                                                poster    = fixture.Begin(0x100);
    auto                                                      applicant = poster;
    applicant.sessionId                                                 = 0x200;
    auto command                                                        = fixture.Command(poster, applicant);
    command.targetRoles                                                 = kRecruitmentStatusPoster;

    SECTION("missing selected role is unavailable as a pair")
    {
        command.targetRoles |= kRecruitmentStatusApplicant;
        fixture.Queue(fixture.PeerScope(), command);
        fixture.Pump();
        const auto replies = fixture.Drain();
        REQUIRE(replies.size() == 1);
        const auto result = std::get<RecruitmentStatusResult>(replies.front().message);
        CHECK(result.status == kRecruitmentStatusUnavailable);
        CHECK(result.posterLocalGeneration == 0);
        CHECK_FALSE(fixture.endpoint.client.GameplayHeld());
        return;
    }

    SECTION("Release before Acquire closes the id")
    {
        command.phase = kRecruitmentStatusRelease;
        fixture.Queue(fixture.PeerScope(), command);
        fixture.Pump();
        fixture.endpoint.client.ResumeGameplayTurn([]
                                                   {
                                                   });
        static_cast<void>(fixture.Drain());
        command.phase = kRecruitmentStatusAcquire;
        fixture.Queue(fixture.PeerScope(), command);
        fixture.Pump();
        const auto replies = fixture.Drain();
        REQUIRE(replies.size() == 1);
        CHECK(std::get<RecruitmentStatusResult>(replies[0].message).status == kRecruitmentStatusUnavailable);
        CHECK_FALSE(fixture.endpoint.client.GameplayHeld());
        return;
    }

    SECTION("stale selected binding never grants")
    {
        ++command.poster.attachmentGeneration;
        fixture.Queue(fixture.PeerScope(), command);
        fixture.Pump();
        const auto replies = fixture.Drain();
        REQUIRE(replies.size() == 1);
        CHECK(std::get<RecruitmentStatusResult>(replies.front().message).status == kRecruitmentStatusUnavailable);
        CHECK_FALSE(fixture.endpoint.client.GameplayHeld());
        return;
    }

    SECTION("current restriction is reported without a grant")
    {
        runtime.Sessions().GetSession(0x100)->character->currentPrivateArea = "PrivateAreaMasterPast";
        fixture.Queue(fixture.PeerScope(), command);
        fixture.Pump();
        const auto replies = fixture.Drain();
        REQUIRE(replies.size() == 1);
        const auto result = std::get<RecruitmentStatusResult>(replies.front().message);
        CHECK(result.status == kRecruitmentStatusRestricted);
        CHECK(result.restrictedRoles == kRecruitmentStatusPoster);
        CHECK_FALSE(fixture.endpoint.client.GameplayHeld());
        return;
    }

    fixture.Queue(fixture.PeerScope(), command);
    fixture.Pump();
    auto replies = fixture.Drain();
    REQUIRE(replies.size() == 1);
    REQUIRE(std::get<RecruitmentStatusResult>(replies.front().message).status == kRecruitmentStatusHeld);
    REQUIRE(fixture.endpoint.client.GameplayHeld());
    const auto ping = BuildPingPacket(0x100, 42);
    REQUIRE(ping);
    const auto stream = MakeStream({ *ping });
    REQUIRE(stream);
    fixture.Queue(poster, ClientPacketRelay{ 0x100, *stream });
    const auto retainedUsage = fixture.endpoint.mapTransport->Usage(fixture.endpoint.worldPeer, true);
    REQUIRE(retainedUsage.messages == 1);
    REQUIRE(retainedUsage.bytes > 0);
    fixture.Pump();
    CHECK(fixture.Drain().empty());
    CHECK(fixture.endpoint.mapTransport->Usage(fixture.endpoint.worldPeer, true).messages == 1);
    CHECK(fixture.endpoint.mapTransport->Usage(fixture.endpoint.worldPeer, true).bytes == retainedUsage.bytes);
    fixture.Queue(fixture.PeerScope(), Heartbeat{});
    PlayerSearchPeerCollectRequest search;
    search.sessionId          = 0x100;
    search.queryId            = 11;
    search.targetCharacterIds = { 0x100 };
    fixture.Queue(fixture.PeerScope(), search);
    fixture.Pump();
    replies = fixture.Drain();
    REQUIRE(replies.size() == 1);
    CHECK(std::holds_alternative<PlayerSearchPeerCollectResult>(replies[0].message));
    CHECK(fixture.endpoint.client.GameplayHeld());
    CHECK(fixture.endpoint.mapTransport->Usage(fixture.endpoint.worldPeer, true).messages == 1);
    CHECK(fixture.endpoint.mapTransport->Usage(fixture.endpoint.worldPeer, true).bytes == retainedUsage.bytes);

    SECTION("blocked Released remains ordered before the next grant")
    {
        fixture.endpoint.send = [](auto)
        {
            return SendResult::WouldBlock;
        };
        command.phase = kRecruitmentStatusRelease;
        fixture.Queue(fixture.PeerScope(), command);
        fixture.Pump();
        CHECK(fixture.endpoint.client.GameplayResuming());
        CHECK(fixture.endpoint.mapTransport->Usage(fixture.endpoint.worldPeer, true).bytes == retainedUsage.bytes);
        fixture.endpoint.client.ResumeGameplayTurn([]
                                                   {
                                                   });
        CHECK(fixture.Drain().empty());
        CHECK_FALSE(fixture.endpoint.client.GameplayHeld());
        CHECK(fixture.endpoint.mapTransport->Usage(fixture.endpoint.worldPeer, true).messages == 0);
        CHECK(fixture.endpoint.mapTransport->Usage(fixture.endpoint.worldPeer, true).bytes == 0);
        auto next        = command;
        next.operationId = 2;
        next.phase       = kRecruitmentStatusAcquire;
        fixture.Queue(fixture.PeerScope(), next);
        fixture.Pump();
        REQUIRE(fixture.endpoint.client.GameplayHeld());
        fixture.Queue(fixture.PeerScope(), command);
        fixture.Pump();
        CHECK(fixture.endpoint.client.GameplayHeld());
        fixture.endpoint.send = [](auto)
        {
            return SendResult::Accepted;
        };
        replies = fixture.Drain();
        REQUIRE(replies.size() == 4);
        CHECK(std::holds_alternative<ClientBoundPackets>(replies[0].message));
        CHECK(std::get<RecruitmentStatusResult>(replies[1].message).status == kRecruitmentStatusReleased);
        CHECK(std::get<RecruitmentStatusResult>(replies[2].message).status == kRecruitmentStatusHeld);
        CHECK(fixture.endpoint.mapTransport->Usage(fixture.endpoint.worldPeer, true).messages == 0);
        CHECK(fixture.endpoint.mapTransport->Usage(fixture.endpoint.worldPeer, true).bytes == 0);
    }

    SECTION("terminal peer loss discards gameplay before teardown")
    {
        fixture.endpoint.mapChannel.Close(fixture.endpoint.worldPeer, poster.peerIncarnation, IpcFaultReason::Stall);
        fixture.Pump();
        fixture.endpoint.client.ResumeGameplayTurn([]
                                                   {
                                                       FAIL("closed gameplay must not resume");
                                                   });
        CHECK(runtime.Sessions().Count() == 0);
        CHECK(fixture.endpoint.mapTransport->Usage(fixture.endpoint.worldPeer, true).messages == 0);
        CHECK(fixture.endpoint.mapTransport->Usage(fixture.endpoint.worldPeer, true).bytes == 0);
        CHECK(fixture.Drain().empty());
    }

    SECTION("shutdown discards without a fabricated gameplay reply")
    {
        fixture.endpoint.client.PauseGameplay();
        fixture.endpoint.client.ResumeGameplayTurn([]
                                                   {
                                                       FAIL("shutdown gameplay must not resume");
                                                   });
        CHECK(fixture.Drain().empty());
        CHECK(fixture.endpoint.mapTransport->Usage(fixture.endpoint.worldPeer, true).messages == 0);
        CHECK(fixture.endpoint.mapTransport->Usage(fixture.endpoint.worldPeer, true).bytes == 0);
    }
}

TEST_CASE("Map IPC Begin outcome carries request scope on failure", "[map][ipc][ipc-client]")
{
    using namespace bahamut::ipc;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(MakeCharacter());
    auto                                                      zones = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zones);
    ScopedMapIpcFixture                                       fixture(runtime);
    auto                                                      begin       = MakeWorldFixtureBegin(0x100);
    const auto                                                failedScope = fixture.Scope(begin.worldRegistrationGeneration);
    auto                                                      failedBegin = begin;
    failedBegin.isLogin                                                   = false;
    failedBegin.requestId                                                 = {};
    REQUIRE(fixture.Dispatch(failedScope, failedBegin));
    const auto failure = fixture.TakePublished();
    REQUIRE(failure.size() == 2);
    CHECK(failure[0].scope == failedScope);
    CHECK(std::get<SessionBeginConfirm>(failure[0].message).errorCode != 0);
    CHECK(failure[1].scope == failedScope);
    CHECK(std::get<ClientBoundPackets>(failure[1].message).stream.empty());
    CHECK_FALSE(runtime.Sessions().Contains(0x100));

    REQUIRE(fixture.Dispatch(failedScope, failedBegin));
    const auto repeatedFailure = fixture.TakePublished();
    REQUIRE(repeatedFailure.size() == 2);
    CHECK(repeatedFailure[0].scope == failedScope);
    CHECK(std::get<SessionBeginConfirm>(repeatedFailure[0].message).errorCode != 0);
    CHECK(repeatedFailure[1].scope == failedScope);
    CHECK(std::get<ClientBoundPackets>(repeatedFailure[1].message).stream.empty());

    const auto currentScope = fixture.Scope(begin.worldRegistrationGeneration, 2);
    REQUIRE(fixture.Dispatch(currentScope, begin));
    const auto success = fixture.TakePublished();
    REQUIRE(success.size() == 2);
    CHECK(success[0].scope == currentScope);
    CHECK(std::get<SessionBeginConfirm>(success[0].message).errorCode == 0);
    CHECK(success[1].scope == currentScope);
    CHECK(std::holds_alternative<ClientBoundPackets>(success[1].message));
    REQUIRE(runtime.Sessions().Contains(0x100));
    CHECK(runtime.Sessions().GetSession(0x100)->ipcScope == currentScope);
    const auto local = runtime.Sessions().GetSession(0x100)->registrationGeneration;
    REQUIRE(fixture.Dispatch(currentScope, begin));
    CHECK(runtime.Sessions().GetSession(0x100)->registrationGeneration == local);
    CHECK(fixture.TakePublished().size() == 2);
}

TEST_CASE("Map IPC no-writer End fences a missing Begin", "[map][ipc][ipc-client]")
{
    using namespace bahamut::ipc;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(MakeCharacter());
    auto                                                      zones = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zones);
    ScopedMapIpcFixture                                       fixture(runtime);
    const auto                                                begin = MakeWorldFixtureBegin(0x100);
    const auto                                                scope = fixture.Scope(begin.worldRegistrationGeneration);
    REQUIRE(fixture.Dispatch(scope, SessionEnd{ 0x100, {}, begin.worldRegistrationGeneration }));
    const auto replies = fixture.TakePublished();
    REQUIRE(replies.size() == 2);
    CHECK(replies[0].scope == scope);
    CHECK(std::get<ClientBoundPackets>(replies[0].message).stream.empty());
    CHECK(replies[1].scope == scope);
    CHECK(std::get<SessionEndConfirm>(replies[1].message).errorCode == 0);
    const auto calls = dbInterface.db.calls().size();
    CHECK_FALSE(fixture.Dispatch(scope, begin));
    CHECK_FALSE(runtime.Sessions().Contains(0x100));
    CHECK(dbInterface.db.calls().size() == calls);
    const auto refused = fixture.TakePublished();
    REQUIRE(refused.size() == 2);
    CHECK(refused[0].scope == scope);
    CHECK(std::get<SessionBeginConfirm>(refused[0].message).errorCode != 0);
    auto next = scope;
    ++next.attachmentGeneration;
    REQUIRE(fixture.Dispatch(next, begin));
    CHECK(runtime.Sessions().Contains(0x100));
}

TEST_CASE("Map IPC End reply survives session erasure", "[map][ipc][ipc-client]")
{
    using namespace bahamut::ipc;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(MakeCharacter());
    auto                                                      zones = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zones);
    ScopedMapIpcFixture                                       fixture(runtime);
    const auto                                                begin = MakeWorldFixtureBegin(0x100);
    const auto                                                scope = fixture.Scope(begin.worldRegistrationGeneration);
    REQUIRE(fixture.Dispatch(scope, begin));
    static_cast<void>(fixture.TakePublished());
    SessionEnd end{ 0x100, {}, begin.worldRegistrationGeneration };
    REQUIRE(fixture.Dispatch(scope, end));
    CHECK_FALSE(runtime.Sessions().Contains(0x100));
    const auto replies = fixture.TakePublished();
    REQUIRE(replies.size() == 2);
    for (const auto& reply : replies)
    {
        CHECK(reply.scope == scope);
    }
    CHECK(std::holds_alternative<ClientBoundPackets>(replies[0].message));
    CHECK(std::get<SessionEndConfirm>(replies[1].message).errorCode == 0);
    REQUIRE(fixture.Dispatch(scope, end));
    const auto absentReplies = fixture.TakePublished();
    REQUIRE(absentReplies.size() == 2);
    CHECK(absentReplies[1].scope == scope);
    CHECK(std::get<SessionEndConfirm>(absentReplies[1].message).worldRegistrationGeneration == scope.worldRegistrationGeneration);
    CHECK_FALSE(fixture.Dispatch(scope, begin));
    CHECK_FALSE(runtime.Sessions().Contains(0x100));

    const auto currentScope = fixture.Scope(begin.worldRegistrationGeneration, 2);
    REQUIRE(fixture.Dispatch(currentScope, begin));
    static_cast<void>(fixture.TakePublished());
    CHECK_FALSE(fixture.Dispatch(scope, end));
    CHECK(runtime.Sessions().Contains(0x100));
    REQUIRE(fixture.Dispatch(currentScope, end));
    CHECK_FALSE(runtime.Sessions().Contains(0x100));
    const auto currentReplies = fixture.TakePublished();
    REQUIRE(currentReplies.size() == 2);
    CHECK(currentReplies[1].scope == currentScope);
}

TEST_CASE("Map delayed backend and client sends cannot drain into replacement", "[map][ipc][ipc-client]")
{
    using namespace bahamut::ipc;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(MakeCharacter());
    auto                                                      zones = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zones);
    ScopedMapIpcFixture                                       fixture(runtime);
    const auto                                                begin    = MakeWorldFixtureBegin(0x100);
    const auto                                                oldScope = fixture.Scope(begin.worldRegistrationGeneration);
    REQUIRE(fixture.Dispatch(oldScope, begin));
    static_cast<void>(fixture.TakePublished());
    const auto packet = BuildPingPacket(0x100, 123);
    REQUIRE(packet);
    runtime.AppendPendingSessionSends(0x100, { *packet }, oldScope);
    bahamut::map::MapRuntimeResult delayed;
    delayed.scope = oldScope;
    bahamut::map::AppendMapBackendSend(delayed, oldScope, TradeCancel{ 0x100, 77 });
    runtime.QueuePendingBackendSends(0x100, delayed);
    const auto currentScope = fixture.Scope(begin.worldRegistrationGeneration, 2);
    REQUIRE(fixture.Dispatch(currentScope, begin));
    static_cast<void>(fixture.TakePublished());
    runtime.AppendPendingSessionSends(0x100, { *packet }, oldScope);
    runtime.QueuePendingBackendSends(0x100, delayed);
    CHECK_FALSE(fixture.Dispatch(oldScope, MapDrainPendingSends{ 0x100 }));
    REQUIRE(fixture.Dispatch(currentScope, MapDrainPendingSends{ 0x100 }));
    const auto rejected = fixture.TakePublished();
    REQUIRE(rejected.size() == 1);
    CHECK(rejected[0].scope == currentScope);
    CHECK(std::get<ClientBoundPackets>(rejected[0].message).stream.empty());

    runtime.AppendPendingSessionSends(0x100, { *packet }, currentScope);
    bahamut::map::MapRuntimeResult current;
    current.scope = currentScope;
    bahamut::map::AppendMapBackendSend(current, currentScope, TradeCancel{ 0x100, 78 });
    runtime.QueuePendingBackendSends(0x100, current);
    REQUIRE(fixture.Dispatch(currentScope, MapDrainPendingSends{ 0x100 }));
    const auto accepted = fixture.TakePublished();
    REQUIRE(accepted.size() == 2);
    CHECK(accepted[0].scope == currentScope);
    CHECK_FALSE(std::get<ClientBoundPackets>(accepted[0].message).stream.empty());
    CHECK(accepted[1].scope == currentScope);
    CHECK(std::get<TradeCancel>(accepted[1].message).relationGroupId == 78);
}

TEST_CASE("Map scoped TradeSync rollback retains request identity", "[map][ipc][ipc-client]")
{
    using namespace bahamut::ipc;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(MakeCharacter());
    auto                                                      zones = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime(zones);
    ScopedMapIpcFixture                                       fixture(runtime);
    const auto                                                begin = MakeWorldFixtureBegin(0x100);
    const auto                                                scope = fixture.Scope(begin.worldRegistrationGeneration, 2);
    REQUIRE(fixture.Dispatch(scope, begin));
    static_cast<void>(fixture.TakePublished());
    auto stale                 = scope;
    stale.attachmentGeneration = 1;
    const TradeSync sync{ 42, 0x100, 0x200, false };
    CHECK_FALSE(fixture.Dispatch(stale, sync));
    CHECK(fixture.TakePublished().empty());
    REQUIRE(fixture.Dispatch(scope, sync));
    const auto replies = fixture.TakePublished();
    REQUIRE(replies.size() == 2);
    CHECK(replies[0].scope == scope);
    CHECK(std::get<TradeCancel>(replies[0].message).relationGroupId == 42);
    CHECK(replies[1].scope == scope);
    CHECK(std::get<ClientBoundPackets>(replies[1].message).stream.empty());
}

TEST_CASE("Map cross-session backend results retain recipient scope", "[map][ipc][ipc-client]")
{
    using namespace bahamut::ipc;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(MakeCharacter());
    auto                                                      other = MakeCharacter();
    other.id                                                        = 0x200;
    dbInterface.db.AddCharacter(std::move(other));
    auto                           zones = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zones);
    ScopedMapIpcFixture            fixture(runtime);
    const auto                     begin      = MakeWorldFixtureBegin(0x100);
    const auto                     otherBegin = MakeWorldFixtureBegin(0x200);
    const auto                     scope      = fixture.Scope(begin.worldRegistrationGeneration);
    auto                           recipient  = fixture.Scope(otherBegin.worldRegistrationGeneration);
    recipient.sessionId                       = 0x200;
    REQUIRE(fixture.Dispatch(scope, begin));
    REQUIRE(fixture.Dispatch(recipient, otherBegin));
    static_cast<void>(fixture.TakePublished());
    bahamut::map::MapRuntimeResult result;
    result.scope = scope;
    bahamut::map::AppendMapBackendSend(result, recipient, TradeCancel{ 0x200, 77 });
    runtime.QueuePendingBackendSends(0x100, result);
    REQUIRE(fixture.Dispatch(scope, MapDrainPendingSends{ 0x100 }));
    const auto delivered = fixture.TakePublished();
    REQUIRE(delivered.size() == 2);
    CHECK(delivered[0].scope == scope);
    CHECK(delivered[1].scope == recipient);
    CHECK(std::get<TradeCancel>(delivered[1].message).sessionId == 0x200);

    runtime.QueuePendingBackendSends(0x100, result);
    auto replacement = recipient;
    ++replacement.attachmentGeneration;
    REQUIRE(fixture.Dispatch(replacement, otherBegin));
    static_cast<void>(fixture.TakePublished());
    REQUIRE(fixture.Dispatch(scope, MapDrainPendingSends{ 0x100 }));
    const auto stale = fixture.TakePublished();
    REQUIRE(stale.size() == 1);
    CHECK(stale[0].scope == scope);
    bahamut::map::MapRuntimeResult current;
    current.scope = scope;
    bahamut::map::AppendMapBackendSend(current, replacement, TradeCancel{ 0x200, 78 });
    runtime.QueuePendingBackendSends(0x100, current);
    REQUIRE(fixture.Dispatch(scope, MapDrainPendingSends{ 0x100 }));
    const auto matching = fixture.TakePublished();
    REQUIRE(matching.size() == 2);
    CHECK(matching[1].scope == replacement);
}

namespace
{

// Held gameplay after a pump means the association closed: only a closure pauses it.
struct ScopedPeerTimeoutSetting
{
    explicit ScopedPeerTimeoutSetting(double millis)
    {
        bahamut::settings::settingsMap.insert_or_assign("network.IPC_PEER_TIMEOUT_MS", millis);
    }

    ~ScopedPeerTimeoutSetting()
    {
        bahamut::settings::settingsMap.erase("network.IPC_PEER_TIMEOUT_MS");
    }
};

bahamut::ipc::IpcEnvelope PeerHeartbeat()
{
    return { { bahamut::ipc::MessageScope::Peer, 0, 0, 0, bahamut::tests::harness::ScopedIpcFixture::Nonce(3) }, bahamut::ipc::Heartbeat{} };
}

} // namespace

TEST_CASE("Map IPC counts queued traffic before judging world silence", "[map][ipc-client]")
{
    auto                                            zones = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                  runtime(zones);
    bahamut::tests::harness::RecruitmentMapEndpoint endpoint(runtime);

    endpoint.Queue(PeerHeartbeat());
    endpoint.client.PumpIncoming(1000);
    REQUIRE_FALSE(endpoint.client.GameplayHeld());

    const auto stalled = 1000 + bahamut::ipc::kIpcPeerTimeoutMillis + 500;
    endpoint.Queue(PeerHeartbeat());
    endpoint.client.PumpIncoming(stalled);
    CHECK_FALSE(endpoint.client.GameplayHeld());

    endpoint.client.PumpIncoming(stalled + bahamut::ipc::kIpcPeerTimeoutMillis);
    CHECK(endpoint.client.GameplayHeld());
}

TEST_CASE("Map IPC honors the configured peer timeout", "[map][ipc-client]")
{
    const ScopedPeerTimeoutSetting                  setting(20000);
    auto                                            zones = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                  runtime(zones);
    bahamut::tests::harness::RecruitmentMapEndpoint endpoint(runtime);

    endpoint.Queue(PeerHeartbeat());
    endpoint.client.PumpIncoming(1000);
    endpoint.client.PumpIncoming(1000 + bahamut::ipc::kIpcPeerTimeoutMillis + 500);
    CHECK_FALSE(endpoint.client.GameplayHeld());
    endpoint.client.PumpIncoming(1000 + 20000);
    CHECK(endpoint.client.GameplayHeld());
}
