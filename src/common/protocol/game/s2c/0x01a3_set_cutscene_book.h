#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kSetCutsceneBookFlagCount     = 2048;
inline constexpr std::size_t kSetCutsceneBookPayloadSize   = 0x130;
inline constexpr std::size_t kSetCutsceneBookNpcNameOffset = 0x109;
inline constexpr std::size_t kSetCutsceneBookNpcNameLimit  = 0x20;

// Payload 0x04 is the path companion's actor class id minus 1070000, 0x06 the
// 1..9 race and sex code the tree stores as personality because that is the
// chara_companion column name, and 0x07 the coordinate. The client's own getter
// for the 0x06 slot is named _getCutSceneReplaySnpcSkin and feeds
// getSnpcSexualityToSkin, so both words name one value: do not swap the slots.
// Flags index quests 110001..112048. Special replay completion is unestablished
// and its control masks remain zero (xivl-decomp:docs/event/cutscene-replay-state.md).
[[nodiscard]] std::optional<SubPacket> BuildSetCutsceneBookPacket(
    std::uint32_t         sourceActorId,
    std::span<const bool> cutsceneFlags,
    std::string_view      companionNpcName,
    std::int16_t          companionSkin,
    std::uint8_t          companionPersonality,
    std::uint8_t          companionCoordinate,
    std::uint32_t         timestamp = 0);

} // namespace bahamut::protocol::map
