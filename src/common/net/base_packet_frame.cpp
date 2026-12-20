#include "net/base_packet_frame.h"

#include "protocol/base_packet.h"

namespace bahamut::net
{

TcpFrameDecodeResult MeasureBasePacketTcpFrame(std::span<const std::uint8_t> bytes)
{
    const protocol::BasePacketFrameMeasureResult measured = protocol::MeasureBasePacketFrame(bytes);
    switch (measured.kind)
    {
        case protocol::BasePacketFrameMeasure::Frame:
            return { TcpFrameDecision::Frame, measured.frameSize };
        case protocol::BasePacketFrameMeasure::Invalid:
            return { TcpFrameDecision::Invalid, 0 };
        case protocol::BasePacketFrameMeasure::NeedMoreBytes:
        default:
            return { TcpFrameDecision::NeedMoreBytes, 0 };
    }
}

} // namespace bahamut::net
