#include "protocol/game/s2c/0x017c_group_header.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/group_wire.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <vector>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::WriteUInt32At;
using support::WriteUInt64At;

namespace
{

inline constexpr std::size_t kGroupNameLimit = 0x20;

inline constexpr std::uint64_t kGroupHeaderListControl = 3;

inline constexpr std::size_t   kGroupHeaderPayloadSize       = 0x78;
inline constexpr std::size_t   kGroupHeaderNameOffset        = 0x44;
inline constexpr std::uint32_t kGroupHeaderFooterValue       = 0x6D;
inline constexpr std::uint32_t kGroupHeaderRetailFooterValue = 0x3F3E;

using bahamut::protocol::game::support::WriteAsciiLimitedAtTruncating;

// The client looks a chat token up across the groups that list the player and
// takes the match with the lowest group id, so each linkshell needs its own.
// The values are server-authored. World linkshell ids come from a counter, so
// their low 31 bits differ.
// xivl-decomp:docs/net/group-store-transaction.md, Chat tokens
[[nodiscard]] std::uint32_t LinkshellChatToken(std::uint64_t groupId)
{
    return 0x80000000U | static_cast<std::uint32_t>(groupId);
}

} // namespace

std::optional<std::uint32_t> ReadGroupHeaderSelectedEntryToken(
    const SubPacket& packet)
{
    if (packet.GameOpcode() != static_cast<std::uint16_t>(MapServerOpcode::GroupHeader) ||
        packet.payload.size() < kGroupHeaderSelectedEntryTokenOffset + sizeof(std::uint32_t))
    {
        return std::nullopt;
    }

    ByteReader reader(std::span<const std::uint8_t>(packet.payload).subspan(kGroupHeaderSelectedEntryTokenOffset));
    return reader.ReadUInt32();
}

std::optional<SubPacket> BuildGroupHeaderPacket(
    std::uint32_t      playerActorId,
    std::uint32_t      locationCode,
    std::uint64_t      sequenceId,
    const GroupHeader& group,
    std::uint32_t      timestamp)
{
    const bool isRetailMultiMemberParty =
        group.typeId == support::GROUP_TYPE_PARTY && group.memberCount > 1;
    const bool isRetailMonsterParty = group.typeId == support::GROUP_TYPE_MONSTER_PARTY;

    // Multi-member retail parties zero +0x10/+0x18 and use footer 0x3F3E.
    // Retail monster parties zero +0x10/+0x18 and the whole footer.
    const bool          zeroesListFields      = isRetailMultiMemberParty || isRetailMonsterParty;
    const std::uint64_t listControlField      = zeroesListFields ? 0 : kGroupHeaderListControl;
    const std::uint64_t duplicateGroupIdField = zeroesListFields ? 0 : group.groupId;
    const std::uint32_t footerValue           = isRetailMonsterParty       ? 0
                                                : isRetailMultiMemberParty ? kGroupHeaderRetailFooterValue
                                                                           : kGroupHeaderFooterValue;
    const std::uint32_t chatToken             = group.typeId == support::GROUP_TYPE_LINKSHELL
                                                    ? LinkshellChatToken(group.groupId)
                                                    : footerValue;

    std::vector<std::uint8_t> payload(kGroupHeaderPayloadSize, 0);
    if (!WriteUInt64At(payload, support::kGroupHeaderLocationOffset, locationCode) || !WriteUInt64At(payload, support::kGroupSequenceIdOffset, sequenceId) || !WriteUInt64At(payload, 0x10, listControlField) || !WriteUInt64At(payload, 0x18, duplicateGroupIdField) || !WriteUInt64At(payload, 0x20, 0) || !WriteUInt64At(payload, support::kGroupHeaderGroupIdOffset, group.groupId) || !WriteUInt32At(payload, support::kGroupHeaderTypeOffset, group.typeId) || !WriteUInt32At(payload, 0x40, static_cast<std::uint32_t>(group.localizedName)) || !WriteUInt32At(payload, kGroupHeaderSelectedEntryTokenOffset, chatToken) || !WriteUInt32At(payload, kGroupHeaderSelectedEntryTokenOffset + 0x04, chatToken) || !WriteUInt32At(payload, kGroupHeaderSelectedEntryTokenOffset + 0x08, chatToken) || !WriteUInt32At(payload, kGroupHeaderSelectedEntryTokenOffset + 0x0C, chatToken) || !WriteUInt32At(payload, support::kGroupHeaderMemberCountOffset, group.memberCount))
    {
        return std::nullopt;
    }

    WriteAsciiLimitedAtTruncating(payload, kGroupHeaderNameOffset, kGroupNameLimit, group.groupName);
    return MakeMapServerPacket(MapServerOpcode::GroupHeader, playerActorId, payload, timestamp);
}

} // namespace bahamut::protocol::map
