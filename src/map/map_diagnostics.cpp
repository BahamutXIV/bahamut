#include "map_diagnostics.h"

#include "lua/lua_runtime.h"
#include "map_runtime_results.h"

#include <sstream>
#include <string>
#include <string_view>
#include <utility>

namespace bahamut::map
{

[[nodiscard]] std::string OneLine(std::string_view value)
{
    std::string result;
    result.reserve(value.size());
    for (char ch : value)
    {
        if (ch == '\r' || ch == '\n' || ch == '\t')
        {
            result.push_back(' ');
        }
        else
        {
            result.push_back(ch);
        }
    }

    return result;
}

[[nodiscard]] std::string_view ToString(MapPacketProcessorError error)
{
    switch (error)
    {
        case MapPacketProcessorError::None:
            return "none";
        case MapPacketProcessorError::InvalidStream:
            return "invalid-stream";
        case MapPacketProcessorError::UnsupportedPacket:
            return "unsupported-packet";
        case MapPacketProcessorError::InvalidPacket:
            return "invalid-packet";
        case MapPacketProcessorError::MissingSession:
            return "missing-session";
        case MapPacketProcessorError::CharacterLoadFailed:
            return "character-load-failed";
        case MapPacketProcessorError::MissingZone:
            return "missing-zone";
        case MapPacketProcessorError::MissingCharacter:
            return "missing-character";
        case MapPacketProcessorError::MissingActor:
            return "missing-actor";
        case MapPacketProcessorError::MissingItemPackage:
            return "missing-item-package";
        case MapPacketProcessorError::AchievementProgressLoadFailed:
            return "achievement-progress-load-failed";
        case MapPacketProcessorError::SupportDeskSaveFailed:
            return "support-desk-save-failed";
        case MapPacketProcessorError::PacketBuildFailed:
            return "packet-build-failed";
    }

    return "unknown";
}

[[nodiscard]] std::string_view ToString(MapLuaRuntimeError error)
{
    switch (error)
    {
        case MapLuaRuntimeError::None:
            return "none";
        case MapLuaRuntimeError::HookFailed:
            return "hook-failed";
        case MapLuaRuntimeError::ActionFailed:
            return "action-failed";
    }

    return "unknown";
}

[[nodiscard]] std::string_view ToString(MapLuaHookKind hook)
{
    switch (hook)
    {
        case MapLuaHookKind::OnBeginLogin:
            return "on-begin-login";
        case MapLuaHookKind::OnLogin:
            return "on-login";
        case MapLuaHookKind::OnZoneIn:
            return "on-zone-in";
        case MapLuaHookKind::OnZoneInComplete:
            return "on-zone-in-complete";
        case MapLuaHookKind::OnClassLevelChanged:
            return "on-class-level-changed";
        case MapLuaHookKind::Quest:
            return "quest";
        case MapLuaHookKind::Actor:
            return "actor";
        case MapLuaHookKind::Director:
            return "director";
        case MapLuaHookKind::Content:
            return "content";
        case MapLuaHookKind::Event:
            return "event";
    }

    return "unknown";
}

[[nodiscard]] static std::string_view ToString(MapSessionAction action)
{
    switch (action)
    {
        case MapSessionAction::None:
            return "None";
        case MapSessionAction::SessionStarted:
            return "SessionStarted";
        case MapSessionAction::PingReceived:
            return "PingReceived";
        case MapSessionAction::Unknown0x02Received:
            return "Unknown0x02Received";
        case MapSessionAction::ChatReceived:
            return "ChatReceived";
        case MapSessionAction::LoginReady:
            return "LoginReady";
        case MapSessionAction::ZoneInComplete:
            return "ZoneInComplete";
        case MapSessionAction::ZoneInStageReported:
            return "ZoneInStageReported";
        case MapSessionAction::PositionUpdated:
            return "PositionUpdated";
        case MapSessionAction::PositionRejected:
            return "PositionRejected";
        case MapSessionAction::TargetSet:
            return "TargetSet";
        case MapSessionAction::TargetLocked:
            return "TargetLocked";
        case MapSessionAction::Unknown0xCEReceived:
            return "Unknown0xCEReceived";
        case MapSessionAction::CountdownRequested:
            return "CountdownRequested";
        case MapSessionAction::EventStarted:
            return "EventStarted";
        case MapSessionAction::EventStartIgnored:
            return "EventStartIgnored";
        case MapSessionAction::EventUpdated:
            return "EventUpdated";
        case MapSessionAction::PushAdmissionRequested:
            return "PushAdmissionRequested";
        case MapSessionAction::EventEndRequested:
            return "EventEndRequested";
        case MapSessionAction::CommandAdmissionRequested:
            return "CommandAdmissionRequested";
        case MapSessionAction::EventKickRefused:
            return "EventKickRefused";
        case MapSessionAction::ActorWorkUpdated:
            return "ActorWorkUpdated";
        case MapSessionAction::GroupWorkUpdate:
            return "GroupWorkUpdate";
        case MapSessionAction::AchievementRateRequested:
            return "AchievementRateRequested";
        case MapSessionAction::StartRecruitingRequested:
            return "StartRecruitingRequested";
        case MapSessionAction::EndRecruitingRequested:
            return "EndRecruitingRequested";
        case MapSessionAction::RecruiterStateRequested:
            return "RecruiterStateRequested";
        case MapSessionAction::RecruitingAcceptedReceived:
            return "RecruitingAcceptedReceived";
        case MapSessionAction::RecruitmentSearchRequested:
            return "RecruitmentSearchRequested";
        case MapSessionAction::RecruitmentDetailsRequested:
            return "RecruitmentDetailsRequested";
        case MapSessionAction::AddBlacklistRequested:
            return "AddBlacklistRequested";
        case MapSessionAction::RemoveBlacklistRequested:
            return "RemoveBlacklistRequested";
        case MapSessionAction::BlacklistRequested:
            return "BlacklistRequested";
        case MapSessionAction::AddFriendlistRequested:
            return "AddFriendlistRequested";
        case MapSessionAction::RemoveFriendlistRequested:
            return "RemoveFriendlistRequested";
        case MapSessionAction::FriendlistRequested:
            return "FriendlistRequested";
        case MapSessionAction::FriendStatusRequested:
            return "FriendStatusRequested";
        case MapSessionAction::PlayerSearchProfileUpdated:
            return "PlayerSearchProfileUpdated";
        case MapSessionAction::PlayerSearchRequested:
            return "PlayerSearchRequested";
        case MapSessionAction::ItemSearchRequested:
            return "ItemSearchRequested";
        case MapSessionAction::FaqListRequested:
            return "FaqListRequested";
        case MapSessionAction::FaqBodyRequested:
            return "FaqBodyRequested";
        case MapSessionAction::GMTicketIssuesRequested:
            return "GMTicketIssuesRequested";
        case MapSessionAction::StartGMTicketRequested:
            return "StartGMTicketRequested";
        case MapSessionAction::GMTicketRequested:
            return "GMTicketRequested";
        case MapSessionAction::GMSupportTicketReceived:
            return "GMSupportTicketReceived";
        case MapSessionAction::EndGMTicketRequested:
            return "EndGMTicketRequested";
        case MapSessionAction::SendItemPackage:
            return "SendItemPackage";
        case MapSessionAction::SendSessionEndConfirm:
            return "SendSessionEndConfirm";
        case MapSessionAction::PartySynced:
            return "PartySynced";
        case MapSessionAction::UnknownClientPacketIgnored:
            return "UnknownClientPacketIgnored";
    }

    return "Unknown";
}

[[nodiscard]] std::string ActionSummary(
    std::span<const MapPacketProcessorEvent> events)
{
    if (events.empty())
    {
        return "none";
    }

    std::ostringstream output;
    for (std::size_t index = 0; index < events.size(); ++index)
    {
        if (index != 0)
        {
            output << ',';
        }

        output << ToString(events[index].action);
    }

    return output.str();
}

} // namespace bahamut::map
