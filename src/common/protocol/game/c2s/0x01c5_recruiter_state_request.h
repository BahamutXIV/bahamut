#pragma once

#include "protocol/game/c2s/0x01c4_end_recruiting_request.h"
#include "protocol/sub_packet.h"

namespace bahamut::protocol::map
{

[[nodiscard]] EmptyRecruitmentRequestPacketParseResult ParseRecruiterStateRequestPacket(
    const SubPacket& subPacket);

} // namespace bahamut::protocol::map
