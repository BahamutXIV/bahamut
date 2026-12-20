#pragma once

#include <cstddef>
#include <cstdint>

namespace bahamut::protocol::game::support
{

// Shared wire offsets keep group builders and deferred-response readers aligned.
inline constexpr std::size_t kGroupSequenceIdOffset                   = 0x08;
inline constexpr std::size_t kGroupHeaderLocationOffset               = 0x00;
inline constexpr std::size_t kGroupHeaderGroupIdOffset                = 0x28;
inline constexpr std::size_t kGroupHeaderTypeOffset                   = 0x30;
inline constexpr std::size_t kGroupHeaderMemberCountOffset            = 0x74;
inline constexpr std::size_t kSynchGroupWorkValuesGroupIdOffset       = 0x00;
inline constexpr std::size_t kSynchGroupWorkValuesLengthOffset        = 0x08;
inline constexpr std::size_t kSynchGroupWorkValuesFirstPropertyOffset = 0x0A;

// Plain enum: values mix with raw wire u32 fields.
enum GroupType : std::uint32_t
{
    GROUP_TYPE_PARTY                                  = 0x2711,
    GROUP_TYPE_MONSTER_PARTY                          = 0x2712,
    GROUP_TYPE_CONTENT_GROUP_SIMPLE_CONTENT_GROUP_24B = 30006,
    GROUP_TYPE_RETAINER                               = 0x13881,
    GROUP_TYPE_RETAINER_MEETING_RELATION              = 50003,
    GROUP_TYPE_LINKSHELL                              = 0x4E22,
};

inline constexpr std::uint32_t kContentMemberLayoutId          = 1001;
inline constexpr std::uint32_t kGroupLayoutPlayerDisplayNameId = 0xFFFFFFFFU;

// The client interprets the high nibble as the group-type discriminator. Map-owned party
// ids stay out of world's 0x8000 range: an equal world invite or linkshell id makes the
// client reuse the existing group object, so the invite popup never opens.
inline constexpr std::uint64_t kPlayerWorkGroupFlag = 0xC000000000000000ULL;

} // namespace bahamut::protocol::game::support
