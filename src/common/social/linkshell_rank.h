#pragma once

#include <cstddef>
#include <cstdint>

namespace bahamut::social
{

inline constexpr std::uint8_t kLinkshellRankGuest  = 0x01;
inline constexpr std::uint8_t kLinkshellRankMember = 0x04;
inline constexpr std::uint8_t kLinkshellRankLeader = 0x07;
inline constexpr std::uint8_t kLinkshellRankMaster = 0x0A;

inline constexpr std::size_t kLinkshellMaxMembers = 128;

} // namespace bahamut::social
