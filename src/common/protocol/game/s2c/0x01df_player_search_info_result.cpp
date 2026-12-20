#include "protocol/game/s2c/0x01df_player_search_info_result.h"

#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace bahamut::protocol::map
{

using support::MakeMapServerPacket;
using support::WriteAsciiLimitedAtClamped;
using support::WriteUInt16At;
using support::WriteUInt32At;

std::optional<SubPacket> BuildPlayerSearchInfoResultPacket(
    std::uint32_t                                sourceActorId,
    std::uint32_t                                searchSessionId,
    support::PlayerSearchCompletion              completion,
    std::span<const support::PlayerSearchResult> results,
    std::size_t                                  offset,
    std::uint32_t                                timestamp)
{
    std::vector<std::uint8_t> payload(kPlayerSearchInfoResultPayloadSize, 0);
    const std::size_t         count = offset < results.size()
                                          ? std::min(results.size() - offset, kPlayerSearchInfoResultCapacity)
                                          : 0;

    if (!WriteUInt32At(payload, 0, searchSessionId))
    {
        return std::nullopt;
    }
    payload[8]  = static_cast<std::uint8_t>(count);
    payload[10] = static_cast<std::uint8_t>(completion);

    for (std::size_t index = 0; index < count; ++index)
    {
        const support::PlayerSearchResult& result    = results[offset + index];
        const std::size_t                  rowOffset = kPlayerSearchInfoResultHeaderSize + index * kPlayerSearchInfoResultRowStride;
        payload[rowOffset + kPlayerSearchInfoResultPreferredClassOffset] =
            result.preferredClass;
        payload[rowOffset + kPlayerSearchInfoResultClientLanguageOffset] =
            result.clientLanguage;
        payload[rowOffset + kPlayerSearchInfoResultRegionMaskOffset] =
            result.regionMask;
        payload[rowOffset + 6] = result.grandCompany;
        payload[rowOffset + kPlayerSearchInfoResultCurrentClassOffset] =
            result.currentClass;

        std::copy(result.classLevels.begin(), result.classLevels.end(), payload.begin() + rowOffset + 0x2C);
        std::copy(result.jobClasses.begin(), result.jobClasses.end(), payload.begin() + rowOffset + 0x54);
        if (!WriteUInt16At(payload, rowOffset + kPlayerSearchInfoResultStatusOffset, result.status) ||
            !WriteUInt16At(
                payload,
                rowOffset + kPlayerSearchInfoResultCurrentZoneOffset,
                result.currentZone) ||
            !WriteAsciiLimitedAtClamped(
                payload,
                rowOffset + kPlayerSearchInfoResultNameOffset,
                kPlayerSearchInfoResultNameSize - 1,
                result.name))
        {
            return std::nullopt;
        }
    }

    return MakeMapServerPacket(
        MapServerOpcode::PlayerSearchInfoResult,
        sourceActorId,
        std::move(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
