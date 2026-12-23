#pragma once

#include "protocol/game/c2s/0x01c3_start_recruiting_request.h"
#include "protocol/sub_packet.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kCurrentRecruitmentDetailsPayloadSize         = 0x1F8;
inline constexpr std::size_t kCurrentRecruitmentDetailsCommentOffset       = 0x40;
inline constexpr std::size_t kCurrentRecruitmentDetailsRecruiterNameOffset = 0x1C0;
inline constexpr std::size_t kCurrentRecruitmentDetailsStateFlagOffset     = 0x1E0;
inline constexpr std::size_t kCurrentRecruitmentDetailsRecruiterNameSize   = 0x20;

struct CurrentRecruitmentDetailsPacket
{
    std::string                                                      recruiterName;
    std::string                                                      comment;
    std::uint32_t                                                    purposeId        = 0;
    std::uint32_t                                                    locationId       = 0;
    std::uint32_t                                                    subTaskId        = 0;
    std::uint32_t                                                    remainingSeconds = 0;
    std::array<RecruitmentRequirement, kRecruitmentRequirementCount> requirements;
    // Current members per requirement, the u8 after its requested count; the
    // client formats it as "current / requested".
    // xivl-decomp:docs/net/current-recruitment-member-count.md
    std::array<std::uint8_t, kRecruitmentRequirementCount> currentCounts = {};
};

[[nodiscard]] std::optional<SubPacket> BuildCurrentRecruitmentDetailsPacket(
    std::uint32_t                          sourceActorId,
    const CurrentRecruitmentDetailsPacket& details,
    std::uint32_t                          timestamp = 0);

[[nodiscard]] std::optional<SubPacket> BuildEmptyCurrentRecruitmentDetailsPacket(
    std::uint32_t sourceActorId,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
