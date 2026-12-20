#include "protocol/game/s2c/0x01c7_recruitment_search_results.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::PadPayload;
using support::WriteAsciiLimited;
using support::WriteZeroBytes;

std::optional<SubPacket> BuildRecruitmentSearchResultsPacket(
    std::uint32_t                         sourceActorId,
    std::span<const RecruitmentSearchRow> rows,
    std::uint32_t                         totalCount)
{
    if (rows.size() > kRecruitmentSearchCapacity || totalCount < rows.size())
    {
        return std::nullopt;
    }
    ByteWriter payload(kRecruitmentSearchPayloadSize);
    for (const auto& row : rows)
    {
        const auto start = payload.Size();
        if (!payload.WriteUInt32(row.key[0]) || !payload.WriteUInt32(row.key[1]) ||
            !payload.WriteUInt32(row.key[2]) || !payload.WriteUInt32(0) ||
            !payload.WriteUInt32(row.key[3]) || !payload.WriteUInt32(row.key[4]) ||
            !payload.WriteUInt32(row.purposeId) || !payload.WriteUInt32(row.locationId) ||
            !payload.WriteUInt32(row.discipleId) || !payload.WriteUInt32(row.classjobId) ||
            !payload.WriteUInt8(row.demand) || !payload.WriteUInt8(row.current) ||
            !WriteAsciiLimited(payload, row.recruiterName.substr(0, 31), 32) ||
            !WriteZeroBytes(payload, kRecruitmentSearchRowSize - (payload.Size() - start)))
        {
            return std::nullopt;
        }
    }
    if (!WriteZeroBytes(payload, 0x960 - payload.Size()) ||
        !payload.WriteUInt32(static_cast<std::uint32_t>(rows.size())) ||
        !payload.WriteUInt32(totalCount))
    {
        return std::nullopt;
    }
    return MakeMapServerPacket(MapServerOpcode::RecruitmentSearchResults, sourceActorId, PadPayload(payload), 0);
}

} // namespace bahamut::protocol::map
