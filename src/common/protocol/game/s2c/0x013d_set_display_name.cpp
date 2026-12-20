#include "protocol/game/s2c/0x013d_set_display_name.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <algorithm>
#include <cstddef>
#include <span>
#include <string_view>
#include <vector>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::CanWriteAt;
using support::MakeMapServerPacket;
using support::PadPayload;
using support::WriteAsciiLimited;
using support::WriteUInt16At;
using support::WriteUInt32At;
using support::WriteUInt8At;
using support::WriteZeroBytes;

namespace
{

inline constexpr std::size_t kSetDisplayNamePayloadSize = 0x28;
inline constexpr std::size_t kSetDisplayNameThreshold   = 0x20;
inline constexpr std::size_t kSetDisplayNameLongLimit   = 0x19;
inline constexpr std::size_t kSetDisplayNameSexOffset   = 0x24;

[[nodiscard]] bool WriteAscii(ByteWriter& writer, std::string_view value, std::size_t count)
{
    const std::size_t writable = std::min(count, value.size());
    for (std::size_t index = 0; index < writable; ++index)
    {
        // count may exceed value.size(); writable prevents an out-of-bounds read.
        if (!writer.WriteUInt8(static_cast<std::uint8_t>(value[index])))
        {
            return false;
        }
    }

    return true;
}

[[nodiscard]] bool ShouldWriteCustomName(std::uint32_t displayNameId, std::string_view customName)
{
    return !customName.empty() && (displayNameId == kSetDisplayNameCustomNameId || displayNameId == kSetDisplayNameInvalidDisplayNameId);
}

} // namespace

std::optional<SubPacket> BuildSetDisplayNamePacket(
    std::uint32_t    sourceActorId,
    std::uint32_t    displayNameId,
    std::string_view customName,
    std::uint32_t    timestamp,
    bool             isSexMale)
{
    ByteWriter payload(kSetDisplayNamePayloadSize);
    if (!payload.WriteUInt32(displayNameId))
    {
        return std::nullopt;
    }

    const bool writesCustomName = ShouldWriteCustomName(displayNameId, customName);
    if (writesCustomName)
    {
        const std::size_t writeLength = customName.size() >= kSetDisplayNameThreshold
                                            ? kSetDisplayNameLongLimit
                                            : customName.size();

        if (!WriteAscii(payload, customName, std::min(writeLength, payload.Remaining())))
        {
            return std::nullopt;
        }
    }

    std::vector<std::uint8_t> bytes = PadPayload(payload);
    if (writesCustomName)
    {
        if (!WriteUInt32At(bytes, kSetDisplayNameSexOffset, isSexMale ? 0U : 1U))
        {
            return std::nullopt;
        }
    }

    return MakeMapServerPacket(
        MapServerOpcode::SetDisplayName,
        sourceActorId,
        std::move(bytes),
        timestamp);
}

} // namespace bahamut::protocol::map
