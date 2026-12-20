#include "protocol/game/s2c/0x012f_kick_event.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/lua_params.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <utility>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::CanWriteAt;
using support::MakeMapServerPacket;
using support::WriteNullTerminatedAsciiAt;
using support::WriteUInt16At;
using support::WriteUInt32At;
using support::WriteUInt8At;

namespace
{

inline constexpr std::size_t   kEventFixedStringFieldSize = 0x20;
inline constexpr std::size_t   kKickEventEventNameOffset  = 0x10;
inline constexpr std::size_t   kKickEventLuaParamsOffset  = 0x30;
inline constexpr std::uint8_t  kKickEventUnknownByte      = 0x17;
inline constexpr std::uint16_t kKickEventUnknownShort     = 0x75DC;
inline constexpr std::uint32_t kKickEventServerCodes      = 0x30400000;

[[nodiscard]] bool WriteLuaParamsAt(
    std::vector<std::uint8_t>&    payload,
    std::size_t                   offset,
    std::span<const std::uint8_t> encodedLuaParams)
{
    const bool hasTerminator =
        !encodedLuaParams.empty() && encodedLuaParams.back() == support::LUA_PARAM_END;
    const std::size_t requiredSize = encodedLuaParams.size() + (hasTerminator ? 0 : 1);
    if (!CanWriteAt(payload, offset, requiredSize))
    {
        return false;
    }

    for (std::size_t index = 0; index < encodedLuaParams.size(); ++index)
    {
        payload[offset + index] = encodedLuaParams[index];
    }

    if (!hasTerminator)
    {
        payload[offset + encodedLuaParams.size()] = support::LUA_PARAM_END;
    }

    return true;
}

} // namespace

std::optional<SubPacket> BuildKickEventPacket(
    std::uint32_t                 triggerActorId,
    std::uint32_t                 ownerActorId,
    std::string_view              eventName,
    std::uint8_t                  eventType,
    std::span<const std::uint8_t> encodedLuaParams,
    std::uint32_t                 timestamp)
{
    std::vector<std::uint8_t> payload(kKickEventPayloadSize, 0);
    if (!WriteUInt32At(payload, 0x00, triggerActorId) || !WriteUInt32At(payload, 0x04, ownerActorId) || !WriteUInt8At(payload, 0x08, eventType) || !WriteUInt8At(payload, 0x09, kKickEventUnknownByte) || !WriteUInt16At(payload, 0x0A, kKickEventUnknownShort) || !WriteUInt32At(payload, 0x0C, kKickEventServerCodes) || !WriteNullTerminatedAsciiAt(payload, kKickEventEventNameOffset, kEventFixedStringFieldSize, eventName) || !WriteLuaParamsAt(payload, kKickEventLuaParamsOffset, encodedLuaParams))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::KickEvent,
        triggerActorId,
        std::move(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
