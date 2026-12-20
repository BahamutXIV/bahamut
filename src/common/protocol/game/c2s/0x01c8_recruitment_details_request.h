#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

struct RecruitmentDetailsRequestPacket
{
    std::uint64_t recruitmentId = 0;
};

struct RecruitmentDetailsRequestPacketParseResult
{
    std::optional<RecruitmentDetailsRequestPacket> packet;
    PacketParseError                               error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] RecruitmentDetailsRequestPacketParseResult ParseRecruitmentDetailsRequestPacket(
    const SubPacket& subPacket);

} // namespace bahamut::protocol::map
