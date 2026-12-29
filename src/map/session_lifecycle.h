#pragma once

#include "approach_doors.h"

#include "battle/battle_displacement.h"
#include "data/enums/status_effect.h"
#include "ipc/ipc_envelope.h"

#include "social/character_social.h"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "actor/actor_event_conditions.h"
#include "actor/character_persistence.h"
#include "actor/player_speed_profile.h"
#include "actor/quest_state.h"
#include "actor/script/script_actor_spawn.h"
#include "actor/status_effect_container.h"
#include "battle/battle_command_state_machine.h"
#include "battle/battle_entity.h"
#include "battle/experience_points.h"
#include "content/content_state.h"
#include "crafting/synthesis_session.h"
#include "db/database.h"
#include "director/director_state.h"
#include "fishing/fishing_session.h"
#include "gathering/gathering_session.h"
#include "gathering/node_selection.h"
#include "guildleve_journal.h"
#include "inventory/armoire.h"
#include "ipc_structs.h"
#include "lua/lua_command.h"
#include "protocol/game/c2s/0x01dc_player_search_profile.h"
#include "protocol/sub_packet.h"
#include "retainer_meeting.h"
#include "session/activity_state.h"
#include "session/event_state.h"
#include "session/medicine_types.h"
#include "session/session_persistence.h"
#include "session/session_types.h"
#include "session/social_state.h"
#include "session/trade_state.h"
#include "session/travel_state.h"
#include "transports/airship.h"
#include "transports/ferry.h"
#include "zone/zone_registry.h"

namespace bahamut::map
{

struct RetainerTransferTransaction;

// Bound repeated player searches to one start per second per session.
inline constexpr std::chrono::milliseconds kPlayerSearchCooldown{ 1000 };
// A search World never answers stops blocking new searches after this long.
inline constexpr std::chrono::milliseconds kPlayerSearchPendingTimeout{ 10000 };

[[nodiscard]] std::vector<std::string_view> SplitCommandTokens(std::string_view text);

[[nodiscard]] bool EqualsIgnoreCaseAscii(std::string_view lhs, std::string_view rhs);

[[nodiscard]] bool AppendCommandEcho(
    std::uint32_t                     actorId,
    std::uint32_t                     messageType,
    std::string_view                  sender,
    std::string_view                  text,
    std::vector<protocol::SubPacket>& out);

struct MapSession : public BattleEntity
{
    bahamut::ipc::IpcScope ipcScope;
    // Unclaimed caravan results last for this session, including public-area returns.
    std::optional<MapCaravanResult>        pendingCaravanResult;
    std::optional<MapLinkshellOperation>   pendingLinkshellOperation;
    std::optional<MapSynthesisTransaction> synthesisTransaction;
    std::uint32_t                          sessionId = 0;
    // Monotonic map-owned identity for this session registration; never
    // persisted or exposed to Lua.
    std::uint64_t registrationGeneration = 0;
    // World registration correlation is independent of the local Map identity.
    std::uint64_t                        worldRegistrationGeneration = 0;
    bahamut::ipc::AdmissionStatus        admissionStatus;
    bahamut::ipc::AdmissionStatus        incomingSourceAdmissionStatus;
    bahamut::ipc::ZoneRequestId          incomingZoneRequestId{};
    bahamut::ipc::AirshipTransferContext incomingZoneRequestContext{};
    bool                                 incomingZoneRequestUnknown         = false;
    bool                                 incomingZoneAdmissionSucceeded     = false;
    bool                                 incomingZoneAdmissionReloadPending = false;
    // Fresh Pending reload keeps the original admission identity through settlement.
    std::optional<bahamut::ipc::AdmissionStatus> freshAirshipReloadStatus;
    bool                                         isLogin                   = false;
    bool                                         needsZoneIn               = false;
    bool                                         loginReady                = false;
    bool                                         loginResourcesInitialized = false;
    bool                                         zoneInComplete            = false;
    bool                                         updatesLocked             = true;
    std::uint32_t                                zoneId                    = 0;
    // Zone the session left last after its first arrival, 0 until then. A
    // transfer straight back into it takes the wipe-and-reload recipe.
    std::uint32_t                previousZoneId = 0;
    std::uint32_t                languageCode   = 1;
    std::optional<std::uint32_t> playTimeLastUpdateSeconds;
    std::uint32_t                lastClientPingTime     = 0;
    std::uint32_t                lastUnknown0x02Unknown = 0;
    std::uint64_t                lastChatUnknown        = 0;
    float                        lastChatX              = 0.000F;
    float                        lastChatY              = 0.000F;
    float                        lastChatZ              = 0.000F;
    float                        lastChatRotation       = 0.000F;
    std::uint32_t                lastChatLogType        = 0;
    std::string                  lastChatMessage;
    bool                         lastChatWasCommand = false;
    // A packet stream may contain multiple GM commands.
    std::vector<std::string> pendingGmCommands;
    bool                     lastChatNeedsBroadcast = false;
    std::size_t              chatCount              = 0;
    PlayerSpeedProfile       speedProfile;
    float                    speedMultiplier          = 1.0F;
    std::uint32_t            zoneInCompleteTimestamp  = 0;
    std::int32_t             zoneInArrivalValue       = 0;
    std::size_t              instanceClearCount       = 0;
    std::size_t              instanceUpdateCount      = 0;
    bool                     lastInstanceUpdateForced = false;
    std::size_t              updatesUnlockCount       = 0;
    std::size_t              beginLoginLuaCallCount   = 0;
    std::uint32_t            lastBeginLoginLuaZoneId  = 0;
    std::size_t              loginLuaCallCount        = 0;
    std::uint32_t            lastLoginLuaZoneId       = 0;
    std::size_t              zoneInLuaCallCount       = 0;
    std::uint32_t            lastZoneInLuaZoneId      = 0;
    // Counts real zone-in dispatches even when no Lua hook runs.
    std::size_t   zoneInArrivalCount      = 0;
    std::uint64_t positionUpdateTimestamp = 0;
    std::uint16_t moveState               = 0;
    std::uint32_t currentTarget           = kInvalidActorId;
    std::uint32_t attackTarget            = 0xE0000000U;
    bool          isAutoAttackEnabled     = false;
    // Set once the facing-away refusal was sent; cleared by the next swing in front.
    bool                               autoAttackFacingRefused = false;
    std::uint32_t                      currentLockedTarget     = kInvalidActorId;
    std::uint32_t                      lockTargetOtherVal      = 0;
    std::size_t                        unknown0xCECount        = 0;
    std::string                        lastUnknown0xCEScene;
    std::optional<MapSceneNotice>      lastSceneNotice;
    std::optional<AirshipSceneReceipt> airshipScene;
    std::uint8_t                       countdownLength   = 0;
    std::uint64_t                      countdownSyncTime = 0;
    std::string                        countdownText;
    std::uint32_t                      currentEventTriggerActor         = 0;
    std::uint32_t                      currentEventOwner                = 0;
    std::uint64_t                      materiaConversionEventGeneration = 0;
    std::uint64_t                      resourceMedicineEventGeneration  = 0;
    std::uint64_t                      allSaintsWakeEventGeneration     = 0;
    std::uint64_t                      resourceMedicineRecastUntil      = 0;
    std::uint64_t                      tonicMedicineRecastUntil         = 0;
    std::uint32_t                      currentEventServerCodes          = 0;
    std::uint32_t                      currentEventUnknown              = 0;
    std::uint8_t                       currentEventType                 = 0;
    std::string                        currentEventName;
    // The push start last asked to be admitted.
    std::uint32_t             pushAdmissionOwner = 0;
    std::string               pushAdmissionName;
    std::vector<std::uint8_t> currentEventLuaParams;
    // The event the client last asked the server to end.
    std::uint32_t endRequestOwner = 0;
    std::uint8_t  endRequestType  = 0;
    std::string   endRequestName;
    // The kick the client last refused, until the runtime handles it.
    std::optional<std::uint8_t> refusedKickKind;
    std::string                 refusedKickName;
    // Packets that must precede the event's next client function request.
    std::vector<protocol::SubPacket> leadingEventSends;
    // Maps recorded director ids to destination-zone ids.
    std::unordered_map<std::uint32_t, std::uint32_t> directorActorIdAliases;
    // Per-command readiness is separate from the global command window.
    std::unordered_map<std::uint16_t, std::uint64_t> battleCommandReadyAt;
    // Foreground slot: client-event waits only. A fresh client event may start
    // while it is empty.
    std::optional<MapEventCoroutineWait>  eventCoroutineWait;
    std::optional<bahamut::ipc::IpcScope> eventCoroutineScope;
    // Background slot: signal and time waits, which outlive an unrelated client
    // event so a duty waiter survives a talk.
    std::optional<MapEventCoroutineWait>  backgroundCoroutineWait;
    std::optional<bahamut::ipc::IpcScope> backgroundCoroutineScope;
    // Timed slot: one time wait of a coroutine other than the signal waiter in
    // the background slot, such as a command's wait(1) strike pacing during a
    // duty. It is promoted into the background slot when that slot empties.
    std::optional<MapEventCoroutineWait>  timedCoroutineWait;
    std::optional<bahamut::ipc::IpcScope> timedCoroutineScope;
    // Signals received while parked on another wait are delivered after that wait resumes.
    std::vector<std::string>                pendingLuaSignals;
    std::optional<MapTradeTransactionState> activeTradeTransaction;
    std::uint32_t                           lastEventUpdateTriggerActor = 0;
    std::uint32_t                           lastEventUpdateServerCodes  = 0;
    std::uint32_t                           lastEventUpdateKind         = 0;
    std::uint32_t                           lastEventUpdateUnknown2     = 0;
    std::uint8_t                            lastEventUpdateType         = 0;
    std::vector<std::uint8_t>               lastEventUpdateLuaParams;
    // Owning event of lastEventUpdateLuaParams: resume paths that carry no new
    // params would otherwise serve a prior event's client result.
    std::uint32_t lastEventUpdateEventOwner = 0;
    std::string   lastEventUpdateEventName;
    std::uint32_t nextDirectorId       = 0;
    std::uint32_t loginDirectorActorId = 0;
    // The bed-logout scene chosen for this login; 0 sends the default notice.
    std::uint8_t  loginDreamCode          = 0;
    std::uint64_t nextContentGroupId      = kFirstContentGroupId;
    std::uint64_t currentContentGroupId   = 0;
    std::uint32_t lastSeamlessBoundaryId  = 0;
    std::size_t   seamlessZoneChangeCount = 0;
    std::uint32_t lastZoneLineId          = 0;
    std::size_t   zoneLineCrossCount      = 0;
    // Set while this session shares another session's content area.
    std::optional<MapContentParticipation> contentParticipation;
    // Resolve the owner's current roster for each Lua dispatch, fenced by registration.
    std::function<const MapContentAreaState*()> guildleveParticipationView;
    // Gathering source bindings retain each participant's attempt identity.
    std::vector<MapContentActorState> guildleveGatherSources;
    // A disconnected registration retains its map-local reservation.
    bool          guildleveSessionSuspended         = false;
    bool          guildleveAdmissionReserved        = false;
    bool          guildleveAdmissionOwnsRun         = false;
    std::uint64_t guildleveContinuationGeneration   = 0;
    std::uint64_t guildleveContinuationArrivalCount = 0;
    std::uint64_t guildleveContinuationCoroutineId  = 0;
    bool          guildleveContinuationDispatch     = false;
    // Set by the World link-dead notice; cleared when the link recovers.
    bool isLinkDead = false;
    // Away bit last published in the 0x0145 word; lets a profile update send only on change.
    bool nameplateAway = false;
    // Self sign id shown by party members' nameplates.
    std::uint32_t targetSign = 0;
    // Zero keeps the zone-in dispatch recipe's own 0x00E2 value.
    std::uint32_t nextZoneChangeState = 0;
    // A trust: a player character with no game client, driven by the server.
    bool isClientless = false;
    // Session id of the leader a trust belongs to; zero for real players.
    std::uint32_t clientlessLeaderSessionId = 0U;
    // Spawn clock of a trust (SpawnTrust's nowMillis).
    std::uint64_t clientlessSpawnedAtMillis = 0U;
    // Viewer session ids that were sent their party roster after this trust became visible to them.
    std::vector<std::uint32_t> clientlessRosterAnnouncedTo;
    // Visibility-clock time before which no viewer may know this trust; spaces a leader's trusts
    // one stagger apart even when summoned long after the viewers' zone-in.
    std::uint64_t clientlessVisibleNotBeforeMillis = 0U;
    // Visibility-clock time of this client's ZoneInComplete; zero from a zone-in until it is
    // acknowledged. Trusts become visible to this viewer only a delay after it.
    std::uint64_t zoneInCompleteAtMillis = 0U;
    // Class, level and job the class-level poll last saw (main skill, its level, current job);
    // empty from a zone-in until the poll records it, which fires nothing.
    std::optional<std::array<std::uint16_t, 3>> observedClassLevel;
    // Set while a zone-in bundle awaits the client's ZoneInComplete.
    std::optional<MapZoneInPendingState> pendingZoneIn;
    // Cleared whenever a real zone-in wipes the client's actor table.
    std::vector<std::uint32_t> streamedActorIds;

    // Transient DOL command state is scoped to this live map session. It is
    // cleared on zone changes and cannot award inventory after session loss.
    struct PendingGatheringSource
    {
        std::uint32_t actorId   = 0;
        std::uint16_t commandId = 0;
    };

    std::optional<PendingGatheringSource>          pendingLandGatheringSource;
    std::optional<PendingGatheringSource>          pendingFishingSource;
    std::optional<gathering::LandGatheringSession> activeLandGatheringSession;
    std::optional<CharacterPosition>               activeLandGatheringStartPosition;
    std::optional<fishing::FishingSession>         activeFishingSession;
    std::uint32_t                                  activeFishingPoolId  = 0;
    std::uint32_t                                  activeFishingPointId = 0;
    std::uint32_t                                  activeFishingAreaId  = 0;
    std::uint32_t                                  activeFishingZoneId  = 0;
    fishing::FishingMode                           activeFishingMode    = fishing::FishingMode::Rod;
    std::uint8_t                                   activeFishingDepth   = 5;

    struct FishingBaitSelection
    {
        std::uint32_t itemId           = 0;
        std::uint64_t serverItemId     = 0;
        std::uint16_t inventorySlot    = 0;
        std::uint8_t  quality          = 1;
        double        biteBonus        = 0.0;
        double        weightMultiplier = 1.0;
        double        lureLossChance   = 0.0;
    };

    std::optional<FishingBaitSelection> activeFishingBait;
    std::uint32_t                       nextDolSessionSequence = 1;

    struct DepletedGatheringPoint
    {
        std::uint32_t zoneId  = 0;
        std::uint32_t pointId = 0;
    };

    // A Quarry or Harvest point partly worked by this player.
    struct SecondaryGatheringAttempts
    {
        std::uint32_t zoneId    = 0;
        std::uint32_t pointId   = 0;
        int           remaining = 0;
    };

    // Applied depletion blocks admission immediately; final output waits for completion.
    struct PendingGatheringNodeCompletion
    {
        std::uint64_t                      sessionId  = 0;
        std::uint32_t                      zoneId     = 0;
        std::uint32_t                      pointId    = 0;
        std::uint32_t                      actorId    = 0;
        std::uint32_t                      eventOwner = 0;
        std::optional<protocol::SubPacket> removePacket;
    };

    std::vector<PendingGatheringNodeCompletion> pendingGatheringNodeCompletions;

    // Normal zone selections survive class changes and connected-session zoning.
    gathering::NormalNodeSelector           normalGatheringNodes;
    gathering::TruthNodeSelector            truthGatheringNodes;
    bool                                    pendingTruthRevealOutput = false;
    std::vector<DepletedGatheringPoint>     depletedGatheringPoints;
    std::vector<SecondaryGatheringAttempts> secondaryGatheringAttempts;
    std::vector<std::uint32_t>              streamedTruthGatheringActorIds;
    // Peer player actors this client has spawned; cleared with streamedActorIds.
    std::vector<std::uint32_t> knownPlayerActorIds;
    // Set when a state change can flip an offer's eligibility; consumed once at
    // the end of the request so the re-run never nests inside an action drain.
    bool pendingActorSpawnHookRefresh = false;
    // Set when the active class or its level changes: owned-quest ENpc rows
    // gate their push and icon on it, and only a full derive re-arms them.
    bool pendingQuestEnpcRefresh = false;
    // Same-zone moves have no zone-in acknowledgement, so samples nearer the
    // source are stale until one nearer the destination or the window ends.
    std::optional<MapSessionPendingReposition> pendingReposition;
    // Character fields a cross-map zone request replaced. A WorldError restores
    // them; a local zone-in or the session end discards them.
    std::optional<MapPendingZoneTransferOrigin> pendingZoneTransferOrigin;
    bahamut::ipc::ZoneRequestId                 pendingZoneRequestId{};
    std::optional<bahamut::ipc::WorldError>     pendingZoneRequestResult;
    // Last periodic party marker send and the roster it carried.
    std::uint64_t              partyMapMarkerSentMillis = 0;
    std::vector<std::uint32_t> partyMapMarkerMembers;

    // Discontinuous moves reset the previous sample used by swept boundary checks.
    bool                                seamlessHasLastSample = false;
    float                               seamlessLastSampleX   = 0.000F;
    float                               seamlessLastSampleZ   = 0.000F;
    std::optional<MapPartyState>        currentParty;
    std::optional<MapConfirmationOffer> pendingRaiseOffer;
    std::optional<MapConfirmationOffer> pendingWarpOffer;
    // Distinct variations reject answers to replaced offers, including another sender's.
    std::uint32_t nextRaiseOfferVariation = 0U;
    std::uint32_t nextWarpOfferVariation  = 0U;
    // Ordinal zero reproduces the solo player-work id before the first projection.
    std::uint32_t                      partyCompositionOrdinal = 0;
    std::vector<MapActorModifierState> actorModifiers;
    // Keyed by raw effect id; one status instance per id.
    std::map<std::uint32_t, MapStatusModifierRecord> statusModifierRecords;
    std::uint32_t                                    nextContentAreaId                      = 0;
    std::uint64_t                                    nextContentActorRegistrationGeneration = 1;
    std::uint64_t                                    nextContentAreaRegistrationGeneration  = 1;
    std::uint64_t                                    nextDirectorRegistrationGeneration     = 1;
    std::vector<MapDirectorState>                    directors;
    std::vector<MapContentGroupState>                contentGroups;
    std::vector<MapContentAreaState>                 contentAreas;
    std::uint32_t                                    lastActorWorkUpdateActor = 0;
    std::string                                      lastActorWorkUpdateName;
    // Bit window of the last bitfield work-sync request, narrowed to the window
    // the reply actually echoed when one was built.
    bool          lastActorWorkUpdateIsBitfield = false;
    std::uint16_t lastActorWorkUpdateBitFrom    = 0;
    std::uint16_t lastActorWorkUpdateBitTo      = 0;
    std::uint8_t  charaExperienceStep           = 0;
    std::size_t   charaExperiencePosition       = 0;
    // Runtime-only level-growth state for the currently active class.
    std::uint32_t                               bonusPointBudget   = 0;
    std::uint32_t                               bonusPointCap      = 0;
    std::uint64_t                               lastCreatedGroupId = 0;
    ExperienceChainState                        experienceChain;
    std::string                                 lastCreatedGroupWorkString;
    std::uint32_t                               lastAchievementRateId = 0;
    std::string                                 lastBlacklistName;
    std::size_t                                 lastBlacklistResponseCount = 0;
    std::vector<std::string>                    blacklistNames;
    std::string                                 lastFriendlistName;
    std::size_t                                 lastFriendlistResponseCount     = 0;
    std::size_t                                 lastFriendStatusResponseCount   = 0;
    std::uint32_t                               lastFaqListLanguageCode         = 0;
    std::uint32_t                               lastFaqListUnknown              = 0;
    std::size_t                                 lastFaqListResponseCount        = 0;
    std::uint32_t                               lastFaqBodyIndex                = 0;
    std::uint32_t                               lastFaqBodyLanguageCode         = 0;
    std::size_t                                 lastFaqBodyResponseLength       = 0;
    std::uint32_t                               lastGmTicketIssuesLanguageCode  = 0;
    std::size_t                                 lastIssueListResponseCount      = 0;
    bool                                        lastStartGmTicketFlag           = false;
    std::size_t                                 startGmTicketRequestCount       = 0;
    std::size_t                                 gmTicketRequestCount            = 0;
    std::size_t                                 lastGmTicketTitleLength         = 0;
    std::size_t                                 lastGmTicketBodyLength          = 0;
    std::uint32_t                               lastGmSupportTicketLanguageCode = 0;
    std::uint32_t                               lastGmSupportTicketIssueIndex   = 0;
    std::string                                 lastGmSupportTicketTitle;
    std::string                                 lastGmSupportTicketBody;
    bool                                        lastGmTicketSentResponseFlag = false;
    std::size_t                                 gmSupportTicketCount         = 0;
    bool                                        lastEndGmTicketFlag          = false;
    std::size_t                                 endGmTicketRequestCount      = 0;
    std::optional<RetainerMeetingRetainerState> currentSpawnedRetainer;
    std::optional<RetainerMeetingGroupState>    currentRetainerMeetingGroup;
    bool                                        sentRetainerSpawn = false;
    // The item of the last retainer search, 0 before one.
    std::uint32_t retainerSearchItemId = 0;
    // A retainer transfer whose save reply was lost. It holds the session's
    // inventory until the stored rows decide it; only ReconcileRetainerTransfer
    // releases that hold.
    std::shared_ptr<RetainerTransferTransaction> pendingRetainerTransfer;
    std::uint32_t                                pendingRetainerTransferActorId = 0;
    // Empty until the Armoire set is loaded and again after a lost save reply, so the
    // next open reads the rows; projection is refused meanwhile.
    std::optional<ArmoireState> savedArmoire;
    // True while an Armoire load or save is in flight.
    bool                            armoireHold = false;
    std::vector<MapFriendlistEntry> friendlistEntries;
    bool                            friendlistLoaded = false;
    bool                            blacklistLoaded  = false;
    std::vector<social::Entry>      blacklistEntries;
    std::uint64_t                   nextFriendPresenceRequestId = 1;
    // MapSession owns this profile; map transfer clears it until the client resends 0x01DC.
    protocol::map::PlayerSearchProfile                          searchProfile;
    std::chrono::steady_clock::time_point                       nextPlayerSearchAllowedAt{};
    std::uint64_t                                               pendingPlayerSearchRequestId = 0;
    bahamut::ipc::IpcScope                                      pendingPlayerSearchScope;
    std::chrono::steady_clock::time_point                       pendingPlayerSearchStartedAt{};
    std::uint32_t                                               nextPlayerSearchToken = 1;
    std::unordered_map<std::uint64_t, MapFriendPresenceRequest> pendingFriendPresence;
    std::optional<CharacterCore>                                character;
    std::map<std::string, std::uint32_t>                        localVars;
    std::unordered_map<std::uint32_t, Quest>                    activeQuests;
    std::vector<protocol::SubPacket>                            pendingClientSends;

    // A same-batch mirror (ApplyQuestIncCounterMirrorCommand) applies a
    // counter's delta to the CharVar immediately, ahead of the saved
    // QuestIncCounter action; this records that the delta already landed so
    // the saved apply persists rather than re-adding it.
    struct PendingQuestCounterMirror
    {
        std::uint32_t questId      = 0;
        std::uint8_t  counterIndex = 0;
        std::int32_t  amount       = 0;
    };

    std::vector<PendingQuestCounterMirror> pendingCounterMirrors;

    // ENpc re-derivation deferred until this session's action batch settles.
    // Per-session so a nested cross-session batch (GM send, seamless move)
    // never derives one player's markers against another.
    LuaCommandQueue deferredQuestEnpcCommands;
    // Nesting depth of this session's active Lua action batches; only the
    // outermost settles the deferred derive above.
    int                       luaEnpcBatchDepth = 0;
    StatusEffectContainer     statusEffects;
    BattleCommandStateMachine activeBattleCommand;
    // Position a magic cast is held to, keyed by its start time.
    std::uint64_t                castAnchorStartedAt = 0;
    double                       castAnchorX         = 0.0;
    double                       castAnchorY         = 0.0;
    double                       castAnchorZ         = 0.0;
    std::optional<std::uint64_t> castWaitingForStopSince;
    // Natural recovery ramp step. Moving, acting or being hit between ticks
    // restarts it.
    std::uint8_t naturalRecoveryStep        = 0;
    bool         naturalRecoveryMoved       = false;
    bool         naturalRecoveryInterrupted = false;
    // Clock of the 3 s damage-over-time pulse, kept apart from natural recovery.
    std::optional<std::uint64_t> lastDotPulseMillis;
    // Server-side combo state. Lua memory remains as fallback; the dispatcher
    // sets isCombo from this record.
    std::uint32_t   lastBattleCommandId   = 0;
    std::uint64_t   lastBattleCommandAtMs = 0;
    PlayerLifeState playerState           = PlayerLifeState::Normal;
    std::uint32_t   deathTimerMs          = 0;
    std::uint64_t   koLastTickMs          = 0;
    // Field battle music: whether the region battle track is playing in
    // battleMusicZoneId, and when the field track is due once no claimed mob
    // fights this player any more.
    bool          battleMusicPlaying = false;
    std::uint32_t battleMusicZoneId  = 0;
    std::uint64_t fieldMusicDueMs    = 0;
    // Explicit presentation remains above seasonal public-zone inputs.
    std::uint32_t                presentationZoneId = 0;
    std::optional<std::uint16_t> contentWeather;
    std::optional<std::uint16_t> personalWeather;
    std::optional<std::uint16_t> contentMusic;
    std::optional<std::uint16_t> personalMusic;
    // When each charaWork.battleTemp.timingCommandFlag expires; zero while
    // clear. Index 0 miss, 1 evade, 2 parry, 3 block.
    std::array<std::uint64_t, 4> timingCommandExpiresAtMs{};

    std::uint64_t RegisterContentActor(MapContentActorState& actor) noexcept
    {
        if (actor.registrationGeneration == 0)
        {
            actor.registrationGeneration = nextContentActorRegistrationGeneration++;
        }
        return actor.registrationGeneration;
    }

    std::uint64_t RegisterContentArea(MapContentAreaState& area) noexcept
    {
        if (area.registrationGeneration == 0)
        {
            area.registrationGeneration = nextContentAreaRegistrationGeneration++;
        }
        return area.registrationGeneration;
    }

    std::uint64_t RegisterDirector(MapDirectorState& director) noexcept
    {
        if (director.registrationGeneration == 0)
        {
            director.registrationGeneration = nextDirectorRegistrationGeneration++;
        }
        return director.registrationGeneration;
    }

    // A title save failure sets this hold; only RecoverPlayerTitleSelection clears it.
    bool playerTitleSelectionHeld = false;

    // Only affected normal user vars are reconciled after uncertain save.
    // This hold never releases native inventory/receipt authority.
    bool                     genericVarsUnknown = false;
    std::vector<std::string> unknownGenericVarNames;
    bool                     normalLootInventoryUnknown        = false;
    bool                     materiaConversionInventoryUnknown = false;
    bool                     materiaConversionSaving           = false;
    bool                     resourceMedicineSaving            = false;
    bool                     resourceMedicineInventoryUnknown  = false;
    bool                     tonicMedicineRaisePending         = false;
    // A KO'd Return stays dead through the zone change so the get-up plays at the
    // home point; the revive runs once the client has loaded (returnReviveAtMs).
    // guildleveTrackerRefreshAtMs times the loaded client's tracker redraw, zero when none is due.
    bool                       returnRevivePending                     = false;
    std::uint64_t              returnReviveAtMs                        = 0;
    std::uint64_t              guildleveTrackerRefreshAtMs             = 0;
    std::uint64_t              raiseCommandLockUntilMs                 = 0U;
    bool                       tonicMedicineSaving                     = false;
    bool                       friendlyProtectMedicinePending          = false;
    bool                       friendlyProtectMedicineSaving           = false;
    std::uint32_t              friendlyProtectMedicineStatusId         = static_cast<std::uint32_t>(bahamut::StatusEffect::Protect);
    bool                       resourceMedicineShellInventoryPending   = false;
    bool                       resourceMedicineCleanseInventoryPending = false;
    bool                       cleanseMedicinePending                  = false;
    bool                       cleanseMedicineSaving                   = false;
    std::vector<std::uint32_t> cleanseMedicineStatusIds;
    bool                       bazaarPurchaseSaving = false;
    // A Bazaar save whose reply was lost or whose publication was not built;
    // reload republishes the changed packages the Bazaar-aware way.
    bool bazaarListingResync          = false;
    bool synthesisReloadPending       = false;
    bool guildleveRewardReloadPending = false;
    bool guildleveRewardSaving        = false;
    bool guildleveInteractionSaving   = false;
    bool guildleveTerminalSaving      = false;

    // The class active at an attempt's first completion save, which every retry pays.
    struct GuildleveExpClass
    {
        std::uint16_t guildleveId  = 0;
        std::uint16_t attemptCount = 0;
        ClassId       classId      = kNoClassId;
    } guildleveExpClass;

    // A quest settlement whose save went unanswered; the saved quest rows decide it.
    std::optional<QuestOutcomeReload> questOutcomeReload;
    // Set while a settlement or coupled acceptance transaction runs.
    bool questOutcomeSaving            = false;
    bool allSaintsWakeInventorySaving  = false;
    bool allSaintsWakeInventoryUnknown = false;
    // This transient reentrancy guard is logical synchronization state; the
    // resolver observes a const session while its acceptance transaction runs.
    mutable bool localGuildleveSaving = false;
    // Fresh admission reloads inventory and support after an uncertain facility save.
    bool foodReloadPending             = false;
    bool foodUseSaving                 = false;
    bool craftingFacilityReloadPending = false;
    bool craftingFacilitySaving        = false;
    bool guildleveItemReloadPending    = false;
    // Retried item receipts run this tick. Reset by the content tick.
    std::uint32_t guildleveReceiptsThisTick = 0;
    bool          guildleveGatherSaving     = false;

    struct PendingGuildleveGatherAction
    {
        GuildleveGatherActionUpdate update;
        std::uint32_t               areaId           = 0;
        std::uint32_t               masterId         = 0;
        std::uint64_t               areaGeneration   = 0;
        std::uint64_t               masterGeneration = 0;
        std::uint64_t               sourceGeneration = 0;
    };

    std::optional<PendingGuildleveGatherAction> pendingGuildleveGatherAction;

    struct PendingGuildleveHelperGather
    {
        gathering::StepToken step;
        std::uint16_t        guildleveId     = 0;
        std::uint16_t        attemptCount    = 0;
        std::uint8_t         aimSlot         = 0;
        std::uint32_t        observedTimeUtc = 0;
        bool                 settled         = false;
    };

    std::optional<PendingGuildleveHelperGather> pendingGuildleveHelperGather;

    // A Lua failure could not end the client event while a save was in flight;
    // the tick closes it once the save clears.
    struct PendingLuaFailureClose
    {
        std::uint32_t owner = 0;
        std::uint8_t  type  = 0;
        std::string   name;
        std::uint8_t  teardownSelector = 0;
    };

    std::optional<PendingLuaFailureClose> pendingLuaFailureClose;
    // Set when EndCurrentEvent refuses because a save is in flight.
    bool endEventRefusedBySave = false;
    // Script error chunks logged this session, held at the log limit.
    std::uint32_t clientScriptErrorChunks = 0;

    AirshipInventoryStatus            airshipInventoryStatus = AirshipInventoryStatus::Current;
    std::optional<AirshipBooking>     airshipBooking;
    std::optional<AirshipTransaction> pendingAirshipTransaction;
    std::optional<MapAirshipTravel>   airshipTravel;
    bool                              airshipPendingHeld = false;

    // The paid booking owes a move to the dock; its scene waits for that arrival's zone-in.
    struct AirshipBoarding
    {
        AirshipOperationId bookingId;
        bool               moving = false;
    };

    std::optional<AirshipBoarding> airshipBoarding;
    // The dock animation phase this session last saw; -1 until the first tick observes it.
    std::int64_t airshipDockPhase = -1;

    // The ferry crossing, if any. A relog at sea derives it from the schedule again.
    std::optional<FerryVoyage> ferryVoyage;
    // The ferry visual phase this session last saw, or -1 until the first tick observes it.
    // The ship-port, route-land-out and route-land-in windows last replayed, or -1 until primed.
    std::array<std::int64_t, 3> ferryVisualPhase{ -1, -1, -1 };
    // The approach doors streamed to this client and what it was last told about each.
    std::vector<ApproachDoorMark> approachDoorMarks;
    // Counts successful in-zone moves, so the ferry can tell one it did not order.
    std::size_t sameZoneMoveCount = 0;
    // The zone-in count the ferry last examined. A different count is a new zone-in to consider.
    std::size_t ferrySeenZoneIn = static_cast<std::size_t>(-1);

    [[nodiscard]] std::uint32_t ActorId() const noexcept override
    {
        return character.has_value() ? character->id : 0U;
    }

    [[nodiscard]] std::uint32_t Hp() const noexcept override
    {
        return character.has_value() ? character->parameters.hp : 0U;
    }

    [[nodiscard]] std::uint32_t HpMax() const noexcept override
    {
        return character.has_value() ? character->parameters.hpMax : 0U;
    }

    // Modifier 114 held against the player's own actor id; scripted losses
    // (the combat tutorial, the man0u1 coliseum) pin the player at 1 HP.
    [[nodiscard]] bool HasMinimumHpLock() const noexcept
    {
        if (!character.has_value())
        {
            return false;
        }
        for (const MapActorModifierState& modifier : actorModifiers)
        {
            if (modifier.actorId == character->id &&
                modifier.modifierId == kMinimumHpLockModifierId && modifier.value != 0)
            {
                return true;
            }
        }
        return false;
    }

    void SetHp(std::uint32_t hp) noexcept override
    {
        if (tonicMedicineRaisePending)
        {
            return;
        }
        if (character.has_value())
        {
            // Every hp write clamps into [floor, hpMax]. Fresh characters
            // carry the creation row's 1900-over-1000 hp, so the first combat
            // write must snap into range or the client-visible bar never
            // moves. hpMax == 0 skips the ceiling for fixtures that leave it
            // unset.
            const std::uint16_t hpMax   = character->parameters.hpMax;
            std::uint32_t       clamped = (hpMax > 0U && hp > hpMax) ? hpMax : hp;
            if (clamped == 0U && HasMinimumHpLock())
            {
                clamped = 1U;
            }
            character->parameters.hp = static_cast<std::uint16_t>(clamped);
        }
    }

    [[nodiscard]] BattleCommandStateMachine& BattleCommands() noexcept override
    {
        return activeBattleCommand;
    }

    [[nodiscard]] const BattleCommandStateMachine& BattleCommands() const noexcept override
    {
        return activeBattleCommand;
    }

    [[nodiscard]] StatusEffectContainer& StatusEffects() noexcept override
    {
        return statusEffects;
    }

    [[nodiscard]] const StatusEffectContainer& StatusEffects() const noexcept override
    {
        return statusEffects;
    }

    [[nodiscard]] bool IsKO() const noexcept override
    {
        return playerState == PlayerLifeState::KO;
    }
};

using MapSessionEndCallback = std::function<void(MapSession&)>;

// Moves the session's character to a zone and records the zone it leaves. A
// same-zone move (a private-area flip) keeps the recorded previous zone, and
// repeating the same move is a no-op, so the zone-in and its save action can
// both call this. Moves before the session's first arrival has been dispatched
// record nothing: a login's saved zone was never shown to this client.
inline void MoveCharacterToZone(MapSession& session, const std::uint32_t destinationZoneId)
{
    if (!session.character.has_value())
    {
        return;
    }

    const std::uint32_t currentZoneId = session.character->currentZoneId;
    if (currentZoneId != 0 && currentZoneId != destinationZoneId && session.zoneInArrivalCount > 0)
    {
        session.previousZoneId = currentZoneId;
    }

    session.character->currentZoneId = destinationZoneId;
}

// Discipline of War or Magic, the classes a content party admits.
[[nodiscard]] bool IsCombatDisciplineClass(ClassId classId) noexcept;

enum class ContentEntrantCheck
{
    Ready,
    MissingCharacter,
    NotInParty,
    LinkDead,
    OtherZone,
    OutOfRange,
    InPrivateArea,
    InContent,
    Zoning,
    InEvent,
    NotAlive,
    WrongClass,
    Mounted,
    Busy
};

[[nodiscard]] std::string_view ToString(ContentEntrantCheck check) noexcept;

// Whether a party member may enter its leader's content area. The member must
// stand in the leader's party, in the parent zone and the public area, idle,
// alive and on a combat class, or a gathering class for Fieldcraft admission.
// A center with no value skips the range check;
// an admitted member's own participation link does not count against it.
[[nodiscard]] ContentEntrantCheck EvaluateContentEntrant(
    const MapSession&                       member,
    std::uint64_t                           partyGroupId,
    std::uint32_t                           parentZoneId,
    const std::optional<CharacterPosition>& center,
    double                                  radiusYalms,
    bool                                    admitted       = false,
    bool                                    allowGathering = false);

void                       HydrateActiveQuestsFromCharacter(MapSession& session);
[[nodiscard]] Quest*       FindQuestById(MapSession& session, std::uint32_t questId);
[[nodiscard]] const Quest* FindQuestById(const MapSession& session, std::uint32_t questId);

// True while the character holds the quest as an in-progress scenario row. Reads the
// persisted rows, which exist before the activeQuests cache is hydrated.
[[nodiscard]] bool SessionHoldsScenarioQuest(const MapSession& session, std::uint32_t questId);

// True while the character holds at least one of the quests.
[[nodiscard]] bool SessionHoldsAnyScenarioQuest(const MapSession& session, std::span<const std::uint32_t> questIds);

// True while the session holds a live content area that declared noTrusts.
[[nodiscard]] bool SessionInNoTrustContent(const MapSession& session);

// Resolves instance actors by unique id when their runtime actor id is spawn-order dependent.

[[nodiscard]] const MapContentActorState* FindContentActorByUniqueId(
    const MapSession& session,
    std::string_view  uniqueId);

[[nodiscard]] bool IsPlayerSearchBlockedBy(MapSession& owner, std::uint32_t targetId, std::string_view targetName);

// A context-free End is authorized only for a session without travel context;
// otherwise the request must carry exactly the session's travel context.
[[nodiscard]] bool IsAirshipSessionEndAuthorized(const MapSession& session, const bahamut::ipc::SessionEnd& message);

class MapSessionContainer;
struct MapSessionPlan;
[[nodiscard]] MapSessionPlan                   ApplySetPlayerTitleRequest(MapSessionContainer& sessions, const protocol::SubPacket& subPacket);
[[nodiscard]] std::vector<protocol::SubPacket> RecoverHeldPlayerTitleSelection(MapSession& session);

// Guildleves and solo content lock recruitment until the player exits.
[[nodiscard]] bool IsRecruitmentContentRestricted(const MapSessionContainer& sessions, std::uint32_t sessionId);

// Packed 0x0145 status word for the session's player. The client replaces the
// whole word on each update, so every sender composes all live flags.
[[nodiscard]] std::uint32_t PlayerNetStatus(const MapSession& session);

[[nodiscard]] bool TonicMedicineWellFedExpiryHeld(const MapSession& session);

} // namespace bahamut::map
