#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

namespace bahamut::map
{

[[nodiscard]] std::vector<std::uint8_t> BuildPopulaceStandardInitReturnParams();

[[nodiscard]] std::vector<std::uint8_t> BuildDoorStandardInitReturnParams(
    std::uint32_t layoutId,
    std::uint32_t instanceId);

// DoorServer value 7 gates the client's midstream open animation.
[[nodiscard]] std::vector<std::uint8_t> BuildDoorServerInitReturnParams(
    std::uint32_t layoutId,
    std::uint32_t instanceId);

// partsMask is a server part mask (see mob_parts.h), emitted as partsExists[1..8].
// active selects the client's aggressive nameplate icon through the aggro slot.
[[nodiscard]] std::vector<std::uint8_t> BuildBattleNpcInitReturnParams(
    std::uint8_t partsMask,
    bool         active);

// Non-mob battle NPCs: partsExists[1] carries activeTarget, the rest are false.
[[nodiscard]] std::vector<std::uint8_t> BuildOpeningNpcInitReturnParams(bool activeTarget);

[[nodiscard]] std::vector<std::uint8_t> DeriveActorInitReturnParams(
    std::string_view classPath,
    std::uint32_t    actorClassId);

// Static spawn rows: captured populace classes carry the event-common count and
// a motion-pack marker. Every other class keeps DeriveActorInitReturnParams.
[[nodiscard]] std::vector<std::uint8_t> DeriveStaticNpcInitReturnParams(
    std::string_view classPath,
    std::uint32_t    actorClassId,
    std::uint32_t    animationId);

} // namespace bahamut::map
