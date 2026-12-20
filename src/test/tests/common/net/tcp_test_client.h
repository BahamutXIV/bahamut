#pragma once

#include "net/tcp_listener.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace bahamut::net::testing
{

struct TcpWriteResult
{
    bool        success = false;
    std::string message;
    TcpPeer     remoteEndpoint;
    std::size_t bytesWritten = 0;

    [[nodiscard]] bool Succeeded() const;
};

struct TcpExchangeResult
{
    bool                      success = false;
    std::string               message;
    TcpPeer                   remoteEndpoint;
    std::size_t               bytesWritten = 0;
    std::vector<std::uint8_t> responseBytes;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] TcpWriteResult WriteTcpBytes(
    const TcpPeer&                endpoint,
    std::span<const std::uint8_t> bytes,
    std::chrono::milliseconds     timeout = std::chrono::milliseconds{ 2000 });

[[nodiscard]] TcpExchangeResult ExchangeTcpBytes(
    const TcpPeer&                endpoint,
    std::span<const std::uint8_t> bytes,
    std::chrono::milliseconds     timeout = std::chrono::milliseconds{ 2000 });

} // namespace bahamut::net::testing
