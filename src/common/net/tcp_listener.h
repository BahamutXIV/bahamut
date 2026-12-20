#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace bahamut::net
{

enum class TcpListenerEventKind
{
    Listening,
    Accepted,
    FirstBytesReceived,
    ResponseSent,
    FollowUpBytesReceived,
    ClientDisconnected,
    Error,
    Stopped
};

struct TcpPeer
{
    std::string   address;
    std::uint16_t port = 0;
};

inline constexpr int kTcpListenerErrorConnectionReset   = 1;
inline constexpr int kTcpListenerErrorConnectionAborted = 2;
inline constexpr int kTcpListenerErrorEof               = 3;
inline constexpr int kTcpListenerErrorClosedHandle      = 4;

struct TcpListenerEvent
{
    TcpListenerEventKind      kind = TcpListenerEventKind::Error;
    TcpPeer                   peer;
    std::vector<std::uint8_t> bytes;
    std::string               message;
    // One of kTcpListenerError* for routine disconnects, otherwise zero.
    int errorCode = 0;
};

enum class TcpFrameDecision
{
    NeedMoreBytes,
    Frame,
    Invalid
};

struct TcpFrameDecodeResult
{
    TcpFrameDecision decision  = TcpFrameDecision::NeedMoreBytes;
    std::size_t      frameSize = 0;
};

using TcpListenerFrameDecoder = std::function<TcpFrameDecodeResult(std::span<const std::uint8_t>)>;

using TcpListenerEventHandler = std::function<void(const TcpListenerEvent&)>;
using TcpListenerFirstReadResponder =
    std::function<std::optional<std::vector<std::uint8_t>>(
        const TcpPeer&                peer,
        std::span<const std::uint8_t> firstBytes)>;
using TcpListenerFollowUpResponder =
    std::function<std::optional<std::vector<std::uint8_t>>(
        const TcpPeer&                peer,
        std::span<const std::uint8_t> followUpBytes)>;
using TcpListenerPostResponseResponder =
    std::function<std::optional<std::vector<std::uint8_t>>(const TcpPeer& peer)>;

struct TcpListenerConfig
{
    std::string   address               = "127.0.0.1";
    std::uint16_t port                  = 0;
    std::size_t   firstReadByteLimit    = 0;
    std::size_t   followUpReadByteLimit = 0;
    // Counts reads, or delivered frames when framed; zero is unlimited.
    std::size_t                      maxFollowUpReads = 1;
    TcpListenerEventHandler          onEvent;
    TcpListenerFirstReadResponder    firstReadResponder;
    TcpListenerFollowUpResponder     followUpResponder;
    TcpListenerPostResponseResponder postResponseResponder;

    // Null dispatches each read; otherwise partial frames remain buffered.
    TcpListenerFrameDecoder frameDecoder;
    // Zero disables the cap; overflow while awaiting a frame closes the peer.
    std::size_t frameBufferByteLimit = 0;
    // Excludes the in-flight write; zero disables the cap.
    std::size_t queuedResponseByteLimit = 0;
};

struct TcpListenerStartResult
{
    bool        success = false;
    std::string message;
    TcpPeer     localEndpoint;

    [[nodiscard]] bool Succeeded() const;
};

// All values are monotonic except queuedResponseBytes.
struct TcpListenerStats
{
    std::uint64_t queuedResponseBytes          = 0;
    std::uint64_t highWaterQueuedResponseBytes = 0;
    std::uint64_t queuedResponseCapCloses      = 0;
};

class TcpListener
{
public:
    explicit TcpListener(TcpListenerConfig config);
    ~TcpListener();

    TcpListener(const TcpListener&)            = delete;
    TcpListener& operator=(const TcpListener&) = delete;

    TcpListener(TcpListener&&) noexcept;
    TcpListener& operator=(TcpListener&&) noexcept;

    [[nodiscard]] TcpListenerStartResult Start();

    void Run();
    void RunFor(std::chrono::milliseconds duration);
    void Stop();

    // Schedules deferred-response checks for idle connections on the I/O thread.
    void KickDeferredResponses();

    // Schedules matching peers through the normal disconnect event path.
    void ClosePeer(const TcpPeer& peer);

    // Safe to call outside the listener I/O thread.
    [[nodiscard]] TcpListenerStats Stats() const;

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

[[nodiscard]] std::string FormatTcpPeer(const TcpPeer& peer);

} // namespace bahamut::net
