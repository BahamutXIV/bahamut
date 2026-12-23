#include "protocol/game/s2c/0x00cc_actor_instantiate.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/lua_params.h"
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

inline constexpr std::size_t   kActorInstantiatePayloadSize      = 0x108;
inline constexpr std::uint16_t kActorInstantiateInstanceId       = 0;
inline constexpr std::uint16_t kActorInstantiateFlags            = 0x3040;
inline constexpr std::size_t   kActorInstantiateObjectNameOffset = 0x04;
inline constexpr std::size_t   kActorInstantiateClassNameOffset  = 0x24;
inline constexpr std::size_t   kActorInstantiateInitParamsOffset = 0x44;
inline constexpr std::size_t   kActorInstantiateInitParamsSize   = 0xC0;
inline constexpr std::size_t   kActorInstantiateNameLength       = 0x20;

} // namespace

std::optional<SubPacket> BuildActorInstantiatePacket(
    std::uint32_t    sourceActorId,
    std::string_view objectName,
    std::string_view className,
    std::uint32_t    timestamp)
{
    const std::uint8_t emptyInitParams[] = { support::LUA_PARAM_END };
    return BuildActorInstantiatePacket(sourceActorId, objectName, className, emptyInitParams, timestamp);
}

std::optional<SubPacket> BuildActorInstantiatePacket(
    std::uint32_t                 sourceActorId,
    std::string_view              objectName,
    std::string_view              className,
    std::span<const std::uint8_t> encodedInitParams,
    std::uint32_t                 timestamp)
{
    if (encodedInitParams.size() > kActorInstantiateInitParamsSize)
    {
        return std::nullopt;
    }

    ByteWriter payload(kActorInstantiatePayloadSize);
    if (!payload.WriteUInt16(kActorInstantiateInstanceId) || !payload.WriteUInt16(kActorInstantiateFlags) || !WriteAsciiLimited(payload, objectName, kActorInstantiateNameLength) || !WriteZeroBytes(payload, kActorInstantiateClassNameOffset - payload.Size()) || !WriteAsciiLimited(payload, className, kActorInstantiateNameLength) || !WriteZeroBytes(payload, kActorInstantiateInitParamsOffset - payload.Size()) || !payload.WriteBytes(encodedInitParams))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::ActorInstantiate,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
