#include "protocol/game/s2c/0x01db_retainer_result_body.h"

#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::WriteUInt32At;
using support::WriteUInt64At;

std::optional<SubPacket> BuildRetainerResultBodyPacket(
    std::uint32_t                       sourceActorId,
    std::span<const ItemSearchPriceRow> rows,
    std::uint32_t                       timestamp)
{
    std::vector<std::uint8_t> payload(kRetainerResultBodyPayloadSize + (rows.size() * kRetainerResultBodyRowStride), 0);
    if (!WriteUInt32At(payload, kRetainerResultBodyCountOffset, static_cast<std::uint32_t>(rows.size())))
    {
        return std::nullopt;
    }

    std::size_t base = kRetainerResultBodyPayloadSize;
    for (const ItemSearchPriceRow& row : rows)
    {
        if (row.quantity < 1 ||
            !WriteUInt64At(payload, base, row.listingId) ||
            !WriteUInt32At(payload, base + 0x08, row.itemId) ||
            !WriteUInt32At(payload, base + 0x0C, row.districtIndex) ||
            !WriteUInt32At(payload, base + 0x10, static_cast<std::uint32_t>(row.price)) ||
            !WriteUInt32At(payload, base + 0x14, static_cast<std::uint32_t>(row.quantity)))
        {
            return std::nullopt;
        }
        payload[base + 0x18] = row.setSale ? 1 : 0;
        payload[base + 0x19] = row.quality;
        std::copy_n(
            row.sellerName.begin(),
            std::min(row.sellerName.size(), kRetainerResultBodyNameCapacity - 1),
            payload.begin() + static_cast<std::ptrdiff_t>(base + 0x1C));
        base += kRetainerResultBodyRowStride;
    }

    return MakeMapServerPacket(
        MapServerOpcode::RetainerResultBody,
        sourceActorId,
        std::move(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
