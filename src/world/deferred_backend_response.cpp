#include "deferred_backend_response.h"

#include "protocol/game/s2c/0x017c_group_header.h"
#include "protocol/game/support/group_wire.h"
#include "protocol/opcodes.h"
#include "protocol/packet_diagnostics.h"

#include <algorithm>
#include <unordered_map>

namespace bahamut::world
{
namespace
{

using protocol::diagnostics::ReadUInt32;
using protocol::diagnostics::ReadUInt64;

[[nodiscard]] bool IsPartyGroupHeader(const protocol::SubPacket& packet)
{
    std::optional<std::uint16_t> opcode = packet.GameOpcode();
    return opcode.has_value() && *opcode == static_cast<std::uint16_t>(protocol::MapServerOpcode::GroupHeader) && ReadUInt32(packet, protocol::game::support::kGroupHeaderTypeOffset).value_or(0) == protocol::game::support::GROUP_TYPE_PARTY;
}

// A client asks for a group's /_init once. Later roster resends for that group must not
// wait for another ask, so the initialized ids outlive each deferred response.
std::unordered_map<std::uint32_t, std::vector<std::uint64_t>>& InitializedWorldGroupsBySession()
{
    static std::unordered_map<std::uint32_t, std::vector<std::uint64_t>> groups;
    return groups;
}

[[nodiscard]] bool HasInitializedWorldGroup(
    const DeferredBackendClientResponse& response,
    std::uint64_t                        groupId)
{
    const auto contains = [groupId](const std::vector<std::uint64_t>& ids)
    {
        return std::find(ids.begin(), ids.end(), groupId) != ids.end();
    };
    if (contains(response.initializedWorldGroupIds))
    {
        return true;
    }
    const auto& bySession = InitializedWorldGroupsBySession();
    const auto  session   = bySession.find(response.sessionId);
    return session != bySession.end() && contains(session->second);
}

[[nodiscard]] bool IsWorldPartyGroup(
    std::span<const std::uint64_t> worldPartyGroupIds,
    std::uint64_t                  groupId)
{
    return std::find(
               worldPartyGroupIds.begin(),
               worldPartyGroupIds.end(),
               groupId) != worldPartyGroupIds.end();
}

[[nodiscard]] bool IsPartyRosterPacketForSequence(
    const protocol::SubPacket& packet,
    std::uint64_t              sequenceId)
{
    std::optional<std::uint16_t> opcode = packet.GameOpcode();
    if (!opcode.has_value() || ReadUInt64(packet, protocol::game::support::kGroupSequenceIdOffset).value_or(0) != sequenceId)
    {
        return false;
    }

    return *opcode == static_cast<std::uint16_t>(protocol::MapServerOpcode::GroupMembersBegin) || *opcode == static_cast<std::uint16_t>(protocol::MapServerOpcode::GroupMembersX08) || *opcode == static_cast<std::uint16_t>(protocol::MapServerOpcode::GroupMembersX16) || *opcode == static_cast<std::uint16_t>(protocol::MapServerOpcode::GroupMembersX32) || *opcode == static_cast<std::uint16_t>(protocol::MapServerOpcode::GroupMembersX64) || *opcode == static_cast<std::uint16_t>(protocol::MapServerOpcode::GroupMembersEnd);
}

} // namespace

std::optional<std::uint64_t> FindPartyGroupHeaderGroupId(
    std::span<const WorldClientPacketSend> sends)
{
    for (const WorldClientPacketSend& send : sends)
    {
        if (!IsPartyGroupHeader(send.packet))
        {
            continue;
        }

        std::optional<std::uint64_t> groupId =
            ReadUInt64(send.packet, protocol::game::support::kGroupHeaderGroupIdOffset);
        if (groupId.has_value())
        {
            return groupId;
        }
    }

    return std::nullopt;
}

std::optional<std::uint64_t> FindPartyGroupHeaderGroupId(
    std::span<const protocol::SubPacket> packets)
{
    for (const protocol::SubPacket& packet : packets)
    {
        if (!IsPartyGroupHeader(packet))
        {
            continue;
        }

        std::optional<std::uint64_t> groupId = ReadUInt64(packet, protocol::game::support::kGroupHeaderGroupIdOffset);
        if (groupId.has_value())
        {
            return groupId;
        }
    }

    return std::nullopt;
}

bool ContainsWorldGroupInitResponse(
    std::span<const WorldClientPacketSend> sends,
    std::uint64_t                          groupId)
{
    for (const WorldClientPacketSend& send : sends)
    {
        std::optional<std::uint16_t> opcode = send.packet.GameOpcode();
        if (opcode.has_value() && *opcode == static_cast<std::uint16_t>(protocol::MapServerOpcode::SynchGroupWorkValues) && ReadUInt64(send.packet, protocol::game::support::kSynchGroupWorkValuesGroupIdOffset).value_or(0) == groupId)
        {
            return true;
        }
    }

    return false;
}

std::size_t RemoveWorldPartyRosterPackets(
    std::vector<protocol::SubPacket>& packets,
    std::span<const std::uint64_t>    worldPartyGroupIds)
{
    if (packets.empty() || worldPartyGroupIds.empty())
    {
        return 0;
    }

    std::vector<protocol::SubPacket> filtered;
    filtered.reserve(packets.size());
    std::size_t   removed           = 0;
    bool          skippingRoster    = false;
    std::uint64_t skippedSequenceId = 0;

    for (protocol::SubPacket& packet : packets)
    {
        if (skippingRoster && IsPartyRosterPacketForSequence(packet, skippedSequenceId))
        {
            ++removed;
            std::optional<std::uint16_t> opcode = packet.GameOpcode();
            if (opcode.has_value() && *opcode == static_cast<std::uint16_t>(
                                                     protocol::MapServerOpcode::GroupMembersEnd))
            {
                skippingRoster    = false;
                skippedSequenceId = 0;
            }

            continue;
        }

        skippingRoster    = false;
        skippedSequenceId = 0;

        std::optional<std::uint64_t> partyGroupId =
            FindPartyGroupHeaderGroupId(std::span<const protocol::SubPacket>(&packet, 1));
        if (partyGroupId.has_value() && IsWorldPartyGroup(worldPartyGroupIds, *partyGroupId))
        {
            ++removed;
            skippingRoster = true;
            skippedSequenceId =
                ReadUInt64(packet, protocol::game::support::kGroupSequenceIdOffset).value_or(0);
            continue;
        }

        filtered.push_back(std::move(packet));
    }

    packets = std::move(filtered);
    return removed;
}

DeferredBackendClientSendResult TakeNextDeferredBackendClientSend(
    DeferredBackendClientResponse& response)
{
    if (response.waitForWorldGroupInit)
    {
        return {
            DeferredBackendClientSendStatus::WaitingForWorldGroupInit,
            std::nullopt,
            false,
            response.waitForWorldGroupInitGroupId
        };
    }

    if (response.nextBackendClientSend >= response.backendClientSends.size())
    {
        if (response.pendingBurstReplies > 0)
        {
            return {
                DeferredBackendClientSendStatus::AwaitingBurst,
                std::nullopt,
                false,
                0
            };
        }

        return {
            DeferredBackendClientSendStatus::Complete,
            std::nullopt,
            false,
            0
        };
    }

    DeferredBackendClientSendResult result;
    result.status = DeferredBackendClientSendStatus::Ready;
    result.packet = response.backendClientSends[response.nextBackendClientSend];
    if (const auto auth = response.authorizedClientSends.find(response.nextBackendClientSend);
        auth != response.authorizedClientSends.end())
    {
        result.authorization = std::move(auth->second);
        response.authorizedClientSends.erase(auth);
    }
    ++response.nextBackendClientSend;

    // Player work groups owned by map bypass world group initialization waiting. Hold only
    // world-owned groups.
    const auto isMapOwnedPlayerWorkGroup =
        [sessionId = response.sessionId](std::uint64_t groupId)
    {
        return (groupId & protocol::game::support::kPlayerWorkGroupFlag) == protocol::game::support::kPlayerWorkGroupFlag && static_cast<std::uint32_t>(groupId & 0xFFFFFFFFULL) == sessionId;
    };

    std::optional<std::uint64_t> partyGroupId =
        FindPartyGroupHeaderGroupId(
            std::span<const protocol::SubPacket>(&*result.packet, 1));
    if (partyGroupId.has_value() && !isMapOwnedPlayerWorkGroup(*partyGroupId) && !HasInitializedWorldGroup(response, *partyGroupId))
    {
        response.pendingWorldGroupInitGroupId = *partyGroupId;
    }

    const std::optional<std::uint16_t> opcode = result.packet->GameOpcode();
    if (response.pendingWorldGroupInitGroupId.has_value() && opcode.has_value() &&
        *opcode == static_cast<std::uint16_t>(protocol::MapServerOpcode::GroupMembersEnd))
    {
        response.waitForWorldGroupInit        = true;
        response.waitForWorldGroupInitGroupId = *response.pendingWorldGroupInitGroupId;
        response.pendingWorldGroupInitGroupId.reset();
        response.waitLogged                 = false;
        result.heldAfterSend                = true;
        result.waitForWorldGroupInitGroupId = response.waitForWorldGroupInitGroupId;
    }

    return result;
}

void MarkInitializedWorldGroup(
    DeferredBackendClientResponse& response,
    std::uint64_t                  groupId)
{
    const auto addMissing = [groupId](std::vector<std::uint64_t>& ids)
    {
        if (std::find(ids.begin(), ids.end(), groupId) == ids.end())
        {
            ids.push_back(groupId);
        }
    };
    addMissing(response.initializedWorldGroupIds);
    addMissing(InitializedWorldGroupsBySession()[response.sessionId]);
}

void ForgetInitializedWorldGroups(std::uint32_t sessionId)
{
    InitializedWorldGroupsBySession().erase(sessionId);
}

bool ReleaseDeferredBackendResponseAfterWorldGroupInit(
    DeferredBackendClientResponse&         response,
    std::span<const WorldClientPacketSend> sends)
{
    if (!response.waitForWorldGroupInit || !ContainsWorldGroupInitResponse(sends, response.waitForWorldGroupInitGroupId))
    {
        return false;
    }

    response.waitForWorldGroupInit = false;
    response.waitLogged            = false;
    MarkInitializedWorldGroup(response, response.waitForWorldGroupInitGroupId);
    return true;
}

bool IsDeferredBackendResponseComplete(
    const DeferredBackendClientResponse& response)
{
    return !response.waitForWorldGroupInit && response.pendingBurstReplies == 0 && response.nextBackendClientSend >= response.backendClientSends.size();
}

bool DecrementPendingBurstReplies(DeferredBackendClientResponse& response)
{
    if (response.pendingBurstReplies == 0)
    {
        return false;
    }

    --response.pendingBurstReplies;
    return true;
}

} // namespace bahamut::world
