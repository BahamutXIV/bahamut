#pragma once

#include <cstdint>

namespace bahamut::protocol
{

enum class ConnectionType : std::uint16_t
{
    Unknown = 0,
    Zone    = 1,
    Chat    = 2
};

enum class ClientSubPacketType : std::uint16_t
{
    SessionId         = 0x0001,
    WorldHandshake    = 0x0002,
    GameMessage       = 0x0003,
    WorldSessionReady = 0x0007,
    WorldPing         = 0x0008
};

enum class LobbyOpcode : std::uint16_t
{
    Error                  = 0x0002,
    GetCharacters          = 0x0003,
    SelectCharacter        = 0x0004,
    Session                = 0x0005,
    CharacterModify        = 0x000B,
    AccountList            = 0x000C,
    CharacterList          = 0x000D,
    CharaCreator           = 0x000E,
    SelectCharacterConfirm = 0x000F,
    WorldList              = 0x0015,
    ImportList             = 0x0016,
    RetainerList           = 0x0017
};

enum class WorldClientOpcode : std::uint16_t
{
    Login     = 0x0006,
    Tell      = 0x00C8,
    PartyChat = 0x00C9
};

enum class WorldServerOpcode : std::uint16_t
{
    SelectedGroupChat = 0x00C9,
    TellUndelivered   = 0x00CA
};

enum class MapClientOpcode : std::uint16_t
{
    Ping                      = 0x0001,
    Unknown0x02               = 0x0002,
    Chat                      = 0x0003,
    Login                     = 0x0006,
    ZoneInComplete            = 0x0007,
    PositionUpdate            = 0x00CA,
    LockTarget                = 0x00CC,
    SetTarget                 = 0x00CD,
    Unknown0xCE               = 0x00CE,
    CountdownRequest          = 0x00CF,
    EventStart                = 0x012D,
    EventUpdate               = 0x012E,
    ActorWorkUpdate           = 0x012F,
    ItemPackageRequest        = 0x0131,
    GroupWorkUpdate           = 0x0133,
    SetPlayerTitle            = 0x0134,
    AchievementRateRequest    = 0x0135,
    StartRecruitingRequest    = 0x01C3,
    EndRecruitingRequest      = 0x01C4,
    RecruiterStateRequest     = 0x01C5,
    RecruitingAccepted        = 0x01C6,
    RecruitmentSearchRequest  = 0x01C7,
    RecruitmentDetailsRequest = 0x01C8,
    AddBlacklist              = 0x01C9,
    RemoveBlacklist           = 0x01CA,
    BlacklistRequest          = 0x01CB,
    AddFriendlist             = 0x01CC,
    RemoveFriendlist          = 0x01CD,
    FriendlistRequest         = 0x01CE,
    FriendStatusRequest       = 0x01CF,
    FaqListRequest            = 0x01D0,
    FaqBodyRequest            = 0x01D1,
    GMTicketIssuesRequest     = 0x01D2,
    StartGMTicketRequest      = 0x01D3,
    GMTicketRequest           = 0x01D4,
    GMSupportTicket           = 0x01D5,
    EndGMTicketRequest        = 0x01D6,
    ItemSearchRetainerRequest = 0x01D7,
    ItemSearchListRequest     = 0x01D8,
    ItemSearchPriceRequest    = 0x01D9,
    ItemSearchHistoryRequest  = 0x01DA,
    PlayerSearchProfile       = 0x01DC,
    PlayerSearchRequest       = 0x01DD,
    ItemSearchPurchaseRequest = 0x01DE,
    ItemSearchTextRequest     = 0x01DF
};

enum class MapServerOpcode : std::uint16_t
{
    Pong                 = 0x0001,
    Unknown0x02          = 0x0002,
    SendMessage          = 0x0003,
    SetMap               = 0x0005,
    MassDeleteActorStart = 0x0006,
    DeleteAllActors      = 0x0007,
    MassDeleteActorX11   = 0x0008,
    MassDeleteActorX16   = 0x0009,
    MassDeleteActorX32   = 0x000A,
    MassDeleteActorX64   = 0x000B,
    SetMusic             = 0x000C,
    SetWeather           = 0x000D,
    Logout               = 0x000E,
    Unknown0xF           = 0x000F,
    SetDalamud           = 0x0010,
    Quit                 = 0x0011,
    AddActor             = 0x00CA,
    RemoveActor          = 0x00CB,
    ActorInstantiate     = 0x00CC,
    SetActorPosition     = 0x00CE,
    MoveActorToPosition  = 0x00CF,
    SetActorSpeed        = 0x00D0,
    // Animated head turn and look at. The client's SetTargetTime is 0x0138.
    SetActorTargetAnimated  = 0x00D3,
    SetActorAppearance      = 0x00D6,
    Unknown0xD7             = 0x00D7,
    SetActorBGProperties    = 0x00D8,
    PlayBGAnimation         = 0x00D9,
    Unknown0xDA             = 0x00DA,
    SetActorTarget          = 0x00DB,
    ResetHead               = 0x00DE,
    Unknown0xE1             = 0x00E1,
    SetActorQuestGraphic    = 0x00E3,
    SetSheathedWeaponHidden = 0x00E4,
    StartCountdown          = 0x00E5,
    // Unknown0xE2: per-actor state-transition / event-gate, sub-size 40,
    // pcap-observed. Client CharaElement case 0xE2 reads a sub-code at +0x10
    // (0x15/0x16 -> actor vtable[41]/[42], else a state-transition log) and sets
    // Gate flag +0xbc (structs BCS-Y-0632/0664).
    Unknown0xE2           = 0x00E2,
    SetTalkEventCondition = 0x012E,
    // client receiver: KickClientOrderEventReceiver
    KickEvent = 0x012F,
    // client receiver: StartServerOrderEventFunctionReceiver
    RunEventFunction = 0x0130,
    // client receiver: EndClientOrderEventReceiver
    EndEvent     = 0x0131,
    Unknown0x132 = 0x0132,
    // client receiver: UserDataReceiver
    UserData       = 0x0133,
    SetActorState  = 0x0134,
    SetEventStatus = 0x0136,
    // client receiver: SyncMemoryReceiver
    SetActorProperty = 0x0137,
    CommandResultX01 = 0x0139,
    CommandResultX10 = 0x013A,
    CommandResultX18 = 0x013B,
    CommandResultX00 = 0x013C,
    // client receiver: SetDisplayNameReceiver
    SetDisplayName = 0x013D,
    DeleteGroup    = 0x0143,
    // client receiver: ChangeActorSubStatModeBorderReceiver
    SetActorSubStat = 0x0144,
    // client receiver: ChangeActorExtraStatReceiver
    SetActorIcon                = 0x0145,
    InventorySetBegin           = 0x0146,
    InventorySetEnd             = 0x0147,
    InventoryListX01            = 0x0148,
    InventoryListX08            = 0x0149,
    InventoryListX16            = 0x014A,
    InventoryListX32            = 0x014B,
    InventoryListX64            = 0x014C,
    LinkedItemListX01           = 0x014D,
    LinkedItemListX08           = 0x014E,
    LinkedItemListX16           = 0x014F,
    LinkedItemListX32           = 0x0150,
    LinkedItemListX64           = 0x0151,
    InventoryRemoveX01          = 0x0152,
    InventoryRemoveX08          = 0x0153,
    InventoryRemoveX16          = 0x0154,
    InventoryRemoveX32          = 0x0155,
    InventoryRemoveX64          = 0x0156,
    GameMessageWithActor1       = 0x0157,
    GameMessageWithActor2       = 0x0158,
    GameMessageWithActor3       = 0x0159,
    GameMessageWithActor4       = 0x015A,
    GameMessageWithActor5       = 0x015B,
    GameMessageCustomSender1    = 0x015C,
    GameMessageCustomSender2    = 0x015D,
    GameMessageCustomSender3    = 0x015E,
    GameMessageCustomSender4    = 0x015F,
    GameMessageCustomSender5    = 0x0160,
    GameMessageDisplayIdSender1 = 0x0161,
    GameMessageDisplayIdSender2 = 0x0162,
    GameMessageDisplayIdSender3 = 0x0163,
    GameMessageDisplayIdSender4 = 0x0164,
    GameMessageDisplayIdSender5 = 0x0165,
    // Client receiver: SendLogReceiver. SetCommandEventConditionReceiver is 1.23b dead code.
    GameMessageWithoutActor1            = 0x0166,
    GameMessageWithoutActor2            = 0x0167,
    GameMessageWithoutActor3            = 0x0168,
    GameMessageWithoutActor4            = 0x0169,
    GameMessageWithoutActor5            = 0x016A,
    SetNoticeEventCondition             = 0x016B,
    SetEmoteEventCondition              = 0x016C,
    InventoryBeginChange                = 0x016D,
    InventoryEndChange                  = 0x016E,
    SetPushEventConditionWithCircle     = 0x016F,
    SetPushEventConditionWithFan        = 0x0170,
    SetPushEventConditionWithTriggerBox = 0x0175,
    SetActorStatus                      = 0x0177,
    // client receiver: ChangeActorSubStatStatusReceiver
    SetActorStatusAll        = 0x0179,
    SynchGroupWorkValues     = 0x017A,
    ChangeShadowActorFlag    = 0x017B,
    GroupHeader              = 0x017C,
    GroupMembersBegin        = 0x017D,
    GroupMembersEnd          = 0x017E,
    GroupMembersX08          = 0x017F,
    GroupMembersX16          = 0x0180,
    GroupMembersX32          = 0x0181,
    GroupMembersX64          = 0x0182,
    ContentMembersX08        = 0x0183,
    ContentMembersX16        = 0x0184,
    ContentMembersX32        = 0x0185,
    ContentMembersX64        = 0x0186,
    SetOccupancyGroup        = 0x0187,
    CreateNamedGroup         = 0x0188,
    CreateNamedGroupMultiple = 0x0189,
    Unknown0x18A             = 0x018A,
    SetGroupLayoutId         = 0x018B,
    PartyMapMarkerUpdate     = 0x018D,
    SetRetainerStar          = 0x018E,
    Unknown0x18F             = 0x018F,
    Unknown0x190             = 0x0190,
    Unknown0x191             = 0x0191,
    // client receiver: AddictLoginTimeKindReceiver
    SendAddictionLimitMessage = 0x0192,
    // SetControlState: sub-ops 0x00-0x16, including the cutscene movement-control
    // gate (0x14 stop / 0x15 start, pcap-observed) and the Return recast (0x12).
    SetControlState = 0x0193,
    // client receiver: GrandCompanyReceiver
    SetGrandCompany = 0x0194,
    // SetEnmityIndicator: per-mob enmity / enmity UI indicator, pcap-observed
    // in combat. 8-byte body (u32 target + u16 amount) lands in the client
    // NpcBase enmity fields.
    SetEnmityIndicator  = 0x0195,
    SetSpecialEventWork = 0x0196,
    ChocoboGrade        = 0x0197,
    // client receiver: ChocoboReceiver
    SetChocoboName           = 0x0198,
    SetHasChocobo            = 0x0199,
    SetCompletedAchievements = 0x019A,
    SetLatestAchievements    = 0x019B,
    // client receiver: AchievementPointReceiver
    SetAchievementPoints = 0x019C,
    // client receiver: AchievementTitleReceiver
    SetPlayerTitle = 0x019D,
    // client receiver: AchievementIdReceiver
    AchievementEarned        = 0x019E,
    AchievementAchievedCount = 0x019F,
    // client receiver: GoobbueReceiver
    SetCurrentMountGoobbue = 0x01A0,
    VehicleGrade           = 0x01A1,
    SetCutsceneBook        = 0x01A3,
    // client receiver: JobChangeReceiver
    SetCurrentJob = 0x01A4,
    // client receiver: EntrustItemReceiver
    SetPlayerItemStorage        = 0x01A5,
    SetPlayerDream              = 0x01A7,
    StartRecruitingResponse     = 0x01C3,
    EndRecruitment              = 0x01C4,
    RecruiterState              = 0x01C5,
    RecruitmentAcceptanceAnswer = 0x01C6,
    RecruitmentSearchResults    = 0x01C7,
    CurrentRecruitmentDetails   = 0x01C8,
    BlacklistAdded              = 0x01C9,
    BlacklistRemoved            = 0x01CA,
    SendBlacklist               = 0x01CB,
    FriendlistAdded             = 0x01CC,
    FriendlistRemoved           = 0x01CD,
    SendFriendlist              = 0x01CE,
    FriendStatus                = 0x01CF,
    FaqListResponse             = 0x01D0,
    FaqBodyResponse             = 0x01D1,
    IssueListResponse           = 0x01D2,
    StartGMTicket               = 0x01D3,
    GMTicket                    = 0x01D4,
    GMTicketSentResponse        = 0x01D5,
    EndGMTicket                 = 0x01D6,
    ItemSearchResultsBegin      = 0x01D7,
    ItemSearchResultsBody       = 0x01D8,
    ItemSearchResultsEnd        = 0x01D9,
    RetainerResultEnd           = 0x01DA,
    RetainerResultBody          = 0x01DB,
    RetainerResultUpdate        = 0x01DC,
    RetainerSearchHistory       = 0x01DD,
    PlayerSearchInfoResult      = 0x01DF,
    PlayerSearchCommentResult   = 0x01E0,
    ItemSearchClose             = 0x01E1
};

// Opcodes at or above this value are reserved for the world<->map backend
// and must never be accepted from a client socket.
inline constexpr std::uint16_t kReservedBackendOpcodeFloor = 0x1000;

} // namespace bahamut::protocol
