#include "protocol/packet_route.h"

#include "protocol/opcodes.h"

namespace bahamut::protocol
{

LobbyClientPacketKind ClassifyLobbyClientPacket(const SubPacket& subPacket)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value())
    {
        return LobbyClientPacketKind::Unknown;
    }

    switch (*opcode)
    {
        case static_cast<std::uint16_t>(LobbyOpcode::GetCharacters):
            return LobbyClientPacketKind::GetCharacters;
        case static_cast<std::uint16_t>(LobbyOpcode::SelectCharacter):
            return LobbyClientPacketKind::SelectCharacter;
        case static_cast<std::uint16_t>(LobbyOpcode::Session):
            return LobbyClientPacketKind::SessionAcknowledgement;
        case static_cast<std::uint16_t>(LobbyOpcode::CharacterModify):
            return LobbyClientPacketKind::CharacterModify;
        default:
            return LobbyClientPacketKind::Unknown;
    }
}

WorldClientPacketKind ClassifyWorldClientPacket(const SubPacket& subPacket)
{
    if (subPacket.header.type == static_cast<std::uint16_t>(ClientSubPacketType::SessionId))
    {
        return WorldClientPacketKind::SessionId;
    }

    if (subPacket.header.type == static_cast<std::uint16_t>(ClientSubPacketType::WorldSessionReady))
    {
        return WorldClientPacketKind::SessionReady;
    }

    if (subPacket.header.type == static_cast<std::uint16_t>(ClientSubPacketType::WorldPing))
    {
        return WorldClientPacketKind::Ping;
    }

    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value())
    {
        return WorldClientPacketKind::Unknown;
    }

    switch (*opcode)
    {
        case static_cast<std::uint16_t>(WorldClientOpcode::Login):
            return WorldClientPacketKind::Login;
        case static_cast<std::uint16_t>(WorldClientOpcode::Tell):
            return WorldClientPacketKind::Tell;
        case static_cast<std::uint16_t>(WorldClientOpcode::PartyChat):
            return WorldClientPacketKind::PartyChat;
        case static_cast<std::uint16_t>(MapClientOpcode::GroupWorkUpdate):
            return WorldClientPacketKind::GroupWorkUpdate;
        default:
            if (*opcode >= kReservedBackendOpcodeFloor)
            {
                return WorldClientPacketKind::Unknown;
            }

            return WorldClientPacketKind::ForwardToMap;
    }
}

MapClientPacketKind ClassifyMapClientPacket(const SubPacket& subPacket)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value())
    {
        return MapClientPacketKind::Unknown;
    }

    switch (*opcode)
    {
        case static_cast<std::uint16_t>(MapClientOpcode::Ping):
            return MapClientPacketKind::Ping;
        case static_cast<std::uint16_t>(MapClientOpcode::Unknown0x02):
            return MapClientPacketKind::Unknown0x02;
        case static_cast<std::uint16_t>(MapClientOpcode::Chat):
            return MapClientPacketKind::Chat;
        case static_cast<std::uint16_t>(MapClientOpcode::Login):
            return MapClientPacketKind::Login;
        case static_cast<std::uint16_t>(MapClientOpcode::ZoneInComplete):
            return MapClientPacketKind::ZoneInComplete;
        case static_cast<std::uint16_t>(MapClientOpcode::PositionUpdate):
            return MapClientPacketKind::PositionUpdate;
        case static_cast<std::uint16_t>(MapClientOpcode::LockTarget):
            return MapClientPacketKind::LockTarget;
        case static_cast<std::uint16_t>(MapClientOpcode::SetTarget):
            return MapClientPacketKind::SetTarget;
        case static_cast<std::uint16_t>(MapClientOpcode::Unknown0xCE):
            return MapClientPacketKind::Unknown0xCE;
        case static_cast<std::uint16_t>(MapClientOpcode::CountdownRequest):
            return MapClientPacketKind::CountdownRequest;
        case static_cast<std::uint16_t>(MapClientOpcode::EventStart):
            return MapClientPacketKind::EventStart;
        case static_cast<std::uint16_t>(MapClientOpcode::EventUpdate):
            return MapClientPacketKind::EventUpdate;
        case static_cast<std::uint16_t>(MapClientOpcode::ActorWorkUpdate):
            return MapClientPacketKind::ActorWorkUpdate;
        case static_cast<std::uint16_t>(MapClientOpcode::ItemPackageRequest):
            return MapClientPacketKind::ItemPackageRequest;
        case static_cast<std::uint16_t>(MapClientOpcode::GroupWorkUpdate):
            return MapClientPacketKind::GroupWorkUpdate;
        case static_cast<std::uint16_t>(MapClientOpcode::SetPlayerTitle):
            return MapClientPacketKind::SetPlayerTitle;
        case static_cast<std::uint16_t>(MapClientOpcode::AchievementRateRequest):
            return MapClientPacketKind::AchievementRateRequest;
        case static_cast<std::uint16_t>(MapClientOpcode::StartRecruitingRequest):
            return MapClientPacketKind::StartRecruitingRequest;
        case static_cast<std::uint16_t>(MapClientOpcode::EndRecruitingRequest):
            return MapClientPacketKind::EndRecruitingRequest;
        case static_cast<std::uint16_t>(MapClientOpcode::RecruiterStateRequest):
            return MapClientPacketKind::RecruiterStateRequest;
        case static_cast<std::uint16_t>(MapClientOpcode::RecruitingAccepted):
            return MapClientPacketKind::RecruitingAccepted;
        case static_cast<std::uint16_t>(MapClientOpcode::RecruitmentSearchRequest):
            return MapClientPacketKind::RecruitmentSearchRequest;
        case static_cast<std::uint16_t>(MapClientOpcode::RecruitmentDetailsRequest):
            return MapClientPacketKind::RecruitmentDetailsRequest;
        case static_cast<std::uint16_t>(MapClientOpcode::AddBlacklist):
            return MapClientPacketKind::AddBlacklist;
        case static_cast<std::uint16_t>(MapClientOpcode::RemoveBlacklist):
            return MapClientPacketKind::RemoveBlacklist;
        case static_cast<std::uint16_t>(MapClientOpcode::BlacklistRequest):
            return MapClientPacketKind::BlacklistRequest;
        case static_cast<std::uint16_t>(MapClientOpcode::AddFriendlist):
            return MapClientPacketKind::AddFriendlist;
        case static_cast<std::uint16_t>(MapClientOpcode::RemoveFriendlist):
            return MapClientPacketKind::RemoveFriendlist;
        case static_cast<std::uint16_t>(MapClientOpcode::FriendlistRequest):
            return MapClientPacketKind::FriendlistRequest;
        case static_cast<std::uint16_t>(MapClientOpcode::FriendStatusRequest):
            return MapClientPacketKind::FriendStatusRequest;
        case static_cast<std::uint16_t>(MapClientOpcode::FaqListRequest):
            return MapClientPacketKind::FaqListRequest;
        case static_cast<std::uint16_t>(MapClientOpcode::FaqBodyRequest):
            return MapClientPacketKind::FaqBodyRequest;
        case static_cast<std::uint16_t>(MapClientOpcode::GMTicketIssuesRequest):
            return MapClientPacketKind::GMTicketIssuesRequest;
        case static_cast<std::uint16_t>(MapClientOpcode::StartGMTicketRequest):
            return MapClientPacketKind::StartGMTicketRequest;
        case static_cast<std::uint16_t>(MapClientOpcode::GMTicketRequest):
            return MapClientPacketKind::GMTicketRequest;
        case static_cast<std::uint16_t>(MapClientOpcode::GMSupportTicket):
            return MapClientPacketKind::GMSupportTicket;
        case static_cast<std::uint16_t>(MapClientOpcode::EndGMTicketRequest):
            return MapClientPacketKind::EndGMTicketRequest;
        case static_cast<std::uint16_t>(MapClientOpcode::PlayerSearchProfile):
            return MapClientPacketKind::PlayerSearchProfile;
        case static_cast<std::uint16_t>(MapClientOpcode::PlayerSearchRequest):
            return MapClientPacketKind::PlayerSearchRequest;
        default:
            return MapClientPacketKind::Unknown;
    }
}

} // namespace bahamut::protocol
