#pragma once

#include "net/tcp_listener.h"

#include <cstdint>
#include <span>

namespace bahamut::net
{

// Frame decider for TCP streams that carry base packets. The Lobby first
// packet and the base-packet follow-ups share the base packet header, so one
// decider covers both legs of the Lobby and World wires.
[[nodiscard]] TcpFrameDecodeResult MeasureBasePacketTcpFrame(std::span<const std::uint8_t> bytes);

} // namespace bahamut::net
