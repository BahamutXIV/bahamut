// opcodes: 0x0157-0x016a
#include "protocol/game/s2c/game_message_variants.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/lua_params.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <span>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::PadPayload;
using support::WriteAsciiLimited;
using support::WriteZeroBytes;

namespace
{

[[nodiscard]] bool HasLuaParamEnd(std::span<const std::uint8_t> encodedLuaParams)
{
    return !encodedLuaParams.empty() && encodedLuaParams.back() == support::LUA_PARAM_END;
}

[[nodiscard]] std::size_t LuaParamWireSize(std::span<const std::uint8_t> encodedLuaParams)
{
    return encodedLuaParams.size() + (HasLuaParamEnd(encodedLuaParams) ? 0 : 1);
}

[[nodiscard]] bool WriteLuaParams(
    ByteWriter&                   writer,
    std::span<const std::uint8_t> encodedLuaParams)
{
    if (!writer.WriteBytes(encodedLuaParams))
    {
        return false;
    }

    if (!HasLuaParamEnd(encodedLuaParams))
    {
        return writer.WriteUInt8(support::LUA_PARAM_END);
    }

    return true;
}

[[nodiscard]] std::optional<MapServerOpcode> SelectGameMessageWithActorOpcode(
    std::size_t luaParamWireSize)
{
    if (luaParamWireSize <= 0x08)
    {
        return MapServerOpcode::GameMessageWithActor2;
    }

    if (luaParamWireSize <= 0x10)
    {
        return MapServerOpcode::GameMessageWithActor3;
    }

    if (luaParamWireSize <= 0x20)
    {
        return MapServerOpcode::GameMessageWithActor4;
    }

    // xivl-decomp:docs/script/sendlog-sink-chain.md, SL-06: the client copies
    // 0x40 parameter bytes although this payload has room for more.
    if (luaParamWireSize <= 0x40)
    {
        return MapServerOpcode::GameMessageWithActor5;
    }

    return std::nullopt;
}

[[nodiscard]] std::optional<MapServerOpcode> SelectGameMessageWithoutActorOpcode(
    std::size_t luaParamWireSize)
{
    if (luaParamWireSize <= 0x08)
    {
        return MapServerOpcode::GameMessageWithoutActor2;
    }

    if (luaParamWireSize <= 0x10)
    {
        return MapServerOpcode::GameMessageWithoutActor3;
    }

    if (luaParamWireSize <= 0x20)
    {
        return MapServerOpcode::GameMessageWithoutActor4;
    }

    if (luaParamWireSize <=
        kGameMessageWithoutActor5PayloadSize - kGameMessageWithoutActorLuaParamsOffset)
    {
        return MapServerOpcode::GameMessageWithoutActor5;
    }

    return std::nullopt;
}

// xivl-decomp:docs/script/sendlog-sink-chain.md, SL-06 and SL-07: the client
// reads the sender to its NUL, parameters start after the 0x20 sender field,
// and the largest shape copies 0x40 parameter bytes.
[[nodiscard]] bool WriteCustomSender(ByteWriter& writer, std::string_view sender)
{
    return WriteAsciiLimited(writer, sender, kGameMessageCustomSenderSize - 1) &&
           WriteZeroBytes(writer, kGameMessageCustomSenderSenderOffset + kGameMessageCustomSenderSize - writer.Size());
}

[[nodiscard]] std::optional<MapServerOpcode> SelectGameMessageCustomSenderOpcode(
    std::size_t luaParamWireSize)
{
    if (luaParamWireSize <= 0x08)
    {
        return MapServerOpcode::GameMessageCustomSender2;
    }

    if (luaParamWireSize <= 0x10)
    {
        return MapServerOpcode::GameMessageCustomSender3;
    }

    if (luaParamWireSize <= 0x20)
    {
        return MapServerOpcode::GameMessageCustomSender4;
    }

    if (luaParamWireSize <= kGameMessageCustomSenderParamsMaxSize)
    {
        return MapServerOpcode::GameMessageCustomSender5;
    }

    return std::nullopt;
}

[[nodiscard]] std::optional<MapServerOpcode> SelectGameMessageDisplayIdSenderOpcode(
    std::size_t luaParamWireSize)
{
    if (luaParamWireSize <= 0x08)
    {
        return MapServerOpcode::GameMessageDisplayIdSender2;
    }

    if (luaParamWireSize <= 0x10)
    {
        return MapServerOpcode::GameMessageDisplayIdSender3;
    }

    if (luaParamWireSize <= 0x20)
    {
        return MapServerOpcode::GameMessageDisplayIdSender4;
    }

    if (luaParamWireSize <= kGameMessageDisplayIdSenderParamsMaxSize)
    {
        return MapServerOpcode::GameMessageDisplayIdSender5;
    }

    return std::nullopt;
}

[[nodiscard]] std::size_t GameMessageWithActorPayloadSize(MapServerOpcode opcode)
{
    switch (opcode)
    {
        case MapServerOpcode::GameMessageWithActor2:
            return kGameMessageWithActor2PayloadSize;
        case MapServerOpcode::GameMessageWithActor3:
            return kGameMessageWithActor3PayloadSize;
        case MapServerOpcode::GameMessageWithActor4:
            return kGameMessageWithActor4PayloadSize;
        case MapServerOpcode::GameMessageWithActor5:
            return kGameMessageWithActor5PayloadSize;
        default:
            return kGameMessageWithActor1PayloadSize;
    }
}

[[nodiscard]] std::size_t GameMessageCustomSenderPayloadSize(MapServerOpcode opcode)
{
    switch (opcode)
    {
        case MapServerOpcode::GameMessageCustomSender2:
            return kGameMessageCustomSender2PayloadSize;
        case MapServerOpcode::GameMessageCustomSender3:
            return kGameMessageCustomSender3PayloadSize;
        case MapServerOpcode::GameMessageCustomSender4:
            return kGameMessageCustomSender4PayloadSize;
        case MapServerOpcode::GameMessageCustomSender5:
            return kGameMessageCustomSender5PayloadSize;
        default:
            return kGameMessageCustomSender1PayloadSize;
    }
}

[[nodiscard]] std::size_t GameMessageDisplayIdSenderPayloadSize(MapServerOpcode opcode)
{
    switch (opcode)
    {
        case MapServerOpcode::GameMessageDisplayIdSender2:
            return kGameMessageDisplayIdSender2PayloadSize;
        case MapServerOpcode::GameMessageDisplayIdSender3:
            return kGameMessageDisplayIdSender3PayloadSize;
        case MapServerOpcode::GameMessageDisplayIdSender4:
            return kGameMessageDisplayIdSender4PayloadSize;
        case MapServerOpcode::GameMessageDisplayIdSender5:
            return kGameMessageDisplayIdSender5PayloadSize;
        default:
            return kGameMessageDisplayIdSender1PayloadSize;
    }
}

[[nodiscard]] std::size_t GameMessageWithoutActorPayloadSize(MapServerOpcode opcode)
{
    switch (opcode)
    {
        case MapServerOpcode::GameMessageWithoutActor2:
            return kGameMessageWithoutActor2PayloadSize;
        case MapServerOpcode::GameMessageWithoutActor3:
            return kGameMessageWithoutActor3PayloadSize;
        case MapServerOpcode::GameMessageWithoutActor4:
            return kGameMessageWithoutActor4PayloadSize;
        case MapServerOpcode::GameMessageWithoutActor5:
            return kGameMessageWithoutActor5PayloadSize;
        default:
            return kGameMessageWithoutActor1PayloadSize;
    }
}

} // namespace

std::optional<SubPacket> BuildGameMessageWithActorPacket(
    std::uint32_t                 sourceActorId,
    std::uint32_t                 actorId,
    std::uint32_t                 textOwnerActorId,
    std::uint16_t                 textId,
    std::uint8_t                  log,
    std::span<const std::uint8_t> encodedLuaParams,
    std::uint32_t                 timestamp)
{
    if (encodedLuaParams.empty())
    {
        ByteWriter payload(kGameMessageWithActor1PayloadSize);
        if (!payload.WriteUInt32(actorId) || !payload.WriteUInt32(textOwnerActorId) || !payload.WriteUInt16(textId) || !payload.WriteUInt16(log))
        {
            return std::nullopt;
        }

        return MakeMapServerPacket(MapServerOpcode::GameMessageWithActor1,
                                   sourceActorId,
                                   PadPayload(payload),
                                   timestamp);
    }

    const std::size_t              luaParamWireSize = LuaParamWireSize(encodedLuaParams);
    std::optional<MapServerOpcode> opcode =
        SelectGameMessageWithActorOpcode(luaParamWireSize);
    if (!opcode.has_value())
    {
        return std::nullopt;
    }

    ByteWriter payload(GameMessageWithActorPayloadSize(*opcode));
    if (!payload.WriteUInt32(actorId) || !payload.WriteUInt32(textOwnerActorId) || !payload.WriteUInt16(textId) || !payload.WriteUInt16(log) || !WriteLuaParams(payload, encodedLuaParams))
    {
        return std::nullopt;
    }

    if (luaParamWireSize <= 0x08)
    {
        if (!WriteZeroBytes(
                payload,
                kGameMessageWithActorSmallParamFooterOffset - payload.Size()) ||
            !payload.WriteUInt32(kGameMessageWithActorSmallParamFooterValue))
        {
            return std::nullopt;
        }
    }

    return MakeMapServerPacket(*opcode,
                               sourceActorId,
                               PadPayload(payload),
                               timestamp);
}

std::optional<SubPacket> BuildGameMessageCustomSenderPacket(
    std::uint32_t                 sourceActorId,
    std::uint32_t                 textOwnerActorId,
    std::uint16_t                 textId,
    std::string_view              sender,
    std::uint8_t                  log,
    std::span<const std::uint8_t> encodedLuaParams,
    std::uint32_t                 timestamp)
{
    if (encodedLuaParams.empty())
    {
        ByteWriter payload(kGameMessageCustomSender1PayloadSize);
        if (!payload.WriteUInt32(textOwnerActorId) || !payload.WriteUInt16(textId) || !payload.WriteUInt16(log) || !WriteCustomSender(payload, sender))
        {
            return std::nullopt;
        }

        return MakeMapServerPacket(MapServerOpcode::GameMessageCustomSender1,
                                   sourceActorId,
                                   PadPayload(payload),
                                   timestamp);
    }

    const std::size_t              luaParamWireSize = LuaParamWireSize(encodedLuaParams);
    std::optional<MapServerOpcode> opcode =
        SelectGameMessageCustomSenderOpcode(luaParamWireSize);
    if (!opcode.has_value())
    {
        return std::nullopt;
    }

    ByteWriter payload(GameMessageCustomSenderPayloadSize(*opcode));
    if (!payload.WriteUInt32(textOwnerActorId) || !payload.WriteUInt16(textId) || !payload.WriteUInt16(log) || !WriteCustomSender(payload, sender) || !WriteLuaParams(payload, encodedLuaParams))
    {
        return std::nullopt;
    }

    if (luaParamWireSize <= 0x08)
    {
        if (!WriteZeroBytes(
                payload,
                kGameMessageCustomSenderSmallParamFooterOffset - payload.Size()) ||
            !payload.WriteUInt32(kGameMessageCustomSenderSmallParamFooterValue))
        {
            return std::nullopt;
        }
    }

    return MakeMapServerPacket(*opcode,
                               sourceActorId,
                               PadPayload(payload),
                               timestamp);
}

std::optional<SubPacket> BuildGameMessageDisplayIdSenderPacket(
    std::uint32_t                 sourceActorId,
    std::uint32_t                 textOwnerActorId,
    std::uint16_t                 textId,
    std::uint32_t                 senderDisplayNameId,
    std::uint8_t                  log,
    std::span<const std::uint8_t> encodedLuaParams,
    std::uint32_t                 timestamp)
{
    if (encodedLuaParams.empty())
    {
        ByteWriter payload(kGameMessageDisplayIdSender1PayloadSize);
        if (!payload.WriteUInt32(senderDisplayNameId) || !payload.WriteUInt32(textOwnerActorId) || !payload.WriteUInt16(textId) || !payload.WriteUInt16(log))
        {
            return std::nullopt;
        }

        return MakeMapServerPacket(MapServerOpcode::GameMessageDisplayIdSender1,
                                   sourceActorId,
                                   PadPayload(payload),
                                   timestamp);
    }

    const std::size_t              luaParamWireSize = LuaParamWireSize(encodedLuaParams);
    std::optional<MapServerOpcode> opcode =
        SelectGameMessageDisplayIdSenderOpcode(luaParamWireSize);
    if (!opcode.has_value())
    {
        return std::nullopt;
    }

    ByteWriter payload(GameMessageDisplayIdSenderPayloadSize(*opcode));
    if (!payload.WriteUInt32(senderDisplayNameId) || !payload.WriteUInt32(textOwnerActorId) || !payload.WriteUInt16(textId) || !payload.WriteUInt16(log) || !WriteLuaParams(payload, encodedLuaParams))
    {
        return std::nullopt;
    }

    if (luaParamWireSize <= 0x08)
    {
        if (!WriteZeroBytes(
                payload,
                kGameMessageDisplayIdSenderSmallParamFooterOffset - payload.Size()) ||
            !payload.WriteUInt32(kGameMessageDisplayIdSenderSmallParamFooterValue))
        {
            return std::nullopt;
        }
    }

    return MakeMapServerPacket(*opcode,
                               sourceActorId,
                               PadPayload(payload),
                               timestamp);
}

std::optional<SubPacket> BuildGameMessageWithoutActorPacket(
    std::uint32_t                 sourceActorId,
    std::uint32_t                 textOwnerActorId,
    std::uint16_t                 textId,
    std::uint8_t                  log,
    std::span<const std::uint8_t> encodedLuaParams,
    std::uint32_t                 timestamp)
{
    if (encodedLuaParams.empty())
    {
        ByteWriter payload(kGameMessageWithoutActor1PayloadSize);
        if (!payload.WriteUInt32(textOwnerActorId) || !payload.WriteUInt16(textId) || !payload.WriteUInt16(log))
        {
            return std::nullopt;
        }

        return MakeMapServerPacket(MapServerOpcode::GameMessageWithoutActor1,
                                   sourceActorId,
                                   PadPayload(payload),
                                   timestamp);
    }

    const std::size_t              luaParamWireSize = LuaParamWireSize(encodedLuaParams);
    std::optional<MapServerOpcode> opcode =
        SelectGameMessageWithoutActorOpcode(luaParamWireSize);
    if (!opcode.has_value())
    {
        return std::nullopt;
    }

    ByteWriter payload(GameMessageWithoutActorPayloadSize(*opcode));
    if (!payload.WriteUInt32(textOwnerActorId) || !payload.WriteUInt16(textId) || !payload.WriteUInt16(log) || !WriteLuaParams(payload, encodedLuaParams))
    {
        return std::nullopt;
    }

    if (luaParamWireSize <= 0x08)
    {
        if (!WriteZeroBytes(
                payload,
                kGameMessageWithoutActorSmallParamFooterOffset - payload.Size()) ||
            !payload.WriteUInt32(kGameMessageWithoutActorSmallParamFooterValue))
        {
            return std::nullopt;
        }
    }

    return MakeMapServerPacket(*opcode,
                               sourceActorId,
                               PadPayload(payload),
                               timestamp);
}

} // namespace bahamut::protocol::map
