#pragma once

#include "protocol/sub_packet.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kRecruitmentRequirementCount       = 4;
inline constexpr std::size_t kStartRecruitingRequestCommentSize = 0x180;
inline constexpr std::size_t kStartRecruitingRequestPayloadSize = 0x1BC;
// The client only copies a comment shorter than the wire field.
// xivl-decomp:docs/net/recruitment-request-reply-contract.md#comment-length
inline constexpr std::size_t kRecruitmentCommentMaxLength = kStartRecruitingRequestCommentSize - 1;

// A solo player's listing to find a party. The client script sends the own level
// plus 100 as the lower bound and 200 as the upper bound:
// xivl-client-scripts:docs/party-recruitment-edit-flow.md#operate-in-view-99
inline constexpr std::uint32_t kRecruitmentSeekPartyPurposeId = 99;
inline constexpr std::uint8_t  kRecruitmentSeekPartyLevelCap  = 200;

struct RecruitmentRequirement
{
    std::uint32_t discipleId = 0;
    std::uint32_t classjobId = 0;
    std::uint8_t  minLvl     = 0;
    std::uint8_t  maxLvl     = 0;
    std::uint8_t  num        = 0;
    std::uint8_t  unknown    = 0;
};

struct StartRecruitingRequestPacket
{
    std::uint32_t                                                    purposeId  = 0;
    std::uint32_t                                                    locationId = 0;
    std::uint32_t                                                    subTaskId  = 0;
    std::array<RecruitmentRequirement, kRecruitmentRequirementCount> requirements;
    std::string                                                      comment;
};

struct StartRecruitingRequestPacketParseResult
{
    std::optional<StartRecruitingRequestPacket> packet;
    PacketParseError                            error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] StartRecruitingRequestPacketParseResult ParseStartRecruitingRequestPacket(
    const SubPacket& subPacket);

} // namespace bahamut::protocol::map
