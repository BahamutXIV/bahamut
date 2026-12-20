#pragma once

#include "protocol/sub_packet.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace bahamut::protocol::map
{

// xivl-client-structs:manifests/search_recruitment_wire_contract.json, clientbound 0x01C7.
inline constexpr std::size_t kRecruitmentSearchCapacity    = 30;
inline constexpr std::size_t kRecruitmentSearchRowSize     = 0x50;
inline constexpr std::size_t kRecruitmentSearchPayloadSize = 0x968;

struct RecruitmentSearchRow
{
    std::array<std::uint32_t, 5> key        = {};
    std::uint32_t                purposeId  = 0;
    std::uint32_t                locationId = 0;
    std::uint32_t                discipleId = 0;
    std::uint32_t                classjobId = 0;
    std::uint8_t                 demand     = 0;
    std::uint8_t                 current    = 0;
    std::string                  recruiterName;
};

[[nodiscard]] std::optional<SubPacket> BuildRecruitmentSearchResultsPacket(
    std::uint32_t                         sourceActorId,
    std::span<const RecruitmentSearchRow> rows,
    std::uint32_t                         totalCount);

} // namespace bahamut::protocol::map
