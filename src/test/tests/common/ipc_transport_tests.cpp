#include <catch2/catch_test_macros.hpp>

#include "fixtures/log_capture.h"
#include "harness/require.h"
#include "ipc/ipc_peer.h"
#include "ipp.h"
#include "ipp_message.h"
#include "log/log.h"
#include "zmq/channel.h"
#include "zmq/dealer_endpoint.h"
#include "zmq/router_endpoint.h"
#include "zmq/zmq_service.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <latch>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace
{

using bahamut::ipc::Channel;
using bahamut::ipc::Ipp;
using bahamut::ipc::IppMessage;
using bahamut::ipc::ParseIp;
using bahamut::ipc::ZmqService;

TEST_CASE("IPP raw value packs and unpacks the IP and port", "[common][ipc-transport]")
{
    const std::uint32_t ip   = ParseIp("10.0.0.1").value_or(0);
    const std::uint16_t port = 5555;
    const Ipp           ipp(ip, port);

    const std::uint64_t expectedRaw = static_cast<std::uint64_t>(ip) | (static_cast<std::uint64_t>(port) << 32);
    BAHAMUT_REQUIRE(ipp.RawIpp() == expectedRaw, "RawIpp must pack ip in the low 32 bits and port in the high 32 bits");

    const Ipp rebuilt(ipp.RawIpp());
    BAHAMUT_REQUIRE((rebuilt == ipp && rebuilt.Ip() == ip && rebuilt.Port() == port), "Ipp(uint64_t) must reconstruct the same ip and port RawIpp packed");
}

TEST_CASE("IPP orders compares and hashes by IP and port", "[common][ipc-transport]")
{
    const Ipp lower(ParseIp("10.0.0.1").value_or(0), 100);
    const Ipp higher(ParseIp("10.0.0.1").value_or(0), 200);
    const Ipp copyOfLower(ParseIp("10.0.0.1").value_or(0), 100);

    BAHAMUT_REQUIRE((lower < higher && !(higher < lower)), "operator< must order by ip then port");

    BAHAMUT_REQUIRE((lower == copyOfLower && !(lower == higher)), "operator== must compare ip and port");

    const std::hash<Ipp> hasher;
    BAHAMUT_REQUIRE(hasher(lower) == hasher(copyOfLower), "equal Ipp values must hash identically");
}

TEST_CASE("IP string and parse IP round-trip a dotted quad", "[common][ipc-transport]")
{
    const auto parsed = ParseIp("192.168.1.10");
    BAHAMUT_REQUIRE(parsed.has_value(), "ParseIp must accept a well-formed dotted quad");

    const Ipp ipp(*parsed, 0);
    BAHAMUT_REQUIRE(ipp.IpString() == "192.168.1.10", "IpString must round-trip the parsed dotted quad");

    const Ipp withPort(*parsed, 80);
    BAHAMUT_REQUIRE(withPort.ToString() == "192.168.1.10:80", "ToString must render ip:port");

    static constexpr std::string_view kMalformed[] = {
        "",
        "1.2.3",
        "1.2.3.4.5",
        "1.2.3.256",
        "1..3.4",
        "a.b.c.d",
        "1.2.3.4 ",
    };

    for (std::string_view malformed : kMalformed)
    {
        BAHAMUT_REQUIRE(!ParseIp(malformed).has_value(), "ParseIp must reject malformed input");
    }
}

TEST_CASE("IPC channel hands a published message off to its peer", "[common][ipc-transport]")
{
    using namespace bahamut::ipc;
    IpcTransport transport({}, false);
    const Ipp    peer(1);
    PeerNonce    nonce{};
    nonce[0] = 1;
    REQUIRE(transport.ConfigurePeer(peer));
    Channel channel(transport);
    REQUIRE(channel.ActivatePeer(peer, nonce));
    const IpcEnvelope sent{ { MessageScope::Session, 1, 1, 1, nonce }, ClientBoundPackets{ 1, { 1, 2, 3 }, false } };
    REQUIRE(channel.Publish(peer, sent) == PublicationResult::Queued);
    std::vector<std::uint8_t> frame;
    static_cast<void>(transport.FlushOutbound(IpcTransport::NowMillis(), [&](const auto&, auto bytes)
                                              {
                                                  frame.assign(bytes.begin(), bytes.end());
                                                  return SendResult::Accepted;
                                              }));
    REQUIRE(transport.Receive(peer, frame));
    Ipp         source;
    IpcEnvelope received;
    REQUIRE(channel.TryReceive(source, received));
    CHECK(source == peer);
    CHECK(received.scope == sent.scope);
    CHECK((std::get<ClientBoundPackets>(received.message).stream == std::vector<std::uint8_t>{ 1, 2, 3 }));
    CHECK_FALSE(channel.TryReceive(source, received));
}

template <typename ChannelT>
bool PollUntil(ChannelT& channel, bahamut::ipc::Ipp& peer, bahamut::ipc::IpcEnvelope& out, std::chrono::milliseconds budget)
{
    const auto deadline = std::chrono::steady_clock::now() + budget;
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (channel.TryReceive(peer, out))
        {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return false;
}

TEST_CASE("IPC Router and Dealer exchange messages over loopback", "[common][ipc-transport]")
{
    using namespace bahamut::ipc;
    ZmqService service("ipc-transport-test-io");
    const Ipp  mapPeer(ParseIp("127.0.0.1").value(), 54321), worldPeer(1);
    auto       router = service.RegisterRouter("inproc://f3-ipc-transport-test", { mapPeer });
    auto       dealer = service.RegisterDealer("inproc://f3-ipc-transport-test", mapPeer.RawIpp(), worldPeer);
    PeerNonce  nonce{};
    nonce[0] = 1;
    REQUIRE(router.ActivatePeer(mapPeer, nonce));
    REQUIRE(dealer.ActivatePeer(worldPeer, nonce));
    const IpcEnvelope sent{ { MessageScope::Session, 1, 1, 1, nonce }, ClientBoundPackets{ 1, { 0xDE, 0xAD, 0xBE, 0xEF }, false } };
    REQUIRE(dealer.Publish(worldPeer, sent) == PublicationResult::Queued);
    Ipp         source;
    IpcEnvelope received;
    REQUIRE(PollUntil(router, source, received, std::chrono::milliseconds(3000)));
    CHECK(source == mapPeer);
    CHECK(received.scope == sent.scope);
    CHECK(std::get<ClientBoundPackets>(received.message).stream == std::get<ClientBoundPackets>(sent.message).stream);
    REQUIRE(router.Publish(mapPeer, received) == PublicationResult::Queued);
    REQUIRE(PollUntil(dealer, source, received, std::chrono::milliseconds(3000)));
    CHECK(source == worldPeer);
    CHECK(received.scope == sent.scope);
    CHECK(std::get<ClientBoundPackets>(received.message).stream == std::get<ClientBoundPackets>(sent.message).stream);
}

} // namespace

namespace
{

using namespace bahamut::ipc;
using bahamut::common::IpcPolicy;
using TransportFrames = std::vector<std::vector<std::uint8_t>>;

PeerNonce TransportNonce(std::uint8_t value = 1)
{
    PeerNonce nonce{};
    nonce[0] = value;
    return nonce;
}

IpcScope TransportScope(std::uint8_t incarnation = 1)
{
    return { MessageScope::Session, 1, 1, 1, TransportNonce(incarnation) };
}

IpcEnvelope TransportPackets(std::uint8_t marker, std::size_t streamBytes = 29, std::uint8_t incarnation = 1)
{
    return { TransportScope(incarnation), ClientBoundPackets{ 1, std::vector<std::uint8_t>(streamBytes, marker), false } };
}

std::vector<std::uint8_t> TransportBytes(const IpcEnvelope& envelope)
{
    const auto bytes = EncodeEnvelope(envelope.scope, envelope.message);
    REQUIRE(bytes.has_value());
    return *bytes;
}

std::shared_ptr<IpcTransport> MakeTransport(bool router, std::uint64_t& now, const std::vector<Ipp>& peers, IpcPolicy policy = {}, std::shared_ptr<IpcBudget> budget = {})
{
    auto transport = std::make_shared<IpcTransport>(policy, router, std::move(budget), [&now]
                                                    {
                                                        return now;
                                                    });
    for (const auto& peer : peers)
    {
        REQUIRE(transport->ConfigurePeer(peer));
        REQUIRE(transport->ActivatePeer(peer, TransportNonce()));
    }
    return transport;
}

template <typename Predicate>
bool TransportUntil(Predicate predicate)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    do
    {
        if (predicate())
        {
            return true;
        }
        std::this_thread::yield();
    } while (std::chrono::steady_clock::now() < deadline);
    return false;
}

TEST_CASE("IPC Dealer retries the retained head before later work", "[common][ipc-transport]")
{
    std::uint64_t                          now = 1000;
    const Ipp                              peer(1);
    auto                                   transport = MakeTransport(false, now, { peer });
    DealerEndpoint                         endpoint("inproc://ipc-script-dealer", 2, peer, transport);
    Channel                                channel(*transport);
    const auto                             a      = TransportPackets(1);
    const auto                             b      = TransportPackets(2);
    const auto                             aBytes = TransportBytes(a);
    const auto                             bBytes = TransportBytes(b);
    std::vector<std::vector<std::uint8_t>> attempts;
    std::vector<std::vector<std::uint8_t>> accepted;
    endpoint.SetSendOperation([&](const Ipp& destination, std::span<const std::uint8_t> bytes)
                              {
                                  CHECK(destination == peer);
                                  attempts.emplace_back(bytes.begin(), bytes.end());
                                  if (attempts.size() <= 2)
                                  {
                                      return SendResult::WouldBlock;
                                  }
                                  accepted.emplace_back(bytes.begin(), bytes.end());
                                  return SendResult::Accepted;
                              });
    REQUIRE(channel.Publish(peer, a) == PublicationResult::Queued);
    REQUIRE(channel.Publish(peer, b) == PublicationResult::Queued);
    endpoint.FlushOutbound(now);
    CHECK(attempts == TransportFrames{ aBytes });
    CHECK(accepted.empty());
    endpoint.FlushOutbound(now);
    CHECK(attempts == TransportFrames{ aBytes, aBytes });
    CHECK(accepted.empty());
    endpoint.FlushOutbound(now);
    CHECK(attempts == TransportFrames{ aBytes, aBytes, aBytes, bBytes });
    CHECK(accepted == TransportFrames{ aBytes, bBytes });
    endpoint.FlushOutbound(now);
    CHECK(attempts.size() == 4);
    CHECK(transport->Usage(peer).messages == 0);
}

TEST_CASE("IPC Router blocked peer preserves FIFO and healthy progress", "[common][ipc-transport]")
{
    std::uint64_t                          now = 1000;
    const Ipp                              a(1), b(2);
    auto                                   transport = MakeTransport(true, now, { a, b });
    RouterEndpoint                         endpoint("inproc://ipc-script-router", transport);
    const auto                             a1 = TransportPackets(1), a2 = TransportPackets(2), b1 = TransportPackets(3);
    bool                                   blocked = true;
    std::vector<std::vector<std::uint8_t>> aAttempts, aAccepted, bAccepted;
    endpoint.SetSendOperation([&](const Ipp& peer, std::span<const std::uint8_t> bytes)
                              {
                                  if (peer == a)
                                  {
                                      aAttempts.emplace_back(bytes.begin(), bytes.end());
                                      if (blocked)
                                      {
                                          return SendResult::WouldBlock;
                                      }
                                      aAccepted.emplace_back(bytes.begin(), bytes.end());
                                  }
                                  else
                                  {
                                      bAccepted.emplace_back(bytes.begin(), bytes.end());
                                  }
                                  return SendResult::Accepted;
                              });
    REQUIRE(transport->Publish(a, a1) == PublicationResult::Queued);
    REQUIRE(transport->Publish(b, b1) == PublicationResult::Queued);
    REQUIRE(transport->Publish(a, a2) == PublicationResult::Queued);
    endpoint.FlushOutbound(now);
    REQUIRE(bAccepted == TransportFrames{ TransportBytes(b1) });
    CHECK(aAccepted.empty());
    endpoint.FlushOutbound(now);
    CHECK(aAttempts == TransportFrames{ TransportBytes(a1), TransportBytes(a1) });
    blocked = false;
    endpoint.FlushOutbound(now);
    CHECK(aAccepted == TransportFrames{ TransportBytes(a1), TransportBytes(a2) });
    endpoint.FlushOutbound(now);
    CHECK(aAccepted.size() == 2);
    CHECK(bAccepted.size() == 1);
}

TEST_CASE("IPC publication preserves cross-producer lifecycle order", "[common][ipc-transport]")
{
    std::uint64_t  now = 1000;
    const Ipp      peer(1);
    auto           transport = MakeTransport(false, now, { peer });
    Channel        channel(*transport);
    DealerEndpoint endpoint("inproc://ipc-producer-order", 2, peer, transport);
    SessionBegin   begin;
    begin.sessionId                   = 1;
    begin.worldRegistrationGeneration = 1;
    const IpcEnvelope beginEnvelope{ TransportScope(), begin };
    const IpcEnvelope drainEnvelope{ TransportScope(), MapDrainPendingSends{ 1 } };
    std::latch        beginPublished(1);
    PublicationResult beginResult = PublicationResult::Rejected, drainResult = PublicationResult::Rejected;
    std::jthread      listener([&]
                               {
                              beginResult = channel.Publish(peer, beginEnvelope);
                              beginPublished.count_down();
                               });
    std::jthread      reactor([&]
                              {
                             beginPublished.wait();
                             drainResult = channel.Publish(peer, drainEnvelope);
                              });
    listener.join();
    reactor.join();
    REQUIRE(beginResult == PublicationResult::Queued);
    REQUIRE(drainResult == PublicationResult::Queued);
    std::vector<std::vector<std::uint8_t>> accepted;
    endpoint.SetSendOperation([&](const Ipp&, std::span<const std::uint8_t> bytes)
                              {
                                  accepted.emplace_back(bytes.begin(), bytes.end());
                                  return SendResult::Accepted;
                              });
    endpoint.FlushOutbound(now);
    CHECK(accepted == TransportFrames{ TransportBytes(beginEnvelope), TransportBytes(drainEnvelope) });

    REQUIRE(channel.Publish(peer, beginEnvelope) == PublicationResult::Queued);
    std::latch   closed(1);
    std::jthread owner([&]
                       {
                           channel.Close(peer, TransportNonce(), IpcFaultReason::OwnerClosed);
                           closed.count_down();
                       });
    std::jthread lateProducer([&]
                              {
                                  closed.wait();
                                  drainResult = channel.Publish(peer, drainEnvelope);
                              });
    owner.join();
    lateProducer.join();
    CHECK(drainResult == PublicationResult::Rejected);
    endpoint.FlushOutbound(now);
    CHECK(accepted.size() == 2);
    CHECK_FALSE(channel.ActivatePeer(peer, TransportNonce(2)));
    channel.AcknowledgeClosure(peer, TransportNonce(2));
    CHECK_FALSE(channel.ActivatePeer(peer, TransportNonce(2)));
    channel.AcknowledgeClosure(peer, TransportNonce());
    REQUIRE(channel.ActivatePeer(peer, TransportNonce(2)));
    channel.Close(peer, TransportNonce(), IpcFaultReason::OwnerClosed);
    channel.AcknowledgeClosure(peer, TransportNonce());
    CHECK(channel.Publish(peer, TransportPackets(3, 29, 2)) == PublicationResult::Queued);
}

TEST_CASE("IPC scope discard releases only the closed attachment", "[common][ipc-transport]")
{
    std::uint64_t   now = 1000;
    const Ipp       a(1);
    const IpcPolicy policy{ 81, 356, 356, 4, 4, 10000 };
    auto            budget              = std::make_shared<IpcBudget>(policy);
    auto            transport           = MakeTransport(true, now, { a }, policy, budget);
    const auto      closed              = TransportPackets(1);
    auto            survivor            = TransportPackets(2);
    survivor.scope.attachmentGeneration = 2;
    REQUIRE(transport->Publish(a, closed) == PublicationResult::Queued);
    REQUIRE(transport->Publish(a, closed, true) == PublicationResult::HeldForAdmission);
    REQUIRE(transport->Publish(a, survivor, true) == PublicationResult::HeldForAdmission);
    REQUIRE(transport->Receive(a, TransportBytes(closed)));
    CHECK(budget->Usage(false).messages == 3);
    CHECK(budget->Usage(true).messages == 1);

    transport->DiscardScope(a, closed.scope);
    CHECK(budget->Usage(false).bytes == 89);
    CHECK(budget->Usage(true).bytes == 0);
    transport->DiscardScope(a, closed.scope);
    CHECK(budget->Usage(false).bytes == 89);
    Ipp         source;
    IpcEnvelope incoming;
    CHECK_FALSE(transport->TryReceive(source, incoming));
    REQUIRE(transport->ReleaseAdmission(a, survivor.scope).size() == 1);
    std::vector<std::vector<std::uint8_t>> sent;
    transport->FlushOutbound(now, [&](const Ipp&, std::span<const std::uint8_t> bytes)
                             {
                                 sent.emplace_back(bytes.begin(), bytes.end());
                                 return SendResult::Accepted;
                             });
    REQUIRE(sent.size() == 1);
    CHECK(sent.front() == TransportBytes(survivor));
    CHECK(budget->Usage(false).bytes == 0);

    SECTION("scope discard cannot extend the survivor stall deadline")
    {
        auto stalled = MakeTransport(true, now, { a });
        REQUIRE(stalled->Publish(a, closed) == PublicationResult::Queued);
        REQUIRE(stalled->Publish(a, survivor) == PublicationResult::Queued);
        now = 10999;
        stalled->DiscardScope(a, closed.scope);
        now                  = 11000;
        std::size_t attempts = 0;
        static_cast<void>(stalled->FlushOutbound(now, [&](const auto&, auto)
                                                 {
                                                     ++attempts;
                                                     return SendResult::Accepted;
                                                 }));
        CHECK(attempts == 0);
        IpcFault fault;
        REQUIRE(stalled->TryReceiveFault(fault));
        CHECK(fault.reason == IpcFaultReason::Stall);
    }
}

TEST_CASE("IPC admission holds preserve scope order and peer progress", "[common][ipc-transport]")
{
    std::uint64_t now = 1000;
    const Ipp     peer(1);
    auto          budget                               = std::make_shared<IpcBudget>(IpcPolicy{});
    auto          transport                            = MakeTransport(true, now, { peer }, {}, budget);
    const auto    a1                                   = TransportPackets(1);
    const auto    a2                                   = TransportPackets(2);
    const auto    a3                                   = TransportPackets(3);
    auto          b1                                   = TransportPackets(4);
    b1.scope.sessionId                                 = 2;
    std::get<ClientBoundPackets>(b1.message).sessionId = 2;
    const IpcEnvelope heartbeat{ { MessageScope::Peer, 0, 0, 0, TransportNonce() }, Heartbeat{} };
    REQUIRE(transport->Publish(peer, a1, true) == PublicationResult::HeldForAdmission);
    REQUIRE(transport->Publish(peer, b1) == PublicationResult::Queued);
    REQUIRE(transport->Publish(peer, heartbeat) == PublicationResult::Queued);
    REQUIRE(transport->Publish(peer, a2) == PublicationResult::Queued);
    TransportFrames sent;
    const auto      send = [&](const Ipp& destination, std::span<const std::uint8_t> bytes)
    {
        CHECK(destination == peer);
        sent.emplace_back(bytes.begin(), bytes.end());
        return SendResult::Accepted;
    };
    transport->FlushOutbound(now, send);
    CHECK(sent == TransportFrames{ TransportBytes(b1), TransportBytes(heartbeat) });
    const auto heldBytes = TransportBytes(a1).size() + TransportBytes(a2).size() + 2 * sizeof(std::uint64_t);
    CHECK(budget->Usage(false).bytes == heldBytes);
    CHECK(budget->Usage(false).messages == 2);

    now += IpcPolicy{}.stallTimeoutMillis;
    transport->FlushOutbound(now, send);
    IpcFault fault;
    CHECK_FALSE(transport->TryReceiveFault(fault));
    REQUIRE(transport->ReleaseAdmission(peer, a1.scope).size() == 1);
    CHECK(transport->ReleaseAdmission(peer, a1.scope).empty());
    CHECK(budget->Usage(false).bytes == heldBytes);
    CHECK(budget->Usage(false).messages == 2);
    REQUIRE(transport->Publish(peer, a3) == PublicationResult::Queued);
    transport->FlushOutbound(now, send);
    CHECK(sent == TransportFrames{ TransportBytes(b1), TransportBytes(heartbeat), TransportBytes(a1), TransportBytes(a2), TransportBytes(a3) });
    CHECK(budget->Usage(false).bytes == 0);
    CHECK(budget->Usage(false).messages == 0);
    transport->Stop();
    CHECK(budget->Usage(false).messages == 0);
}

TEST_CASE("IPC held-only work starts stall timing at admission release", "[common][ipc-transport]")
{
    std::uint64_t now = 1000;
    const Ipp     peer(1);
    auto          transport = MakeTransport(true, now, { peer });
    const auto    held      = TransportPackets(1);
    REQUIRE(transport->Publish(peer, held, true) == PublicationResult::HeldForAdmission);
    SECTION("discarding the last sendable scope leaves no stall clock")
    {
        auto other = TransportPackets(2);
        ++other.scope.attachmentGeneration;
        REQUIRE(transport->Publish(peer, other) == PublicationResult::Queued);
        transport->DiscardScope(peer, other.scope);
    }
    std::size_t attempts = 0;
    const auto  blocked  = [&](const Ipp&, std::span<const std::uint8_t>)
    {
        ++attempts;
        return SendResult::WouldBlock;
    };
    now += IpcPolicy{}.stallTimeoutMillis;
    transport->FlushOutbound(now, blocked);
    CHECK(attempts == 0);
    IpcFault fault;
    CHECK_FALSE(transport->TryReceiveFault(fault));
    REQUIRE(transport->Usage(peer).messages == 1);
    REQUIRE(transport->ReleaseAdmission(peer, held.scope).size() == 1);
    now += IpcPolicy{}.stallTimeoutMillis - 1;
    transport->FlushOutbound(now, blocked);
    CHECK(attempts == 1);
    CHECK_FALSE(transport->TryReceiveFault(fault));
    ++now;
    transport->FlushOutbound(now, blocked);
    CHECK(attempts == 1);
    REQUIRE(transport->TryReceiveFault(fault));
    CHECK(fault.reason == IpcFaultReason::Stall);
    CHECK(fault.stalledMillis == IpcPolicy{}.stallTimeoutMillis);
    CHECK(transport->Usage(peer).messages == 0);
}

TEST_CASE("IPC budget charges each ownership transition once", "[common][ipc-transport]")
{
    std::uint64_t   now = 1000;
    const Ipp       a(1), b(2);
    const IpcPolicy policy{ 81, 178, 267, 2, 3, 10000 };
    auto            budget    = std::make_shared<IpcBudget>(policy);
    auto            transport = MakeTransport(true, now, { a, b }, policy, budget);
    const auto      packet    = TransportPackets(1);
    const auto      bytes     = TransportBytes(packet);
    REQUIRE(bytes.size() == 81);
    REQUIRE(transport->Publish(a, packet, true) == PublicationResult::HeldForAdmission);
    REQUIRE(transport->Publish(a, packet, true) == PublicationResult::HeldForAdmission);
    REQUIRE(transport->Publish(b, packet) == PublicationResult::Queued);
    CHECK(budget->Usage(false).bytes == 267);
    CHECK(budget->Usage(false).messages == 3);
    CHECK(transport->ReleaseAdmission(a, packet.scope).size() == 2);
    CHECK(transport->ReleaseAdmission(a, packet.scope).empty());
    transport->FlushOutbound(now, [](const Ipp&, std::span<const std::uint8_t>)
                             {
                                 return SendResult::WouldBlock;
                             });
    CHECK(budget->Usage(false).bytes == 267);
    CHECK(transport->Receive(a, bytes));
    CHECK(transport->Receive(a, bytes));
    CHECK(budget->Usage(true).bytes == 178);
    Ipp         source;
    IpcEnvelope incoming;
    REQUIRE(transport->TryReceive(source, incoming));
    CHECK(budget->Usage(true).bytes == 89);
    CHECK(budget->Usage(false).bytes == 267);

    SECTION("aggregate byte pressure closes only the attempting peer")
    {
        CHECK(transport->Publish(b, packet) == PublicationResult::Rejected);
        transport->FlushOutbound(now, [](const Ipp&, std::span<const std::uint8_t>)
                                 {
                                     return SendResult::WouldBlock;
                                 });
        CHECK(budget->Usage(false).bytes == 178);
        CHECK(budget->Usage(true).bytes == 89);
        IpcFault fault;
        REQUIRE(transport->TryReceiveFault(fault));
        CHECK(fault.peer == b);
        CHECK(fault.reason == IpcFaultReason::QueueLimitExceeded);
        CHECK_FALSE(transport->TryReceiveFault(fault));
    }
    SECTION("inbound pressure releases the captured peer in both directions")
    {
        REQUIRE(transport->Receive(a, bytes));
        CHECK_FALSE(transport->Receive(a, bytes));
        transport->FlushOutbound(now, [](const Ipp&, std::span<const std::uint8_t>)
                                 {
                                     return SendResult::WouldBlock;
                                 });
        CHECK(budget->Usage(true).bytes == 0);
        CHECK(budget->Usage(false).bytes == 89);
    }
    SECTION("acceptance and purge each release once")
    {
        transport->FlushOutbound(now, [](const Ipp&, std::span<const std::uint8_t>)
                                 {
                                     return SendResult::Accepted;
                                 });
        CHECK(budget->Usage(false).bytes == 0);
        transport->Stop();
        transport->Stop();
        CHECK(budget->Usage(true).bytes == 0);
        CHECK(budget->Usage(false).messages == 0);
    }
    SECTION("count pressure is independent of the byte cap")
    {
        const IpcPolicy countPolicy{ 81, 1000, 2000, 1, 2, 10000 };
        auto            counted = MakeTransport(true, now, { a, b }, countPolicy);
        REQUIRE(counted->Publish(a, packet) == PublicationResult::Queued);
        CHECK(counted->Publish(a, packet) == PublicationResult::Rejected);
        CHECK(counted->Publish(b, packet) == PublicationResult::Queued);
    }
    SECTION("byte pressure is independent of the count cap")
    {
        const IpcPolicy bytePolicy{ 81, 178, 1000, 10, 20, 10000 };
        auto            counted = MakeTransport(true, now, { a, b }, bytePolicy);
        REQUIRE(counted->Publish(a, packet) == PublicationResult::Queued);
        REQUIRE(counted->Publish(a, packet) == PublicationResult::Queued);
        CHECK(counted->Publish(a, packet) == PublicationResult::Rejected);
        CHECK(counted->Publish(b, packet) == PublicationResult::Queued);
    }
    SECTION("endpoints share the process total")
    {
        const Ipp c(3);
        auto      anotherEndpoint = MakeTransport(false, now, { c }, policy, budget);
        CHECK(anotherEndpoint->Publish(c, packet) == PublicationResult::Rejected);
        CHECK(budget->Usage(false).bytes == 267);
        IpcFault fault;
        REQUIRE(anotherEndpoint->TryReceiveFault(fault));
        CHECK(fault.peer == c);
        CHECK(fault.reason == IpcFaultReason::QueueLimitExceeded);
    }
    SECTION("simultaneous producers cannot over-reserve")
    {
        const IpcPolicy   countPolicy{ 81, 1000, 2000, 1, 2, 10000 };
        auto              counted = MakeTransport(true, now, { a }, countPolicy);
        std::latch        start(1);
        PublicationResult first{}, second{};
        std::jthread      one([&]
                              {
                             start.wait();
                             first = counted->Publish(a, packet);
                              });
        std::jthread      two([&]
                              {
                             start.wait();
                             second = counted->Publish(a, packet);
                              });
        start.count_down();
        one.join();
        two.join();
        CHECK((first == PublicationResult::Queued) != (second == PublicationResult::Queued));
        counted->FlushOutbound(now, [](const Ipp&, std::span<const std::uint8_t>)
                               {
                                   return SendResult::WouldBlock;
                               });
        CHECK(counted->Usage(a).messages == 0);
    }
    SECTION("stale input and bootstrap cannot consume normal capacity")
    {
        CHECK_FALSE(transport->Receive(a, TransportBytes(TransportPackets(1, 29, 2))));
        const IpcEnvelope hello{ { MessageScope::Bootstrap }, PeerHello{ TransportNonce(3) } };
        CHECK(transport->PublishBootstrap(a, hello) == PublicationResult::Queued);
        CHECK(transport->PublishBootstrap(a, hello) == PublicationResult::Queued);
        CHECK(transport->PublishBootstrap(a, { { MessageScope::Bootstrap }, PeerHello{ TransportNonce(4) } }) == PublicationResult::Rejected);
        CHECK(budget->Usage(false).bytes == 267);
        CHECK(budget->Usage(true).bytes == 89);
    }
}

TEST_CASE("IPC incoming reservations transfer to their receiver", "[common][ipc-transport]")
{
    static_assert(!std::is_copy_constructible_v<IncomingReservation>);
    static_assert(!std::is_copy_assignable_v<IncomingReservation>);
    static_assert(std::is_nothrow_move_constructible_v<IncomingReservation>);
    static_assert(std::is_nothrow_move_assignable_v<IncomingReservation>);

    std::uint64_t now = 1000;
    const Ipp     peer(1);
    auto          budget    = std::make_shared<IpcBudget>(IpcPolicy{});
    auto          transport = MakeTransport(true, now, { peer }, {}, budget);
    Channel       channel(*transport);
    const auto    packet = TransportPackets(1);
    const auto    bytes  = TransportBytes(packet);
    const auto    charge = bytes.size() + sizeof(std::uint64_t);
    Ipp           source;
    IpcEnvelope   received;

    REQUIRE(transport->Receive(peer, bytes));
    REQUIRE(channel.TryReceive(source, received));
    CHECK(budget->Usage(true).messages == 0);
    CHECK(budget->Usage(true).bytes == 0);

    const IpcEnvelope hello{ { MessageScope::Bootstrap }, PeerHello{ TransportNonce(2) } };
    REQUIRE(transport->Receive(peer, TransportBytes(hello)));
    IncomingReservation control;
    REQUIRE(channel.TryReceive(source, received, control));
    CHECK(received.scope.kind == MessageScope::Bootstrap);
    CHECK_FALSE(control);
    CHECK(transport->ReceptionPaused());
    transport->CompleteBootstrap(source, received);
    CHECK_FALSE(transport->ReceptionPaused());
    CHECK(budget->Usage(true).messages == 0);

    REQUIRE(transport->Receive(peer, bytes));
    IncomingReservation receiver;
    {
        IncomingReservation original;
        REQUIRE(channel.TryReceive(source, received, original));
        REQUIRE(original);
        CHECK(source == peer);
        CHECK(received.scope == packet.scope);
        CHECK(std::get<ClientBoundPackets>(received.message).stream == std::get<ClientBoundPackets>(packet.message).stream);
        receiver = std::move(original);
        CHECK_FALSE(original);
        original.Release();
        CHECK(budget->Usage(true).bytes == charge);
    }
    CHECK(budget->Usage(true).messages == 1);
    CHECK(budget->Usage(true).bytes == charge);
    CHECK(transport->Usage(peer, true).bytes == charge);
    {
        IncomingReservation moved(std::move(receiver));
        REQUIRE(moved);
        CHECK_FALSE(receiver);
        receiver.Release();
        CHECK(budget->Usage(true).messages == 1);

        SECTION("destruction releases the transferred reservation")
        {
            CHECK(budget->Usage(true).bytes == charge);
        }
        SECTION("explicit Release is idempotent")
        {
            moved.Release();
            moved.Release();
            CHECK_FALSE(moved);
            CHECK(budget->Usage(true).messages == 0);
            CHECK(budget->Usage(true).bytes == 0);
        }
        SECTION("move assignment releases the previous ownership")
        {
            REQUIRE(transport->Receive(peer, bytes));
            IncomingReservation replacement;
            REQUIRE(channel.TryReceive(source, received, replacement));
            CHECK(budget->Usage(true).messages == 2);
            moved = std::move(replacement);
            replacement.Release();
            CHECK_FALSE(replacement);
            CHECK(budget->Usage(true).messages == 1);
            CHECK(budget->Usage(true).bytes == charge);
        }
        SECTION("scope discard releases queued entries only")
        {
            REQUIRE(transport->Receive(peer, bytes));
            transport->DiscardScope(peer, packet.scope);
            CHECK(budget->Usage(true).messages == 1);
            CHECK(budget->Usage(true).bytes == charge);
        }
        SECTION("closure releases queued entries only")
        {
            REQUIRE(transport->Receive(peer, bytes));
            transport->Close(peer, TransportNonce(), IpcFaultReason::OwnerClosed);
            transport->FlushOutbound(now, [](const Ipp&, std::span<const std::uint8_t>)
                                     {
                                         return SendResult::Accepted;
                                     });
            CHECK(budget->Usage(true).messages == 1);
            CHECK(budget->Usage(true).bytes == charge);
        }
        SECTION("receiver ownership outlives the transport")
        {
            REQUIRE(transport->Receive(peer, bytes));
            transport.reset();
            CHECK(budget->Usage(true).messages == 1);
            CHECK(budget->Usage(true).bytes == charge);
        }
    }
    CHECK(budget->Usage(true).messages == 0);
    CHECK(budget->Usage(true).bytes == 0);
}

TEST_CASE("IPC stall deadline precedes the next attempt", "[common][ipc-transport]")
{
    std::uint64_t now = 1000;
    const Ipp     a(1), b(2);
    auto          transport = MakeTransport(true, now, { a, b });
    REQUIRE(transport->Publish(a, TransportPackets(1)) == PublicationResult::Queued);
    std::size_t attempts = 0;
    auto        blocked  = [&](const Ipp&, std::span<const std::uint8_t>)
    {
        ++attempts;
        return SendResult::WouldBlock;
    };
    transport->FlushOutbound(now, blocked);
    now = 10999;
    REQUIRE(transport->Publish(a, TransportPackets(2)) == PublicationResult::Queued);
    const IpcEnvelope heartbeat{ { MessageScope::Peer, 0, 0, 0, TransportNonce() }, Heartbeat{} };
    REQUIRE(transport->Receive(a, TransportBytes(heartbeat)));
    REQUIRE(transport->Publish(b, TransportPackets(4)) == PublicationResult::Queued);
    transport->FlushOutbound(now, [&](const Ipp& peer, std::span<const std::uint8_t>)
                             {
                                 ++attempts;
                                 return peer == a ? SendResult::WouldBlock : SendResult::Accepted;
                             });
    CHECK(attempts == 3);
    now = 11000;
    transport->FlushOutbound(now, blocked);
    CHECK(attempts == 3);
    IpcFault fault;
    REQUIRE(transport->TryReceiveFault(fault));
    CHECK(fault.reason == IpcFaultReason::Stall);
    CHECK(fault.stalledMillis == 10000);
    CHECK(fault.peer == a);

    now             = 1000;
    auto progressed = MakeTransport(false, now, { a });
    REQUIRE(progressed->Publish(a, TransportPackets(1)) == PublicationResult::Queued);
    REQUIRE(progressed->Publish(a, TransportPackets(2)) == PublicationResult::Queued);
    now               = 5000;
    std::size_t calls = 0;
    progressed->FlushOutbound(now, [&](const Ipp&, std::span<const std::uint8_t>)
                              {
                                  return ++calls == 1 ? SendResult::Accepted : SendResult::WouldBlock;
                              });
    now = 14999;
    progressed->FlushOutbound(now, blocked);
    CHECK_FALSE(progressed->TryReceiveFault(fault));
    now = 15000;
    progressed->FlushOutbound(now, blocked);
    REQUIRE(progressed->TryReceiveFault(fault));
    CHECK(fault.reason == IpcFaultReason::Stall);
}

TEST_CASE("IPC batches bound work and preserve Router fairness", "[common][ipc-transport]")
{
    std::uint64_t    now = 1000;
    std::vector<Ipp> peers;
    for (std::uint64_t i = 1; i <= 65; ++i)
    {
        peers.emplace_back(i);
    }
    auto           transport = MakeTransport(true, now, peers);
    RouterEndpoint endpoint("inproc://ipc-batch-fairness", transport);
    for (const auto& peer : peers)
    {
        REQUIRE(transport->Publish(peer, TransportPackets(1)) == PublicationResult::Queued);
    }
    std::vector<Ipp> attempts;
    endpoint.SetSendOperation([&](const Ipp& peer, std::span<const std::uint8_t>)
                              {
                                  attempts.push_back(peer);
                                  return SendResult::WouldBlock;
                              });
    endpoint.FlushOutbound(now);
    REQUIRE(attempts.size() == 64);
    CHECK(std::find(attempts.begin(), attempts.end(), peers.back()) == attempts.end());
    endpoint.FlushOutbound(now);
    REQUIRE(attempts.size() == 128);
    CHECK(attempts[64] == peers.back());
    CHECK(std::count(attempts.begin(), attempts.begin() + 64, peers.front()) == 1);
    CHECK(std::count(attempts.begin() + 64, attempts.end(), peers.back()) == 1);

    SECTION("control attempts cannot starve normal data across passes")
    {
        for (const auto& peer : peers)
        {
            REQUIRE(transport->PublishBootstrap(peer, { { MessageScope::Bootstrap }, PeerHello{ TransportNonce(3) } }) == PublicationResult::Queued);
        }
        std::size_t dataAttempts = 0, controlAttempts = 0;
        endpoint.SetSendOperation([&](const Ipp&, std::span<const std::uint8_t> bytes)
                                  {
                                      const auto scope = InspectEnvelope(bytes);
                                      REQUIRE(scope.has_value());
                                      if (scope->kind == MessageScope::Bootstrap)
                                      {
                                          ++controlAttempts;
                                      }
                                      else
                                      {
                                          ++dataAttempts;
                                      }
                                      return SendResult::WouldBlock;
                                  });
        endpoint.FlushOutbound(now);
        CHECK(controlAttempts == 64);
        endpoint.FlushOutbound(now);
        CHECK(controlAttempts + dataAttempts == 128);
        CHECK(dataAttempts > 0);
    }
    SECTION("a receive call acquires at most 64 envelopes")
    {
        auto           receiver = MakeTransport(true, now, { peers.front() });
        zmq::context_t context(1);
        RouterEndpoint inbound("inproc://ipc-receive-batch", receiver);
        inbound.SetSocketLimits({ 128, 128, kEnvelopeMaxBytes });
        REQUIRE(inbound.Open(context));
        zmq::socket_t raw(context, zmq::socket_type::dealer);
        raw.set(zmq::sockopt::linger, 0);
        raw.set(zmq::sockopt::sndhwm, 128);
        const auto identity = peers.front().RawIpp();
        raw.set(zmq::sockopt::routing_id, zmq::const_buffer(&identity, sizeof(identity)));
        raw.connect("inproc://ipc-receive-batch");
        const auto bytes = TransportBytes(TransportPackets(1));
        for (std::size_t i = 0; i < 65; ++i)
        {
            REQUIRE(raw.send(zmq::buffer(bytes), zmq::send_flags::dontwait));
        }
        zmq_pollitem_t item{ inbound.SocketHandle(), 0, ZMQ_POLLIN, 0 };
        REQUIRE(zmq_poll(&item, 1, 3000) == 1);
        inbound.OnReadable();
        CHECK(receiver->Usage(peers.front(), true).messages == 64);
        inbound.OnReadable();
        CHECK(receiver->Usage(peers.front(), true).messages == 65);
        inbound.Close();
    }
}

TEST_CASE("IPC malformed multipart closes its socket", "[common][ipc-transport]")
{
    std::uint64_t  now = 1000;
    const Ipp      a(1), b(2);
    zmq::context_t context(1);
    SECTION("a complete bad envelope neither closes nor enters the queue")
    {
        auto transport = MakeTransport(true, now, { a });
        auto bytes     = TransportBytes(TransportPackets(1));
        bytes[4]       = 2;
        CHECK_FALSE(transport->Receive(a, bytes));
        CHECK(transport->Usage(a, true).messages == 0);
        CHECK_FALSE(transport->Stopped());
        IpcFault fault;
        CHECK_FALSE(transport->TryReceiveFault(fault));
        CHECK(transport->Publish(a, TransportPackets(2)) == PublicationResult::Queued);
    }
    SECTION("Dealer rejects the first multipart frame")
    {
        auto          transport = MakeTransport(false, now, { a });
        zmq::socket_t raw(context, zmq::socket_type::router);
        raw.set(zmq::sockopt::linger, 0);
        raw.bind("inproc://ipc-bad-dealer-frames");
        DealerEndpoint endpoint("inproc://ipc-bad-dealer-frames", b.RawIpp(), a, transport);
        REQUIRE(endpoint.Open(context));
        REQUIRE(transport->Publish(a, TransportPackets(1)) == PublicationResult::Queued);
        zmq::message_t identity, body;
        REQUIRE(TransportUntil([&]
                               {
                                   endpoint.FlushOutbound(now);
                                   return raw.recv(identity, zmq::recv_flags::dontwait).has_value();
                               }));
        REQUIRE(identity.more());
        REQUIRE(raw.recv(body, zmq::recv_flags::dontwait));
        REQUIRE(raw.send(identity, zmq::send_flags::sndmore));
        const auto bytes = TransportBytes(TransportPackets(2));
        REQUIRE(raw.send(zmq::buffer(bytes), zmq::send_flags::sndmore));
        REQUIRE(raw.send(zmq::buffer(bytes), zmq::send_flags::none));
        REQUIRE(TransportUntil([&]
                               {
                                   endpoint.OnReadable();
                                   return !endpoint.Opened();
                               }));
        IpcFault fault;
        REQUIRE(transport->TryReceiveFault(fault));
        CHECK(fault.reason == IpcFaultReason::Framing);
        Ipp         peer;
        IpcEnvelope envelope;
        CHECK_FALSE(transport->TryReceive(peer, envelope));
    }
    SECTION("Router closes every association on an extra frame")
    {
        auto           transport = MakeTransport(true, now, { a, b });
        RouterEndpoint endpoint("inproc://ipc-bad-router-frames", transport);
        REQUIRE(endpoint.Open(context));
        zmq::socket_t raw(context, zmq::socket_type::dealer);
        raw.set(zmq::sockopt::linger, 0);
        const auto identity = a.RawIpp();
        raw.set(zmq::sockopt::routing_id, zmq::const_buffer(&identity, sizeof(identity)));
        raw.connect("inproc://ipc-bad-router-frames");
        const auto bytes = TransportBytes(TransportPackets(1));
        REQUIRE(raw.send(zmq::buffer(bytes), zmq::send_flags::sndmore));
        REQUIRE(raw.send(zmq::buffer(bytes), zmq::send_flags::none));
        REQUIRE(TransportUntil([&]
                               {
                                   endpoint.OnReadable();
                                   return !endpoint.Opened();
                               }));
        IpcFault first, second;
        REQUIRE(transport->TryReceiveFault(first));
        REQUIRE(transport->TryReceiveFault(second));
        CHECK(first.peer == a);
        CHECK(second.peer == b);
        CHECK(first.reason == IpcFaultReason::Framing);
        CHECK(second.reason == IpcFaultReason::Framing);
    }
}

TEST_CASE("IPC closure log names queued bytes, messages and the reason", "[common][ipc-transport]")
{
    bahamut::common::SetActiveLogSettings(bahamut::common::LogSettings{});
    const auto logPath = std::filesystem::temp_directory_path() / "bahamut_ipc_closure_log.log";
    bahamut::common::InitializeLog("ipctransporttests", logPath.string());
    std::string   text;
    std::uint64_t queuedBytes = 0;
    {
        const bahamut::test::LogCapture capture;
        std::uint64_t                   now = 1000;
        const Ipp                       a(1);
        auto                            transport = MakeTransport(true, now, { a });
        RouterEndpoint                  endpoint("inproc://ipc-closure-log", transport);
        const auto                      packets = TransportPackets(1, 400);
        REQUIRE(transport->Publish(a, packets) == PublicationResult::Queued);
        const auto queued = transport->Usage(a);
        REQUIRE(queued.messages == 1);
        queuedBytes = queued.bytes;
        endpoint.SetSendOperation([](const Ipp&, std::span<const std::uint8_t>)
                                  {
                                      return SendResult::PeerUnavailable;
                                  });
        endpoint.FlushOutbound(now);
        bahamut::common::ShutdownLog();
        text = capture.Text();
    }
    CHECK(text.find("reason=3(PeerUnavailable)") != std::string::npos);
    CHECK(text.find("queuedBytes=" + std::to_string(queuedBytes) + " queuedMessages=1 ") != std::string::npos);
    CHECK(text.find("queued=") == std::string::npos);
    CHECK(text.find("QueueLimitExceeded") == std::string::npos);
}

TEST_CASE("IPC closure log reports the inbound queue that reached its limit", "[common][ipc-transport]")
{
    bahamut::common::SetActiveLogSettings(bahamut::common::LogSettings{});
    const auto logPath = std::filesystem::temp_directory_path() / "bahamut_ipc_inbound_closure_log.log";
    bahamut::common::InitializeLog("ipctransporttests", logPath.string());
    std::string text;
    {
        const bahamut::test::LogCapture capture;
        std::uint64_t                   now = 1000;
        const Ipp                       a(1);
        const auto                      bytes     = TransportBytes(TransportPackets(1));
        auto                            transport = MakeTransport(true, now, { a }, IpcPolicy{ 81, 1000, 2000, 2, 4, 10000 });
        REQUIRE(transport->Receive(a, bytes));
        REQUIRE(transport->Receive(a, bytes));
        // A message its receiver retains still counts against the limit.
        Ipp                 source;
        IpcEnvelope         envelope;
        IncomingReservation reservation;
        REQUIRE(transport->TryReceive(source, envelope, reservation));
        CHECK_FALSE(transport->Receive(a, bytes));
        bahamut::common::ShutdownLog();
        text = capture.Text();
    }
    CHECK(text.find("reason=0(QueueLimitExceeded)") != std::string::npos);
    CHECK(text.find("queuedBytes=0 queuedMessages=0 incomingBytes=178 incomingMessages=2 ") != std::string::npos);
}

TEST_CASE("IPC terminal send and stop release retained state", "[common][ipc-transport]")
{
    std::uint64_t  now = 1000;
    const Ipp      a(1), b(2);
    auto           transport = MakeTransport(true, now, { a, b });
    RouterEndpoint endpoint("inproc://ipc-terminal-send", transport);
    REQUIRE(transport->Publish(a, TransportPackets(1)) == PublicationResult::Queued);
    REQUIRE(transport->Publish(b, TransportPackets(2)) == PublicationResult::Queued);
    endpoint.SetSendOperation([](const Ipp&, std::span<const std::uint8_t>)
                              {
                                  return SendResult::WouldBlock;
                              });
    endpoint.FlushOutbound(now);
    CHECK(transport->Usage(a).messages == 1);
    SECTION("missing peer closes only its FIFO")
    {
        endpoint.SetSendOperation([&](const Ipp& peer, std::span<const std::uint8_t>)
                                  {
                                      return peer == a ? SendResult::PeerUnavailable : SendResult::WouldBlock;
                                  });
        endpoint.FlushOutbound(now);
        CHECK(transport->Usage(a).messages == 0);
        CHECK(transport->Usage(b).messages == 1);
        IpcFault fault;
        REQUIRE(transport->TryReceiveFault(fault));
        CHECK(fault.reason == IpcFaultReason::PeerUnavailable);
    }
    SECTION("uncertain multipart state stops all later socket attempts")
    {
        std::size_t attempts = 0;
        endpoint.SetSendOperation([&](const Ipp&, std::span<const std::uint8_t>)
                                  {
                                      ++attempts;
                                      return SendResult::FramingFailure;
                                  });
        endpoint.FlushOutbound(now);
        endpoint.FlushOutbound(now);
        CHECK(attempts == 1);
        CHECK(transport->Stopped());
        CHECK(transport->Usage(a).messages == 0);
        CHECK(transport->Usage(b).messages == 0);
        IpcFault first, second;
        REQUIRE(transport->TryReceiveFault(first));
        REQUIRE(transport->TryReceiveFault(second));
        CHECK(first.reason == IpcFaultReason::Framing);
        CHECK(second.reason == IpcFaultReason::Framing);
    }
    SECTION("stop discards retained work without retry")
    {
        std::size_t attempts = 0;
        endpoint.SetSendOperation([&](const Ipp&, std::span<const std::uint8_t>)
                                  {
                                      ++attempts;
                                      return SendResult::WouldBlock;
                                  });
        endpoint.Close();
        endpoint.FlushOutbound(now);
        CHECK(attempts == 0);
        CHECK(transport->Usage(a).messages == 0);
        CHECK(transport->Usage(b).messages == 0);
        CHECK(transport->Publish(a, TransportPackets(3)) == PublicationResult::Rejected);
    }
    SECTION("Dealer stop releases its retained head")
    {
        auto           dealerTransport = MakeTransport(false, now, { a });
        DealerEndpoint dealer("inproc://ipc-dealer-stop", 2, a, dealerTransport);
        std::size_t    attempts = 0;
        dealer.SetSendOperation([&](const Ipp&, std::span<const std::uint8_t>)
                                {
                                    ++attempts;
                                    return SendResult::WouldBlock;
                                });
        REQUIRE(dealerTransport->Publish(a, TransportPackets(1)) == PublicationResult::Queued);
        dealer.FlushOutbound(now);
        CHECK(attempts == 1);
        dealer.Close();
        dealer.FlushOutbound(now);
        CHECK(attempts == 1);
        CHECK(dealerTransport->Usage(a).messages == 0);
    }
    SECTION("terminal socket results cannot retry retained bytes")
    {
        for (const auto result : { SendResult::SocketFailure, SendResult::Stopped })
        {
            auto           failed = MakeTransport(false, now, { a });
            DealerEndpoint dealer("inproc://ipc-dealer-terminal", 2, a, failed);
            REQUIRE(failed->Publish(a, TransportPackets(1)) == PublicationResult::Queued);
            std::size_t attempts = 0;
            dealer.SetSendOperation([&](const Ipp&, std::span<const std::uint8_t>)
                                    {
                                        ++attempts;
                                        return result;
                                    });
            dealer.FlushOutbound(now);
            dealer.FlushOutbound(now);
            CHECK(attempts == 1);
            CHECK(failed->Usage(a).messages == 0);
            IpcFault fault;
            REQUIRE(failed->TryReceiveFault(fault));
            CHECK(fault.reason == (result == SendResult::Stopped ? IpcFaultReason::Stopped : IpcFaultReason::SocketFailure));
        }
    }
    SECTION("socket reopen waits for every captured owner acknowledgement")
    {
        CHECK_FALSE(transport->RequestReopen());
        transport->Close(a, TransportNonce(), IpcFaultReason::OwnerClosed);
        transport->Close(b, TransportNonce(), IpcFaultReason::OwnerClosed);
        CHECK_FALSE(transport->RequestReopen());
        transport->AcknowledgeClosure(a, TransportNonce());
        CHECK_FALSE(transport->RequestReopen());
        transport->AcknowledgeClosure(b, TransportNonce());
        CHECK_FALSE(transport->RequestReopen());
        endpoint.FlushOutbound(now);
        REQUIRE(transport->RequestReopen());
        CHECK(transport->Publish(a, TransportPackets(1)) == PublicationResult::Rejected);
        zmq::context_t context(1);
        endpoint.ReopenIfRequested(context);
        REQUIRE(endpoint.Opened());
        REQUIRE(transport->ActivatePeer(a, TransportNonce(2)));
        CHECK(transport->Publish(a, TransportPackets(3, 29, 2)) == PublicationResult::Queued);
        endpoint.Close();
    }
}

TEST_CASE("IPC real socket resumes after observed WouldBlock", "[common][ipc-transport]")
{
    std::uint64_t  now = 1000;
    const Ipp      peer(1);
    auto           transport = MakeTransport(true, now, { peer });
    zmq::context_t context(1);
    RouterEndpoint endpoint("inproc://ipc-real-blocked-peer", transport);
    endpoint.SetSocketLimits({ 1, 1, kEnvelopeMaxBytes });
    bool observedBlock = false;
    endpoint.SetSendObserver([&](SendResult result)
                             {
                                 observedBlock |= result == SendResult::WouldBlock;
                             });
    REQUIRE(endpoint.Open(context));
    zmq::socket_t raw(context, zmq::socket_type::dealer);
    raw.set(zmq::sockopt::linger, 0);
    raw.set(zmq::sockopt::sndhwm, 1);
    raw.set(zmq::sockopt::rcvhwm, 1);
    const auto identity = peer.RawIpp();
    raw.set(zmq::sockopt::routing_id, zmq::const_buffer(&identity, sizeof(identity)));
    raw.connect("inproc://ipc-real-blocked-peer");
    const auto ready = TransportBytes(TransportPackets(0));
    REQUIRE(raw.send(zmq::buffer(ready), zmq::send_flags::dontwait));
    Ipp         source;
    IpcEnvelope incoming;
    REQUIRE(TransportUntil([&]
                           {
                               endpoint.OnReadable();
                               return transport->TryReceive(source, incoming);
                           }));
    REQUIRE(source == peer);

    std::vector<std::vector<std::uint8_t>> expected;
    for (std::uint8_t i = 1; i <= 32; ++i)
    {
        const auto envelope = TransportPackets(i, 131072);
        expected.push_back(TransportBytes(envelope));
        REQUIRE(transport->Publish(peer, envelope) == PublicationResult::Queued);
    }
    REQUIRE(TransportUntil([&]
                           {
                               endpoint.FlushOutbound(now);
                               return observedBlock;
                           }));
    REQUIRE(transport->Usage(peer).messages > 0);
    std::size_t received = 0;
    REQUIRE(TransportUntil([&]
                           {
                               endpoint.FlushOutbound(now);
                               zmq::message_t message;
                               if (raw.recv(message, zmq::recv_flags::dontwait))
                               {
                                   REQUIRE_FALSE(message.more());
                                   const std::vector<std::uint8_t> bytes(message.data<std::uint8_t>(), message.data<std::uint8_t>() + message.size());
                                   REQUIRE(received < expected.size());
                                   CHECK(bytes == expected[received++]);
                               }
                               return received == expected.size();
                           }));
    endpoint.FlushOutbound(now);
    CHECK(transport->Usage(peer).messages == 0);
    zmq::message_t extra;
    CHECK_FALSE(raw.recv(extra, zmq::recv_flags::dontwait));
    endpoint.Close();
}

TEST_CASE("IPC service stop completes with a blocked peer", "[common][ipc-transport]")
{
    const Ipp      peer(1);
    zmq::context_t context(1);
    zmq::socket_t  raw(context, zmq::socket_type::router);
    raw.set(zmq::sockopt::linger, 0);
    raw.set(zmq::sockopt::rcvhwm, 1);
    raw.set(zmq::sockopt::rcvbuf, 1024);
    raw.bind("tcp://127.0.0.1:*");
    const auto        address       = raw.get(zmq::sockopt::last_endpoint);
    std::atomic<bool> observedBlock = false;
    ZmqService        service(IpcPolicy{}, "ipc-blocked-stop", {}, {}, [&](SendResult result)
                              {
                           if (result == SendResult::WouldBlock)
                           {
                               observedBlock.store(true, std::memory_order_release);
                           }
                              });
    auto              channel = service.RegisterDealer(address, 2, peer);
    REQUIRE(channel.ActivatePeer(peer, TransportNonce()));
    REQUIRE(service.WaitForOpenEndpoints(std::chrono::seconds(3)));
    REQUIRE(channel.Publish(peer, TransportPackets(0)) == PublicationResult::Queued);
    zmq::message_t identity, body;
    REQUIRE(TransportUntil([&]
                           {
                               return raw.recv(identity, zmq::recv_flags::dontwait).has_value();
                           }));
    REQUIRE(identity.more());
    REQUIRE(raw.recv(body, zmq::recv_flags::dontwait));
    REQUIRE_FALSE(body.more());
    observedBlock.store(false, std::memory_order_release);
    for (std::uint8_t i = 1; i <= 48; ++i)
    {
        REQUIRE(channel.Publish(peer, TransportPackets(i, 262144)) == PublicationResult::Queued);
    }
    REQUIRE(TransportUntil([&]
                           {
                               return observedBlock.load(std::memory_order_acquire);
                           }));
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    service.Stop();
    CHECK(std::chrono::steady_clock::now() < deadline);
    IpcFault fault;
    REQUIRE(channel.TryReceiveFault(fault));
    CHECK(fault.peer == peer);
    CHECK(fault.reason == IpcFaultReason::Stopped);
    CHECK(channel.Publish(peer, TransportPackets(49)) == PublicationResult::Rejected);
}

bahamut::crypto::IpcNonceGenerator BootstrapNonces(std::uint8_t first)
{
    return bahamut::crypto::IpcNonceGenerator([first](std::span<std::uint8_t> bytes) mutable
                                              {
                                                  std::fill(bytes.begin(), bytes.end(), 0);
                                                  bytes.front() = first++;
                                                  return true;
                                              });
}

struct BootstrapFixture
{
    std::uint64_t            now = 1000;
    const Ipp                peer{ 1 };
    const std::array<Ipp, 1> configured{ peer };
    IpcTransport             world{ {}, true, {}, [this]
                                    {
                            return now;
                        } };
    IpcTransport map{ {}, false, {}, [this]
                      {
                          return now;
                      } };
    IpcPeer worldOwner{ IpcPeer::Role::World, Channel(world), configured, BootstrapNonces(3) };
    IpcPeer mapOwner{ IpcPeer::Role::Map, Channel(map), configured, BootstrapNonces(2) };

    explicit BootstrapFixture(IpcPolicy policy = {})
    : world{ policy, true, {}, [this]
             {
                 return now;
             } }
    , map{ policy, false, {}, [this]
           {
               return now;
           } }
    {
        REQUIRE(world.ConfigurePeer(peer));
        REQUIRE(map.ConfigurePeer(peer));
    }

    void Send(IpcTransport& from, IpcTransport& to)
    {
        REQUIRE(from.FlushOutbound(now, [&](const Ipp& ipp, std::span<const std::uint8_t> bytes)
                                   {
                                       REQUIRE(to.Receive(ipp, bytes));
                                       return SendResult::Accepted;
                                   }) == SendResult::Accepted);
    }

    void Pump(IpcTransport& transport, IpcPeer& owner)
    {
        Ipp         source;
        IpcEnvelope envelope;
        while (transport.TryReceive(source, envelope))
        {
            REQUIRE(owner.ProcessBootstrap(source, envelope, now));
        }
    }

    void Establish()
    {
        REQUIRE(mapOwner.Start(peer, now));
        Send(map, world);
        Pump(world, worldOwner);
        Send(world, map);
        Pump(map, mapOwner);
        Send(map, world);
        Pump(world, worldOwner);
        REQUIRE_FALSE(worldOwner.Current(peer));
        Send(world, map);
        worldOwner.Tick(now);
        Pump(map, mapOwner);
        REQUIRE(worldOwner.IsCurrent(peer, TransportNonce(3)));
        REQUIRE(mapOwner.IsCurrent(peer, TransportNonce(3)));
    }
};

TEST_CASE("IPC idle socket faults reopen before a later Map bootstrap", "[common][ipc-transport]")
{
    BootstrapFixture f;
    IpcFaultReason   reason = IpcFaultReason::Framing;
    SECTION("framing without an active owner")
    {
        reason = IpcFaultReason::Framing;
    }
    SECTION("socket failure without an active owner")
    {
        reason = IpcFaultReason::SocketFailure;
    }
    f.world.Stop(reason);
    REQUIRE(f.world.Stopped());
    REQUIRE(f.world.ReopenRequested());
    IpcFault fault;
    CHECK_FALSE(f.world.TryReceiveFault(fault));
    REQUIRE(f.world.BeginReopen());
    CHECK_FALSE(f.world.Stopped());
    CHECK_FALSE(f.world.ReopenRequested());
    f.Establish();
}

TEST_CASE("IPC idle Router recovers after an invalid routing identity", "[common][ipc-transport]")
{
    std::uint64_t now = 1000;
    const Ipp     peer(1);
    auto          transport = std::make_shared<IpcTransport>(IpcPolicy{}, true, nullptr, [&now]
                                                             {
                                                        return now;
                                                             });
    REQUIRE(transport->ConfigurePeer(peer));
    zmq::context_t context(1);
    RouterEndpoint endpoint("inproc://ipc-idle-router-recovery", transport);
    REQUIRE(endpoint.Open(context));
    zmq::socket_t malformed(context, zmq::socket_type::dealer);
    malformed.set(zmq::sockopt::linger, 0);
    malformed.set(zmq::sockopt::routing_id, "bad");
    malformed.connect("inproc://ipc-idle-router-recovery");
    const auto bytes = TransportBytes({ { MessageScope::Bootstrap }, PeerHello{ TransportNonce(2) } });
    REQUIRE(malformed.send(zmq::buffer(bytes), zmq::send_flags::none));
    REQUIRE(TransportUntil([&]
                           {
                               endpoint.OnReadable();
                               return !endpoint.Opened();
                           }));
    REQUIRE(transport->ReopenRequested());
    malformed.close();
    // A closed socket frees its address on the ZeroMQ reaper thread, so a rebind can miss. A miss
    // requests another reopen, and the service loop retries on its next pass.
    REQUIRE(TransportUntil([&]
                           {
                               endpoint.ReopenIfRequested(context);
                               return endpoint.Opened();
                           }));
    REQUIRE_FALSE(transport->Stopped());

    IpcTransport map({}, false);
    REQUIRE(map.ConfigurePeer(peer));
    const std::array<Ipp, 1> configured{ peer };
    IpcPeer                  worldOwner(IpcPeer::Role::World, Channel(*transport), configured, BootstrapNonces(3));
    IpcPeer                  mapOwner(IpcPeer::Role::Map, Channel(map), configured, BootstrapNonces(2));
    zmq::socket_t            laterMap(context, zmq::socket_type::dealer);
    laterMap.set(zmq::sockopt::linger, 0);
    const auto identity = peer.RawIpp();
    laterMap.set(zmq::sockopt::routing_id, zmq::const_buffer(&identity, sizeof(identity)));
    laterMap.connect("inproc://ipc-idle-router-recovery");
    REQUIRE(mapOwner.Start(peer, now));
    REQUIRE(TransportUntil([&]
                           {
                               map.FlushOutbound(now, [&](const Ipp&, std::span<const std::uint8_t> frame)
                                                 {
                                                     return laterMap.send(zmq::const_buffer(frame.data(), frame.size()), zmq::send_flags::dontwait)
                                                                ? SendResult::Accepted
                                                                : SendResult::WouldBlock;
                                                 });
                               endpoint.OnReadable();
                               Ipp         source;
                               IpcEnvelope envelope;
                               while (transport->TryReceive(source, envelope))
                               {
                                   REQUIRE(worldOwner.ProcessBootstrap(source, envelope, now));
                               }
                               endpoint.FlushOutbound(now);
                               worldOwner.Tick(now);
                               zmq::message_t frame;
                               while (laterMap.recv(frame, zmq::recv_flags::dontwait))
                               {
                                   REQUIRE(map.Receive(peer, { frame.data<std::uint8_t>(), frame.size() }));
                               }
                               while (map.TryReceive(source, envelope))
                               {
                                   REQUIRE(mapOwner.ProcessBootstrap(source, envelope, now));
                               }
                               return worldOwner.Current(peer).has_value() && mapOwner.Current(peer).has_value();
                           }));
    CHECK(worldOwner.IsCurrent(peer, TransportNonce(3)));
    CHECK(mapOwner.IsCurrent(peer, TransportNonce(3)));
}

TEST_CASE("IPC bootstrap requires current proof and owner acknowledgement", "[common][ipc-transport]")
{
    BootstrapFixture f;
    const auto       m       = TransportNonce(2);
    const auto       p       = TransportNonce(3);
    const auto       control = [](AnyMessage message)
    {
        return IpcEnvelope{ { MessageScope::Bootstrap }, std::move(message) };
    };
    CHECK_FALSE(f.worldOwner.ProcessBootstrap(Ipp(9), control(PeerHello{ m }), f.now));
    CHECK_FALSE(f.worldOwner.ProcessBootstrap(f.peer, control(PeerReady{ m, p }), f.now));
    CHECK_FALSE(f.mapOwner.ProcessBootstrap(f.peer, control(PeerEstablished{ m, p }), f.now));
    f.Establish();
    CHECK(f.worldOwner.ProcessBootstrap(f.peer, control(PeerReady{ m, p }), f.now));
    CHECK(f.mapOwner.ProcessBootstrap(f.peer, control(PeerEstablished{ m, p }), f.now));
    CHECK_FALSE(f.worldOwner.ProcessBootstrap(f.peer, control(PeerHello{ m }), f.now));

    // A different Hello cannot replace the pending candidate or the live P.
    const auto nextM = TransportNonce(7);
    const auto nextP = TransportNonce(4);
    REQUIRE(f.worldOwner.ProcessBootstrap(f.peer, control(PeerHello{ nextM }), f.now));
    REQUIRE(f.worldOwner.ProcessBootstrap(f.peer, control(PeerHello{ nextM }), f.now));
    CHECK_FALSE(f.worldOwner.ProcessBootstrap(f.peer, control(PeerHello{ TransportNonce(8) }), f.now));
    CHECK_FALSE(f.worldOwner.ProcessBootstrap(f.peer, control(PeerReady{ nextM, p }), f.now));
    CHECK(f.worldOwner.IsCurrent(f.peer, p));
    REQUIRE(f.worldOwner.ProcessBootstrap(f.peer, control(PeerReady{ nextM, nextP }), f.now));
    CHECK_FALSE(f.worldOwner.Current(f.peer));
    const IpcEnvelope provisional{ { MessageScope::Peer, 0, 0, 0, nextP }, Heartbeat{} };
    CHECK(f.world.Publish(f.peer, provisional) == PublicationResult::Rejected);
    REQUIRE(f.worldOwner.Closure(f.peer));
    CHECK_FALSE(f.worldOwner.AcknowledgeClosure(f.peer, nextP));
    std::size_t sends  = 0;
    const auto  accept = [&](const Ipp&, std::span<const std::uint8_t> bytes)
    {
        const auto decoded = DecodeEnvelope(bytes);
        REQUIRE(decoded);
        CHECK(std::holds_alternative<PeerEstablished>(decoded->message));
        ++sends;
        return SendResult::Accepted;
    };
    static_cast<void>(f.world.FlushOutbound(f.now, accept));
    CHECK(sends == 0);
    REQUIRE(f.worldOwner.AcknowledgeClosure(f.peer, p));
    f.worldOwner.Tick(f.now);
    CHECK_FALSE(f.worldOwner.Current(f.peer));
    static_cast<void>(f.world.FlushOutbound(f.now, accept));
    CHECK(sends == 1);
    CHECK_FALSE(f.worldOwner.Current(f.peer));
    CHECK(f.world.Publish(f.peer, provisional) == PublicationResult::Rejected);
    f.worldOwner.Tick(f.now);
    CHECK(f.worldOwner.IsCurrent(f.peer, nextP));
    f.worldOwner.Close(f.peer, p, IpcFaultReason::Stall);
    f.world.DiscardBootstrap(f.peer, m, p);
    CHECK_FALSE(f.worldOwner.AcknowledgeClosure(f.peer, p));
    CHECK(f.worldOwner.IsCurrent(f.peer, nextP));
    CHECK(f.world.Publish(f.peer, provisional) == PublicationResult::Queued);
    f.world.Stop(IpcFaultReason::SocketFailure);
    f.worldOwner.Tick(f.now);
    REQUIRE(f.worldOwner.Closure(f.peer));
    REQUIRE(f.worldOwner.AcknowledgeClosure(f.peer, nextP));
    f.worldOwner.Tick(f.now);
    CHECK(f.world.BeginReopen());
}

TEST_CASE("IPC bootstrap retries coalesce without extending expiry", "[common][ipc-transport]")
{
    BootstrapFixture f;
    const auto       control = [](AnyMessage message)
    {
        return IpcEnvelope{ { MessageScope::Bootstrap }, std::move(message) };
    };
    REQUIRE(f.mapOwner.Start(f.peer, f.now));
    std::size_t attempts = 0;
    auto        blocked  = [&](const Ipp&, std::span<const std::uint8_t> bytes)
    {
        const auto decoded = DecodeEnvelope(bytes);
        REQUIRE(decoded);
        CHECK(std::holds_alternative<PeerHello>(decoded->message));
        ++attempts;
        return SendResult::WouldBlock;
    };
    for (const auto time : { 1000U, 3000U, 5000U, 7000U, 9000U })
    {
        f.now = time;
        f.mapOwner.Tick(f.now);
    }
    static_cast<void>(f.map.FlushOutbound(f.now, blocked));
    CHECK(attempts == 1);
    CHECK_FALSE(f.mapOwner.ProcessBootstrap(f.peer, control(PeerChallenge{ TransportNonce(8), TransportNonce(3) }), f.now));
    REQUIRE(f.mapOwner.ProcessBootstrap(f.peer, control(PeerChallenge{ TransportNonce(2), TransportNonce(3) }), f.now));
    CHECK_FALSE(f.mapOwner.ProcessBootstrap(f.peer, control(PeerChallenge{ TransportNonce(2), TransportNonce(9) }), f.now));
    std::size_t ready = 0;
    static_cast<void>(f.map.FlushOutbound(f.now, [&](const Ipp&, std::span<const std::uint8_t> bytes)
                                          {
                                              REQUIRE(std::holds_alternative<PeerReady>(DecodeEnvelope(bytes)->message));
                                              ++ready;
                                              return SendResult::WouldBlock;
                                          }));
    CHECK(ready == 1);
    f.now = 11000;
    CHECK_FALSE(f.mapOwner.ProcessBootstrap(f.peer, control(PeerEstablished{ TransportNonce(2), TransportNonce(3) }), f.now));
    static_cast<void>(f.map.FlushOutbound(f.now, blocked));
    CHECK(attempts == 1);
    REQUIRE(f.map.BeginReopen());
    REQUIRE(f.mapOwner.Start(f.peer, f.now));
    static_cast<void>(f.map.FlushOutbound(f.now, [&](const Ipp&, std::span<const std::uint8_t> bytes)
                                          {
                                              REQUIRE(std::get<PeerHello>(DecodeEnvelope(bytes)->message).mapNonce != TransportNonce(2));
                                              return SendResult::Accepted;
                                          }));

    // A provisional World cannot install an acceptance delivered at exact expiry.
    BootstrapFixture world;
    REQUIRE(world.worldOwner.ProcessBootstrap(world.peer, control(PeerHello{ TransportNonce(2) }), world.now));
    REQUIRE(world.worldOwner.ProcessBootstrap(world.peer, control(PeerReady{ TransportNonce(2), TransportNonce(3) }), world.now));
    static_cast<void>(world.world.FlushOutbound(world.now, [](const Ipp&, std::span<const std::uint8_t>)
                                                {
                                                    return SendResult::Accepted;
                                                }));
    world.now = 11000;
    world.worldOwner.Tick(world.now);
    CHECK_FALSE(world.worldOwner.Current(world.peer));

    BootstrapFixture provisional;
    REQUIRE(provisional.worldOwner.ProcessBootstrap(provisional.peer, control(PeerHello{ TransportNonce(2) }), provisional.now));
    for (const auto time : { 3000U, 5000U, 7000U })
    {
        provisional.now = time;
        provisional.worldOwner.Tick(provisional.now);
    }
    std::size_t challenges = 0;
    static_cast<void>(provisional.world.FlushOutbound(provisional.now, [&](const Ipp&, std::span<const std::uint8_t> bytes)
                                                      {
                                                          REQUIRE(std::holds_alternative<PeerChallenge>(DecodeEnvelope(bytes)->message));
                                                          ++challenges;
                                                          return SendResult::WouldBlock;
                                                      }));
    CHECK(challenges == 1);
    REQUIRE(provisional.worldOwner.ProcessBootstrap(provisional.peer, control(PeerReady{ TransportNonce(2), TransportNonce(3) }), provisional.now));
    REQUIRE(provisional.worldOwner.ProcessBootstrap(provisional.peer, control(PeerReady{ TransportNonce(2), TransportNonce(3) }), provisional.now));
    provisional.now = 9000;
    provisional.worldOwner.Tick(provisional.now);
    std::size_t confirmations = 0;
    static_cast<void>(provisional.world.FlushOutbound(provisional.now, [&](const Ipp&, std::span<const std::uint8_t> bytes)
                                                      {
                                                          REQUIRE(std::holds_alternative<PeerEstablished>(DecodeEnvelope(bytes)->message));
                                                          ++confirmations;
                                                          return SendResult::WouldBlock;
                                                      }));
    CHECK(confirmations == 1);
    CHECK_FALSE(provisional.worldOwner.Current(provisional.peer));
    provisional.now = 11000;
    provisional.worldOwner.Tick(provisional.now);
    static_cast<void>(provisional.world.FlushOutbound(provisional.now, [&](const Ipp&, std::span<const std::uint8_t>)
                                                      {
                                                          ++confirmations;
                                                          return SendResult::Accepted;
                                                      }));
    CHECK(confirmations == 1);
    CHECK_FALSE(provisional.worldOwner.Current(provisional.peer));

    BootstrapFixture retiring;
    retiring.Establish();
    REQUIRE(retiring.worldOwner.ProcessBootstrap(retiring.peer, control(PeerHello{ TransportNonce(7) }), retiring.now));
    REQUIRE(retiring.worldOwner.ProcessBootstrap(retiring.peer, control(PeerReady{ TransportNonce(7), TransportNonce(4) }), retiring.now));
    retiring.now = 11000;
    retiring.worldOwner.Tick(retiring.now);
    REQUIRE(retiring.worldOwner.AcknowledgeClosure(retiring.peer, TransportNonce(3)));
    std::size_t expiredSends = 0;
    static_cast<void>(retiring.world.FlushOutbound(retiring.now, [&](const Ipp&, std::span<const std::uint8_t>)
                                                   {
                                                       ++expiredSends;
                                                       return SendResult::Accepted;
                                                   }));
    retiring.worldOwner.Tick(retiring.now);
    CHECK(expiredSends == 0);
    CHECK_FALSE(retiring.worldOwner.Current(retiring.peer));
    CHECK_FALSE(retiring.worldOwner.ProcessBootstrap(retiring.peer, control(PeerReady{ TransportNonce(7), TransportNonce(4) }), retiring.now));

    BootstrapFixture lost;
    REQUIRE(lost.mapOwner.Start(lost.peer, lost.now));
    lost.map.Stop(IpcFaultReason::SocketFailure);
    IpcFault noOwner;
    CHECK_FALSE(lost.map.TryReceiveFault(noOwner));
    lost.now = 11000;
    lost.mapOwner.Tick(lost.now);
    REQUIRE(lost.map.BeginReopen());
    REQUIRE(lost.mapOwner.Start(lost.peer, lost.now));
    PeerNonce freshMapNonce{};
    static_cast<void>(lost.map.FlushOutbound(lost.now, [&](const Ipp&, std::span<const std::uint8_t> bytes)
                                             {
                                                 freshMapNonce = std::get<PeerHello>(DecodeEnvelope(bytes)->message).mapNonce;
                                                 return SendResult::Accepted;
                                             }));
    REQUIRE(IsNonzeroNonce(freshMapNonce));
    CHECK(freshMapNonce != TransportNonce(2));
    REQUIRE(lost.mapOwner.ProcessBootstrap(lost.peer, control(PeerChallenge{ freshMapNonce, TransportNonce(9) }), lost.now));
    REQUIRE(lost.mapOwner.ProcessBootstrap(lost.peer, control(PeerEstablished{ freshMapNonce, TransportNonce(9) }), lost.now));
    CHECK(lost.mapOwner.IsCurrent(lost.peer, TransportNonce(9)));
}

TEST_CASE("IPC bootstrap slot is isolated from normal pressure", "[common][ipc-transport]")
{
    BootstrapFixture f(IpcPolicy{ 81, 178, 267, 1, 1, 10000 });
    f.Establish();
    const IpcEnvelope data{ { MessageScope::Peer, 0, 0, 0, TransportNonce(3) }, Heartbeat{} };
    REQUIRE(f.world.Publish(f.peer, data) == PublicationResult::Queued);
    REQUIRE(f.world.Receive(f.peer, TransportBytes(data)));
    REQUIRE(f.world.Usage(f.peer).messages == 1);
    REQUIRE(f.world.Usage(f.peer, true).messages == 1);
    const auto usage   = f.world.Usage(f.peer);
    const auto control = [](AnyMessage message)
    {
        return IpcEnvelope{ { MessageScope::Bootstrap }, std::move(message) };
    };
    REQUIRE(f.world.Receive(f.peer, TransportBytes(control(PeerHello{ TransportNonce(7) }))));
    Ipp         source;
    IpcEnvelope received;
    REQUIRE(f.world.TryReceive(source, received));
    REQUIRE(received.scope.kind == MessageScope::Bootstrap);
    REQUIRE(f.worldOwner.ProcessBootstrap(source, received, f.now));
    CHECK(f.world.Usage(f.peer).bytes == usage.bytes);
    CHECK(f.world.Usage(f.peer, true).messages == 1);
    CHECK(f.world.Usage(f.peer).messages == usage.messages);
    std::size_t controls = 0;
    static_cast<void>(f.world.FlushOutbound(f.now, [&](const Ipp&, std::span<const std::uint8_t> bytes)
                                            {
                                                REQUIRE(bytes.size() <= 81);
                                                if (DecodeEnvelope(bytes)->scope.kind == MessageScope::Bootstrap)
                                                {
                                                    ++controls;
                                                }
                                                return SendResult::WouldBlock;
                                            }));
    CHECK(controls == 1);
    f.now = 10999;
    f.worldOwner.Tick(f.now);
    CHECK(f.worldOwner.IsCurrent(f.peer, TransportNonce(3)));
    f.now = 11000;
    f.worldOwner.Tick(f.now);
    CHECK(f.world.Usage(f.peer).bytes == usage.bytes);
    CHECK(f.worldOwner.IsCurrent(f.peer, TransportNonce(3)));
    // Candidate expiry leaves the active data's original stall deadline intact.
    std::size_t sends = 0;
    static_cast<void>(f.world.FlushOutbound(f.now, [&](const Ipp&, std::span<const std::uint8_t>)
                                            {
                                                ++sends;
                                                return SendResult::Accepted;
                                            }));
    CHECK(sends == 0);
    f.worldOwner.Tick(f.now);
    REQUIRE(f.worldOwner.Closure(f.peer));
    CHECK(f.worldOwner.Closure(f.peer)->reason == IpcFaultReason::Stall);
}

} // namespace

TEST_CASE("IPC socket acquisition waits for the bootstrap owner", "[common][ipc][ipc-transport]")
{
    std::uint64_t now = 1000;
    const Ipp     peer(1), identityPeer(2);
    auto          transport = std::make_shared<IpcTransport>(IpcPolicy{}, false, nullptr, [&]
                                                             {
                                                        return now;
                                                             });
    REQUIRE(transport->ConfigurePeer(peer));
    Channel channel(*transport);
    IpcPeer owner(IpcPeer::Role::Map, channel, std::vector{ peer }, BootstrapNonces(2));
    REQUIRE(owner.Start(peer, now));
    REQUIRE(owner.ProcessBootstrap(peer, { { MessageScope::Bootstrap }, PeerChallenge{ TransportNonce(2), TransportNonce(3) } }, now));
    zmq::context_t context(1);
    zmq::socket_t  raw(context, zmq::socket_type::router);
    raw.set(zmq::sockopt::linger, 0);
    raw.bind("inproc://ipc-bootstrap-owner-checkpoint");
    DealerEndpoint endpoint("inproc://ipc-bootstrap-owner-checkpoint", identityPeer.RawIpp(), peer, transport);
    REQUIRE(endpoint.Open(context));
    zmq::message_t identity, ready;
    REQUIRE(TransportUntil([&]
                           {
                               endpoint.FlushOutbound(now);
                               return raw.recv(identity, zmq::recv_flags::dontwait).has_value();
                           }));
    REQUIRE(identity.more());
    REQUIRE(raw.recv(ready, zmq::recv_flags::dontwait));
    const auto        established = TransportBytes({ { MessageScope::Bootstrap }, PeerEstablished{ TransportNonce(2), TransportNonce(3) } });
    const IpcEnvelope heartbeat{ { MessageScope::Peer, 0, 0, 0, TransportNonce(3) }, Heartbeat{} };
    const auto        normal = TransportBytes(heartbeat);
    for (const auto& bytes : { established, normal })
    {
        REQUIRE(raw.send(zmq::buffer(identity.data(), identity.size()), zmq::send_flags::sndmore));
        REQUIRE(raw.send(zmq::buffer(bytes), zmq::send_flags::none));
    }
    zmq_pollitem_t item{ endpoint.SocketHandle(), 0, ZMQ_POLLIN, 0 };
    REQUIRE(zmq_poll(&item, 1, 3000) == 1);
    endpoint.OnReadable();
    REQUIRE(transport->ReceptionPaused());
    CHECK(transport->Usage(peer, true).messages == 0);
    Ipp         source;
    IpcEnvelope received;
    REQUIRE(channel.TryReceive(source, received));
    CHECK(transport->ReceptionPaused());
    endpoint.OnReadable();
    CHECK(transport->Usage(peer, true).messages == 0);
    REQUIRE(owner.ProcessBootstrap(source, received, now));
    CHECK_FALSE(transport->ReceptionPaused());
    REQUIRE(zmq_poll(&item, 1, 3000) == 1);
    endpoint.OnReadable();
    REQUIRE(channel.TryReceive(source, received));
    CHECK(received.scope == heartbeat.scope);
    CHECK(std::holds_alternative<Heartbeat>(received.message));
    endpoint.Close();
}
