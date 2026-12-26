#pragma once

#include <cstdint>
#include <string_view>

namespace bahamut::map
{

inline constexpr std::uint32_t kInvalidActorId = 0xC0000000U;

// The world routes a login by destination_zone_id and re-reads it for a
// repeated session-ID frame of a live session, so a save made while the session is
// still running never names the content return zone there. Only the save
// that ends the session routes the next login to the return point.
enum class PositionSaveRouting : std::uint8_t
{
    Live,
    SessionEnd,
};

enum class PlayerLifeState
{
    Normal,
    KO
};

[[nodiscard]] inline constexpr std::string_view ToString(PlayerLifeState state) noexcept
{
    switch (state)
    {
        case PlayerLifeState::Normal:
            return "Normal";
        case PlayerLifeState::KO:
            return "KO";
    }
    return "";
}

enum class MapSessionError
{
    None,
    InvalidPacket,
    InvalidAirshipContext,
    MissingSession,
    CharacterLoadFailed,
    MissingZone,
    MissingCharacter,
    MissingActor,
    MissingItemPackage,
    AchievementProgressLoadFailed,
    SupportDeskSaveFailed,
    PacketBuildFailed
};

enum class MapSessionAction
{
    None,
    SessionStarted,
    PingReceived,
    Unknown0x02Received,
    ChatReceived,
    LoginReady,
    ZoneInComplete,
    ZoneInStageReported,
    PositionUpdated,
    PositionRejected,
    TargetSet,
    TargetLocked,
    Unknown0xCEReceived,
    CountdownRequested,
    EventStarted,
    EventStartIgnored,
    EventUpdated,
    EventKickRefused,
    PushAdmissionRequested,
    EventEndRequested,
    CommandAdmissionRequested,
    ActorWorkUpdated,
    GroupWorkUpdate,
    AchievementRateRequested,
    PlayerTitleRequested,
    StartRecruitingRequested,
    EndRecruitingRequested,
    RecruiterStateRequested,
    RecruitingAcceptedReceived,
    RecruitmentSearchRequested,
    RecruitmentDetailsRequested,
    AddBlacklistRequested,
    RemoveBlacklistRequested,
    BlacklistRequested,
    AddFriendlistRequested,
    RemoveFriendlistRequested,
    FriendlistRequested,
    FriendStatusRequested,
    PlayerSearchProfileUpdated,
    PlayerSearchRequested,
    ItemSearchRequested,
    FaqListRequested,
    FaqBodyRequested,
    GMTicketIssuesRequested,
    StartGMTicketRequested,
    GMTicketRequested,
    GMSupportTicketReceived,
    EndGMTicketRequested,
    SendItemPackage,
    SendSessionEndConfirm,
    PartySynced,
    UnknownClientPacketIgnored
};

enum class MapRuntimeIntent
{
    OnBeginLogin,
    DoLoginZoneIn,
    OnLogin,
    DoTransferZoneIn,
    DoContentTransferZoneIn,
    OnEventStarted,
    OnEventUpdate,
    OnKickRefused,
    OnPushAdmission,
    OnEventEndRequested,
    SendGroupInit
};

enum class MapPersistenceBoundary
{
    None,
    Logout,
    ZoneTransfer
};

} // namespace bahamut::map
