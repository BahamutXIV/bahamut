#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kRecruitmentSearchRequestPrefixSize = 0x12;
inline constexpr std::size_t kRecruitmentSearchRequestTextSize   = 0x20;
// xivl-client-structs:docs/search-recruitment-wire-contract.md#outbound-framing
inline constexpr std::size_t kRecruitmentSearchRequestPayloadSize = 0x38;

// Find widget values: xivl-client-scripts:docs/party-recruitment-search-filters.md.
// The script's mode 1 repeats a category in both id words, or sends 11 in both
// for the empty row, with the 200 level sentinel. Its list offers neither.
inline constexpr std::uint8_t  kRecruitmentSearchCategoryMode = 1;
inline constexpr std::uint8_t  kRecruitmentSearchClassMode    = 2;
inline constexpr std::uint32_t kRecruitmentSearchNoSelection  = 11;
inline constexpr std::uint8_t  kRecruitmentSearchAnyLevel     = 200;

struct RecruitmentSearchRequestPacket
{
    std::uint32_t purposeId  = 0;
    std::uint32_t locationId = 0;
    // Skill category (1, 21, 29 or 39) and class or job id, 0 for the whole
    // category. Category ids overlap class ids.
    std::uint32_t discipleId = 0;
    std::uint32_t classjobId = 0;
    // The searcher's level in the class, 200 in a find players search.
    std::uint8_t level     = 0;
    std::uint8_t classMode = 0;
    std::string  text;
};

struct RecruitmentSearchRequestPacketParseResult
{
    std::optional<RecruitmentSearchRequestPacket> packet;
    PacketParseError                              error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] RecruitmentSearchRequestPacketParseResult ParseRecruitmentSearchRequestPacket(
    const SubPacket& subPacket);

} // namespace bahamut::protocol::map
