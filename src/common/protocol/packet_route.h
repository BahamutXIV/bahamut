#pragma once

#include "protocol/sub_packet.h"

namespace bahamut::protocol
{

enum class LobbyClientPacketKind
{
    Unknown,
    GetCharacters,
    SelectCharacter,
    SessionAcknowledgement,
    CharacterModify
};

enum class WorldClientPacketKind
{
    Unknown,
    SessionId,
    SessionReady,
    Ping,
    Login,
    Tell,
    PartyChat,
    GroupWorkUpdate,
    ForwardToMap
};

enum class MapClientPacketKind
{
    Unknown,
    Ping,
    Unknown0x02,
    Chat,
    Login,
    ZoneInComplete,
    PositionUpdate,
    LockTarget,
    SetTarget,
    Unknown0xCE,
    CountdownRequest,
    EventStart,
    EventUpdate,
    ActorWorkUpdate,
    ItemPackageRequest,
    GroupWorkUpdate,
    AchievementRateRequest,
    SetPlayerTitle,
    StartRecruitingRequest,
    EndRecruitingRequest,
    RecruiterStateRequest,
    RecruitingAccepted,
    RecruitmentSearchRequest,
    RecruitmentDetailsRequest,
    AddBlacklist,
    RemoveBlacklist,
    BlacklistRequest,
    AddFriendlist,
    RemoveFriendlist,
    FriendlistRequest,
    FriendStatusRequest,
    FaqListRequest,
    FaqBodyRequest,
    GMTicketIssuesRequest,
    StartGMTicketRequest,
    GMTicketRequest,
    GMSupportTicket,
    EndGMTicketRequest,
    PlayerSearchProfile,
    PlayerSearchRequest
};

[[nodiscard]] LobbyClientPacketKind ClassifyLobbyClientPacket(const SubPacket& subPacket);
[[nodiscard]] WorldClientPacketKind ClassifyWorldClientPacket(const SubPacket& subPacket);
[[nodiscard]] MapClientPacketKind   ClassifyMapClientPacket(const SubPacket& subPacket);

} // namespace bahamut::protocol
