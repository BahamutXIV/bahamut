#pragma once

#include <cstdint>
#include <string_view>

// Values named by runtime signatures and generated tables, apart from their packet builders.
namespace bahamut::protocol::map
{

// Payload: u16 track (sound 0x07FE0000 + track), u8 mode. Sampled captures use only modes 1 and 4
// for battle music: the region battle track with mode 1 when a mob claims the player, the zone field
// track with mode 4 1-2 s after the last claimed mob dies or the player is KO'd. Modes 2/3
// (pause and resume the field track) do not appear in the sampled captures.
inline constexpr std::uint16_t kSetMusicEffectImmediate = 0x1;
// Mode 0x04 fades the current track out over 2 s, then starts the new one. Zone changes use it.
inline constexpr std::uint16_t kSetMusicEffectFadeIn = 0x4;

inline constexpr std::uint8_t kAddActorSpawnValue = 0x08;

} // namespace bahamut::protocol::map
