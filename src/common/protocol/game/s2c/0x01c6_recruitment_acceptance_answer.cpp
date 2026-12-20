#include "protocol/game/s2c/0x01c6_recruitment_acceptance_answer.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::PadPayload;

std::optional<SubPacket> BuildRecruitmentAcceptanceAnswerPacket(std::uint32_t sourceActorId, bool accepted)
{
    // The first byte carries the answer; the remaining bytes pad the payload.
    // xivl-client-structs:docs/search-recruitment-wire-contract.md#recruitment-list-and-answer
    ByteWriter payload(8);
    if (!payload.WriteUInt8(accepted ? 1 : 0))
    {
        return std::nullopt;
    }
    return MakeMapServerPacket(MapServerOpcode::RecruitmentAcceptanceAnswer, sourceActorId, PadPayload(payload), 0);
}

} // namespace bahamut::protocol::map
