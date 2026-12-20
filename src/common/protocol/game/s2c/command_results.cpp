// opcodes: 0x0139,0x013a,0x013b
#include "protocol/game/s2c/command_results.h"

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

[[nodiscard]] bool WriteCommandResultHeader(
    std::vector<std::uint8_t>& payload,
    std::uint32_t              sourceActorId,
    std::uint32_t              animationId,
    std::uint32_t              count,
    std::uint16_t              commandId,
    std::uint16_t              footer)
{
    return WriteUInt32At(payload, kCommandResultSourceActorOffset, sourceActorId) && WriteUInt32At(payload, kCommandResultAnimationOffset, animationId) && WriteUInt32At(payload, kCommandResultCountOffset, count) && WriteUInt16At(payload, kCommandResultCommandIdOffset, commandId) && WriteUInt16At(payload, kCommandResultFooterOffset, footer);
}

[[nodiscard]] bool WriteCommandResultAction(
    std::vector<std::uint8_t>& payload,
    const CommandResult&       action,
    std::size_t                index,
    std::size_t                targetIdsOffset,
    std::size_t                amountsOffset,
    std::size_t                textIdsOffset,
    std::size_t                effectIdsOffset,
    std::size_t                paramsOffset,
    std::size_t                hitNumsOffset)
{
    return WriteUInt32At(payload, targetIdsOffset + (index * sizeof(std::uint32_t)), action.targetId) && WriteUInt16At(payload, amountsOffset + (index * sizeof(std::uint16_t)), action.amount) && WriteUInt16At(payload, textIdsOffset + (index * sizeof(std::uint16_t)), action.worldMasterTextId) && WriteUInt32At(payload, effectIdsOffset + (index * sizeof(std::uint32_t)), action.effectId) && WriteUInt8At(payload, paramsOffset + index, action.param) && WriteUInt8At(payload, hitNumsOffset + index, action.hitNum);
}

[[nodiscard]] std::optional<SubPacket> BuildCommandResultListPacket(
    MapServerOpcode                opcode,
    std::uint32_t                  sourceActorId,
    std::uint32_t                  animationId,
    std::uint16_t                  commandId,
    std::span<const CommandResult> actions,
    std::size_t                    offset,
    std::size_t                    capacity,
    std::size_t                    payloadSize,
    std::uint16_t                  footer,
    std::size_t                    targetIdsOffset,
    std::size_t                    amountsOffset,
    std::size_t                    textIdsOffset,
    std::size_t                    effectIdsOffset,
    std::size_t                    paramsOffset,
    std::size_t                    hitNumsOffset,
    std::uint32_t                  timestamp)
{
    const std::size_t count = offset < actions.size()
                                  ? std::min(actions.size() - offset, capacity)
                                  : 0;

    std::vector<std::uint8_t> payload(payloadSize, 0);
    if (!WriteCommandResultHeader(
            payload,
            sourceActorId,
            animationId,
            static_cast<std::uint32_t>(count),
            commandId,
            footer))
    {
        return std::nullopt;
    }

    for (std::size_t index = 0; index < count; ++index)
    {
        if (!WriteCommandResultAction(
                payload,
                actions[offset + index],
                index,
                targetIdsOffset,
                amountsOffset,
                textIdsOffset,
                effectIdsOffset,
                paramsOffset,
                hitNumsOffset))
        {
            return std::nullopt;
        }
    }

    return MakeMapServerPacket(opcode, sourceActorId, std::move(payload), timestamp);
}

} // namespace

std::optional<SubPacket> BuildCommandResultX01Packet(
    std::uint32_t sourceActorId,
    std::uint32_t animationId,
    std::uint16_t commandId,
    CommandResult action,
    std::uint32_t timestamp)
{
    std::vector<std::uint8_t> payload(kCommandResultX01PayloadSize, 0);
    if (!WriteCommandResultHeader(
            payload,
            sourceActorId,
            animationId,
            1,
            commandId,
            kCommandResultX10Footer) ||
        !WriteCommandResultAction(
            payload,
            action,
            0,
            kCommandResultX01TargetIdOffset,
            kCommandResultX01AmountOffset,
            kCommandResultX01TextIdOffset,
            kCommandResultX01EffectIdOffset,
            kCommandResultX01ParamOffset,
            kCommandResultX01HitNumOffset))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::CommandResultX01,
        sourceActorId,
        std::move(payload),
        timestamp);
}

std::optional<SubPacket> BuildCommandResultX10Packet(
    std::uint32_t                  sourceActorId,
    std::uint32_t                  animationId,
    std::uint16_t                  commandId,
    std::span<const CommandResult> actions,
    std::size_t                    offset,
    std::uint32_t                  timestamp)
{
    return BuildCommandResultListPacket(
        MapServerOpcode::CommandResultX10,
        sourceActorId,
        animationId,
        commandId,
        actions,
        offset,
        kCommandResultX10Capacity,
        kCommandResultX10PayloadSize,
        kCommandResultX10Footer,
        kCommandResultX10TargetIdsOffset,
        kCommandResultX10AmountsOffset,
        kCommandResultX10TextIdsOffset,
        kCommandResultX10EffectIdsOffset,
        kCommandResultX10ParamsOffset,
        kCommandResultX10HitNumsOffset,
        timestamp);
}

std::optional<SubPacket> BuildCommandResultX18Packet(
    std::uint32_t                  sourceActorId,
    std::uint32_t                  animationId,
    std::uint16_t                  commandId,
    std::span<const CommandResult> actions,
    std::size_t                    offset,
    std::uint32_t                  timestamp)
{
    return BuildCommandResultListPacket(
        MapServerOpcode::CommandResultX18,
        sourceActorId,
        animationId,
        commandId,
        actions,
        offset,
        kCommandResultX18Capacity,
        kCommandResultX18PayloadSize,
        kCommandResultX18Footer,
        kCommandResultX18TargetIdsOffset,
        kCommandResultX18AmountsOffset,
        kCommandResultX18TextIdsOffset,
        kCommandResultX18EffectIdsOffset,
        kCommandResultX18ParamsOffset,
        kCommandResultX18HitNumsOffset,
        timestamp);
}

} // namespace bahamut::protocol::map
