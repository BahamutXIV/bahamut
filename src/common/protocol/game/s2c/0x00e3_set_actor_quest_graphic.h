#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

inline constexpr std::int32_t kSetActorQuestGraphicNone           = 0x0;
inline constexpr std::int32_t kSetActorQuestGraphicQuest          = 0x2;
inline constexpr std::int32_t kSetActorQuestGraphicNoGraphic      = 0x3;
inline constexpr std::int32_t kSetActorQuestGraphicQuestImportant = 0x4;

[[nodiscard]] std::optional<SubPacket> BuildSetActorQuestGraphicPacket(
    std::uint32_t sourceActorId,
    std::int32_t  iconCode  = kSetActorQuestGraphicNone,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
