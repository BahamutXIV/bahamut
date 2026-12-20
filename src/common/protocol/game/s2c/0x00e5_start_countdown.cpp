#include "protocol/game/s2c/0x00e5_start_countdown.h"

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

inline constexpr std::size_t kCountdownSyncTimeOffset = 0x08;

// xivl-decomp:docs/net/e5-field-staging.md: the client reads a fixed 32-byte
// text span at 0x18, so the payload reaches 0x38 and the last byte stays NUL.
inline constexpr std::size_t kStartCountdownPayloadSize   = 0x38;
inline constexpr std::size_t kStartCountdownMessageOffset = 0x18;

} // namespace

std::optional<SubPacket> BuildStartCountdownPacket(
    std::uint32_t    sourceActorId,
    std::uint8_t     countdownLength,
    std::uint64_t    syncTime,
    std::string_view message,
    std::uint32_t    timestamp)
{
    ByteWriter payload(kStartCountdownPayloadSize);
    if (!payload.WriteUInt8(countdownLength) || !WriteZeroBytes(payload, kCountdownSyncTimeOffset - payload.Size()) || !payload.WriteUInt64(syncTime) || !WriteZeroBytes(payload, kStartCountdownMessageOffset - payload.Size()) || !WriteAsciiLimited(payload, message, payload.Remaining() - 1))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::StartCountdown,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
