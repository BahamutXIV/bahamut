#include "map_runtime.h"
#include "map_runtime_internal.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/s2c/0x0003_send_message.h"

#include "map_runtime_social.h"
#include "protocol/game/s2c/0x01c9_blacklist_added.h"
#include "protocol/game/s2c/0x01ca_blacklist_removed.h"
#include "protocol/game/s2c/0x01cb_send_blacklist.h"
#include "protocol/game/s2c/0x01cc_friendlist_added.h"
#include "protocol/game/s2c/0x01cd_friendlist_removed.h"
#include "protocol/game/s2c/0x01ce_send_friendlist.h"
#include "protocol/game/s2c/0x01cf_friend_status.h"
#include "protocol/game/s2c/game_message_variants.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace bahamut::map
{

EventRuntimeResult MapRuntimeSocial::BlacklistAdded(
    std::uint32_t    sessionId,
    std::uint32_t    actorId,
    bool             isSuccess,
    std::string_view nameToAdd)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildBlacklistAddedPacket(actorId, isSuccess, nameToAdd);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntimeSocial::BlacklistRemoved(
    std::uint32_t    sessionId,
    std::uint32_t    actorId,
    bool             isSuccess,
    std::string_view nameToRemove)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildBlacklistRemovedPacket(actorId, isSuccess, nameToRemove);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntimeSocial::SendBlacklist(
    std::uint32_t                sessionId,
    std::uint32_t                actorId,
    std::span<const std::string> blacklistedNames,
    std::size_t                  offset)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSendBlacklistPacket(actorId, blacklistedNames, offset);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntimeSocial::FriendlistAdded(
    std::uint32_t    sessionId,
    std::uint32_t    actorId,
    bool             isSuccess,
    std::uint64_t    friendId,
    bool             isOnline,
    std::string_view nameToAdd)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildFriendlistAddedPacket(
            actorId,
            isSuccess,
            friendId,
            isOnline,
            nameToAdd);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntimeSocial::FriendlistRemoved(
    std::uint32_t    sessionId,
    std::uint32_t    actorId,
    bool             isSuccess,
    std::string_view nameToRemove)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildFriendlistRemovedPacket(actorId, isSuccess, nameToRemove);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntimeSocial::SendFriendlist(
    std::uint32_t                                   sessionId,
    std::uint32_t                                   actorId,
    std::span<const protocol::map::FriendlistEntry> friends,
    std::size_t                                     offset)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSendFriendlistPacket(actorId, friends, offset);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntimeSocial::FriendStatus(
    std::uint32_t                                     sessionId,
    std::uint32_t                                     actorId,
    std::span<const protocol::map::FriendStatusEntry> friendStatuses)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildFriendStatusPacket(actorId, friendStatuses);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

bool MapRuntime::ApplyPlayerChatDispatch(
    MapRuntimeResult&              result,
    const MapPacketProcessorEvent& event)
{
    if (event.action != MapSessionAction::ChatReceived)
    {
        return true;
    }

    MapSession* session = sessions_.GetSession(event.sessionId);
    if (session == nullptr || !session->character.has_value() ||
        session->lastChatWasCommand || !session->lastChatNeedsBroadcast)
    {
        return true;
    }

    const std::uint32_t messageType = session->lastChatLogType;
    if (messageType != protocol::map::kMessageTypeSay &&
        messageType != protocol::map::kMessageTypeShout &&
        messageType != protocol::map::kMessageTypeCustomEmote)
    {
        return true;
    }

    const CharacterCore&               character = *session->character;
    std::optional<protocol::SubPacket> message =
        protocol::map::BuildSendMessagePacket(
            character.id,
            messageType,
            character.name,
            session->lastChatMessage);
    if (!message.has_value())
    {
        result.error = MapRuntimeError::PacketBuildFailed;
        return false;
    }

    // Custom emotes carry as far as Say, a CALIBRATION radius.
    const std::optional<CharacterPosition> sourcePosition =
        messageType == protocol::map::kMessageTypeShout
            ? std::nullopt
            : std::optional<CharacterPosition>(character.position);
    BroadcastToZone(
        character.EffectiveZoneId(),
        { std::move(*message) },
        event.sessionId,
        sourcePosition,
        SessionBroadcastScope(*session));
    return true;
}

bool MapRuntimeSocial::ApplyLuaBroadcastGameMessage(
    MapRuntimeResult&             result,
    const MapLuaRuntimeStatus&    status,
    const MapLuaRuntimeAction&    action,
    std::span<const std::uint8_t> encodedLuaParams)
{
    const MapSession* session = runtime_.sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character.has_value())
    {
        SetLuaActionFailure(result, status, "missing game message broadcaster");
        return false;
    }

    const CharacterCore&               character = *session->character;
    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildGameMessageWithActorPacket(
            kWorldMasterActorId,
            action.actorId != 0 ? action.actorId : character.id,
            action.textOwnerActorId,
            action.textId,
            action.log,
            encodedLuaParams);
    if (!packet.has_value())
    {
        result.error = MapRuntimeError::PacketBuildFailed;
        return false;
    }

    runtime_.BroadcastToZone(
        character.EffectiveZoneId(),
        { std::move(*packet) },
        status.sessionId,
        character.position,
        runtime_.SessionBroadcastScope(*session));
    return true;
}

MapRuntimeResult MapRuntimeSocial::ProcessSocialPresenceResult(const bahamut::ipc::SocialPresenceResult& message)
{
    return runtime_.RunPacketResult(WrapSessionPlan(message.sessionId, runtime_.sessions_.ApplySocialPresenceResult(message)), message.sessionId);
}

} // namespace bahamut::map
