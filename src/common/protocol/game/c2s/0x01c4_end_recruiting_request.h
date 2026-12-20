#pragma once

#include "protocol/sub_packet.h"

#include <optional>

namespace bahamut::protocol::map
{

struct EmptyRecruitmentRequestPacket
{
};

struct EmptyRecruitmentRequestPacketParseResult
{
    std::optional<EmptyRecruitmentRequestPacket> packet;
    PacketParseError                             error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] EmptyRecruitmentRequestPacketParseResult ParseEndRecruitingRequestPacket(
    const SubPacket& subPacket);

} // namespace bahamut::protocol::map
