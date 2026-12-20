#include "protocol/game/s2c/0x01d2_issue_list_response.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::PadPayload;
using support::WriteFixedWidthTextRows;

std::optional<SubPacket> BuildIssueListResponsePacket(
    std::uint32_t                     sourceActorId,
    std::span<const std::string_view> issueStrings,
    std::uint32_t                     timestamp)
{
    ByteWriter payload(kIssueListResponsePayloadSize);
    if (!WriteFixedWidthTextRows(payload, issueStrings, kIssueListResponseMaxIssues, kIssueListResponseIssueSize))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(MapServerOpcode::IssueListResponse,
                               sourceActorId,
                               PadPayload(payload),
                               timestamp);
}

} // namespace bahamut::protocol::map
