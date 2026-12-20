#include "harness/test_player.h"

#include "harness/event_packet_harness.h"
#include "harness/test_application.h"

#include "actor/script/script_actor_lookup.h"
#include "actor/system_actor_spawn.h"
#include "director/mob_spawn_points.h"
#include "environment/region_weather_pool.h"
#include "ipc.h"
#include "map_runtime.h"
#include "map_runtime_movement.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/c2s/0x0007_zone_in_complete.h"
#include "protocol/game/c2s/0x012d_event_start.h"
#include "protocol/game/c2s/0x012e_event_update.h"
#include "protocol/game/support/lua_params.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"
#include "quest_journal.h"
#include "session_lifecycle.h"

#include <algorithm>
#include <chrono>
#include <optional>
#include <span>
#include <string>
#include <utility>

namespace bahamut::test
{
namespace
{

std::optional<bahamut::protocol::SubPacket> BuildLanguageCodePacket(
    std::uint32_t sessionId,
    std::uint32_t languageCode)
{
    bahamut::protocol::ByteWriter payload(8);
    if (!payload.WriteUInt32(0) || !payload.WriteUInt32(languageCode))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Login),
        sessionId,
        payload.Bytes());
}

[[nodiscard]] bool WriteChatText(
    bahamut::protocol::ByteWriter& writer,
    std::string_view               value)
{
    std::vector<std::uint8_t> bytes(value.begin(), value.end());
    return writer.WriteBytes(bytes);
}

std::optional<bahamut::protocol::SubPacket> BuildChatMessagePacket(
    std::uint32_t    sessionId,
    std::string_view message,
    std::uint32_t    logType         = bahamut::protocol::map::kMessageTypeGeneralInfo,
    std::string_view trailingPadding = {})
{
    bahamut::protocol::ByteWriter payload(
        bahamut::protocol::map::kChatMessagePrefixSize + bahamut::protocol::map::kChatMessageTextSize);
    if (!payload.WriteUInt64(0) || !payload.WriteFloat32(0.0F) || !payload.WriteFloat32(0.0F) || !payload.WriteFloat32(0.0F) || !payload.WriteFloat32(0.0F) || !payload.WriteUInt32(logType) || !WriteChatText(payload, message) || !payload.WriteUInt8(0) || !WriteChatText(payload, trailingPadding))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Chat),
        sessionId,
        payload.Bytes());
}

std::optional<std::vector<std::uint8_t>> SerializeStream(
    std::span<const bahamut::protocol::SubPacket> packets)
{
    std::vector<std::uint8_t> stream;
    for (const bahamut::protocol::SubPacket& packet : packets)
    {
        std::optional<std::vector<std::uint8_t>> bytes =
            bahamut::protocol::SerializeSubPacket(packet);
        if (!bytes.has_value())
        {
            return std::nullopt;
        }

        stream.insert(stream.end(), bytes->begin(), bytes->end());
    }

    return stream;
}

ClientSendView ToClientSendView(const bahamut::protocol::SubPacket& packet)
{
    ClientSendView               view;
    std::optional<std::uint16_t> opcode = packet.GameOpcode();
    view.opcode                         = opcode.value_or(packet.header.type);
    view.sourceId                       = packet.header.sourceId;
    view.targetId                       = packet.header.targetId;
    view.payload.assign(packet.payload.begin(), packet.payload.end());
    return view;
}

template <typename Result>
EventCallResult ToEventCallResult(const Result& result)
{
    EventCallResult callResult;
    callResult.succeeded = result.Succeeded();
    callResult.errorName = std::string(bahamut::map::ToString(result.error));
    if constexpr (requires { result.luaRuntimeStatus; })
    {
        if (!result.luaRuntimeStatus.message.empty())
        {
            callResult.errorName += ": " + result.luaRuntimeStatus.message;
        }
    }
    if constexpr (requires { result.clientSends; })
    {
        callResult.clientSends.reserve(result.clientSends.size());
        for (const bahamut::protocol::SubPacket& packet : result.clientSends)
        {
            callResult.clientSends.push_back(ToClientSendView(packet));
        }
    }
    if constexpr (requires { result.zoneInClientSends; })
    {
        callResult.zoneInClientSends.reserve(result.zoneInClientSends.size());
        for (const bahamut::protocol::SubPacket& packet : result.zoneInClientSends)
        {
            callResult.zoneInClientSends.push_back(ToClientSendView(packet));
        }
    }
    return callResult;
}

[[nodiscard]] std::uint64_t TestClockNowMillis()
{
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
}

} // namespace

TestPlayer::TestPlayer(TestApplication& application, std::uint32_t sessionId)
: application_(application)
, sessionId_(sessionId)
{
}

LoginResult TestPlayer::Login(const bahamut::ipc::AdmissionStatus& admissionStatus)
{
    LoginResult loginResult;

    bahamut::ipc::SessionBegin begin{ sessionId_, true };
    begin.admissionStatus             = admissionStatus;
    begin.worldRegistrationGeneration = admissionStatus.worldRegistrationGeneration;
    const auto beginResult            = application_.Runtime().ProcessSessionBegin(begin);
    if (!beginResult.Succeeded())
    {
        loginResult.errorName = std::string(bahamut::map::ToString(beginResult.error));
        return loginResult;
    }
    return FinishLogin();
}

LoginResult TestPlayer::FinishLogin()
{
    LoginResult                                 loginResult;
    std::optional<bahamut::protocol::SubPacket> login =
        BuildLanguageCodePacket(sessionId_, 1);
    if (!login.has_value())
    {
        loginResult.errorName = "PacketBuildFailed";
        return loginResult;
    }

    const bahamut::protocol::SubPacket       packets[] = { *login };
    std::optional<std::vector<std::uint8_t>> bytes     = SerializeStream(packets);
    if (!bytes.has_value())
    {
        loginResult.errorName = "SerializeFailed";
        return loginResult;
    }

    bahamut::map::MapRuntimeResult runtimeResult =
        application_.Runtime().ProcessClientPacketStream(*bytes);
    loginResult.succeeded = runtimeResult.Succeeded();
    loginResult.errorName = std::string(bahamut::map::ToString(runtimeResult.error));
    loginResult.bytesRead = runtimeResult.bytesRead;
    loginResult.zoneInClientSends.reserve(runtimeResult.zoneInClientSends.size());
    for (const bahamut::protocol::SubPacket& packet : runtimeResult.zoneInClientSends)
    {
        loginResult.zoneInClientSends.push_back(ToClientSendView(packet));
    }
    return loginResult;
}

EventCallResult TestPlayer::SendChat(
    const std::string& message,
    const std::string& trailingPadding)
{
    EventCallResult                             callResult;
    std::optional<bahamut::protocol::SubPacket> packet = BuildChatMessagePacket(
        sessionId_,
        message,
        bahamut::protocol::map::kMessageTypeGeneralInfo,
        trailingPadding);
    if (!packet.has_value())
    {
        callResult.errorName = "PacketBuildFailed";
        return callResult;
    }

    const bahamut::protocol::SubPacket       packets[] = { *packet };
    std::optional<std::vector<std::uint8_t>> bytes     = SerializeStream(packets);
    if (!bytes.has_value())
    {
        callResult.errorName = "SerializeFailed";
        return callResult;
    }

    const auto result = application_.Runtime().ProcessClientPacketStream(*bytes);
    application_.TrackRuntimeItemIdsForCleanup(sessionId_);
    return ToEventCallResult(result);
}

EventCallResult TestPlayer::StartEvent(
    std::uint32_t                    triggerActorId,
    const std::string&               eventName,
    std::uint8_t                     eventType,
    std::uint32_t                    ownerActorId,
    const std::vector<std::uint8_t>& luaParams)
{
    EventCallResult     callResult;
    const std::uint32_t owner = ownerActorId != 0 ? ownerActorId : triggerActorId;
    // An empty parameter list still carries the marker byte the client sends.
    const std::vector<std::uint8_t> startParams = luaParams.empty()
                                                      ? std::vector<std::uint8_t>{ bahamut::protocol::game::support::LUA_PARAM_FLOAT, 0, 0, 0, 0 }
                                                      : luaParams;

    std::optional<bahamut::protocol::SubPacket> packet = bahamut::tests::harness::BuildEventStartPacket(
        sessionId_, triggerActorId, owner, 0, 0, eventType, eventName, startParams);
    if (!packet.has_value())
    {
        callResult.errorName = "PacketBuildFailed";
        return callResult;
    }

    const bahamut::protocol::SubPacket       packets[] = { *packet };
    std::optional<std::vector<std::uint8_t>> bytes     = SerializeStream(packets);
    if (!bytes.has_value())
    {
        callResult.errorName = "SerializeFailed";
        return callResult;
    }

    return ToEventCallResult(
        application_.Runtime().ProcessClientPacketStream(*bytes));
}

EventCallResult TestPlayer::UpdateEvent(
    std::uint32_t                    triggerActorId,
    std::optional<std::uint8_t>      eventType,
    const std::vector<std::uint8_t>& luaParams)
{
    EventCallResult callResult;
    // The client echoes the open event's type in its update, so an unspecified
    // type reads the session's current event and falls back to a talk.
    std::uint8_t resolvedType = eventType.value_or(static_cast<std::uint8_t>(1));
    if (!eventType.has_value())
    {
        const bahamut::map::MapSession* session =
            application_.Runtime().Sessions().GetSession(sessionId_);
        if (session != nullptr && !session->currentEventName.empty())
        {
            resolvedType = session->currentEventType;
        }
    }

    std::vector<std::uint8_t> updateTail = luaParams;
    if (updateTail.empty() || updateTail.back() != bahamut::protocol::game::support::LUA_PARAM_END)
    {
        updateTail.push_back(bahamut::protocol::game::support::LUA_PARAM_END);
    }

    std::optional<bahamut::protocol::SubPacket> packet = bahamut::tests::harness::BuildEventUpdatePacket(
        sessionId_, triggerActorId, 0, 0, 0, resolvedType, updateTail);
    if (!packet.has_value())
    {
        callResult.errorName = "PacketBuildFailed";
        return callResult;
    }

    const bahamut::protocol::SubPacket       packets[] = { *packet };
    std::optional<std::vector<std::uint8_t>> bytes     = SerializeStream(packets);
    if (!bytes.has_value())
    {
        callResult.errorName = "SerializeFailed";
        return callResult;
    }

    return ToEventCallResult(
        application_.Runtime().ProcessClientPacketStream(*bytes));
}

bool TestPlayer::HasQuest(std::uint32_t questId) const
{
    const bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session == nullptr || !session->character.has_value())
    {
        return false;
    }
    for (const bahamut::map::CharacterScenarioQuest& quest :
         session->character->scenarioQuests)
    {
        if (quest.questId == questId)
        {
            return true;
        }
    }
    return false;
}

std::uint32_t TestPlayer::QuestPhase(std::uint32_t questId) const
{
    const bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session == nullptr || !session->character.has_value())
    {
        return 0;
    }
    for (const bahamut::map::CharacterScenarioQuest& quest :
         session->character->scenarioQuests)
    {
        if (quest.questId == questId)
        {
            return quest.currentPhase;
        }
    }
    return 0;
}

bool TestPlayer::QuestFlag(std::uint32_t questId, std::uint8_t bit) const
{
    const bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session == nullptr || !session->character.has_value())
    {
        return false;
    }
    for (const bahamut::map::CharacterScenarioQuest& quest :
         session->character->scenarioQuests)
    {
        if (quest.questId == questId)
        {
            return ((quest.questFlags >> bit) & 0x1u) != 0;
        }
    }
    return false;
}

std::uint32_t TestPlayer::QuestCounter(
    std::uint32_t questId, std::uint8_t index) const
{
    // Counters live on the same named CharVar the live resolver reads, not
    // the row, so this reads through GetCharVar with the live naming.
    if (index >= 4)
    {
        return 0;
    }
    const std::int32_t value =
        GetCharVar(bahamut::map::BuildQuestCounterVarName(questId, index));
    return value < 0 ? 0U : static_cast<std::uint32_t>(value);
}

std::int32_t TestPlayer::QuestEnpcFlag(
    std::uint32_t questId, std::uint32_t actorClassId, std::string_view uniqueId) const
{
    const bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session == nullptr)
    {
        return -1;
    }
    const bahamut::map::Quest* quest =
        bahamut::map::FindQuestById(*session, questId);
    if (quest == nullptr)
    {
        return -1;
    }
    const bahamut::map::QuestEnpc* enpc = quest->state.GetEnpc(actorClassId, uniqueId);
    if (enpc == nullptr)
    {
        return -1;
    }
    return static_cast<std::int32_t>(enpc->questFlagType);
}

std::uint32_t TestPlayer::CurrentZoneId() const
{
    const bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session == nullptr || !session->character.has_value())
    {
        return 0;
    }
    return session->character->currentZoneId;
}

bool TestPlayer::GotoZone(std::uint32_t zoneId)
{
    auto&       runtime = application_.Runtime();
    const auto* session = runtime.Sessions().GetSession(sessionId_);
    if (session == nullptr || !session->character.has_value())
    {
        return false;
    }
    bahamut::map::MapRuntimeResult result;
    return runtime.Movement().ChangePlayerZone(
        result, sessionId_, zoneId, session->character->position, 0, std::nullopt, 0);
}

// A teleport or a Return lands on a new point, which a stale content tick measures.
bool TestPlayer::GotoZone(std::uint32_t zoneId, double x, double y, double z)
{
    auto&       runtime = application_.Runtime();
    const auto* session = runtime.Sessions().GetSession(sessionId_);
    if (session == nullptr || !session->character.has_value())
    {
        return false;
    }
    bahamut::map::CharacterPosition position = session->character->position;
    position.x                               = x;
    position.y                               = y;
    position.z                               = z;
    bahamut::map::MapRuntimeResult result;
    return runtime.Movement().ChangePlayerZone(result, sessionId_, zoneId, position, 0, std::nullopt, 0);
}

std::uint32_t TestPlayer::CurrentPrivateAreaType() const
{
    const bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session == nullptr || !session->character.has_value())
    {
        return 0;
    }
    return session->character->currentPrivateAreaType;
}

std::string TestPlayer::CurrentPrivateAreaName() const
{
    const bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session == nullptr || !session->character.has_value())
    {
        return {};
    }
    return session->character->currentPrivateArea.value_or(std::string{});
}

EventCallResult TestPlayer::KickEvent(
    std::uint32_t                    ownerActorId,
    const std::string&               eventName,
    std::uint8_t                     eventType,
    const std::vector<std::uint8_t>& luaParams)
{
    return ToEventCallResult(
        application_.Runtime().KickEvent(
            sessionId_,
            ownerActorId,
            eventName,
            eventType,
            luaParams));
}

EventCallResult TestPlayer::RunCurrentEventFunction(
    const std::string&               functionName,
    const std::vector<std::uint8_t>& luaParams)
{
    return ToEventCallResult(
        application_.Runtime().RunCurrentEventFunction(
            sessionId_,
            functionName,
            luaParams));
}

EventCallResult TestPlayer::AddStatusEffect(
    std::uint32_t storageStatusId,
    std::uint64_t magnitude,
    std::uint32_t durationSeconds,
    std::uint32_t tickIntervalSeconds,
    std::uint8_t  tier)
{
    std::uint32_t                   actorId = 0;
    const bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session != nullptr && session->character.has_value())
    {
        actorId = session->character->id;
    }

    EventCallResult callResult = ToEventCallResult(
        application_.Runtime().AddActorStatusEffect(
            sessionId_,
            actorId,
            storageStatusId,
            tier,
            magnitude,
            durationSeconds,
            tickIntervalSeconds));
    if (callResult.succeeded)
    {
        testClockMs_ = TestClockNowMillis();
    }
    return callResult;
}

EventCallResult TestPlayer::AdvanceStatusEffectTick(std::uint64_t deltaMs)
{
    if (testClockMs_ == 0)
    {
        testClockMs_ = TestClockNowMillis();
    }
    testClockMs_ += deltaMs;
    return ToEventCallResult(
        application_.Runtime().TickStatusEffectsAt(sessionId_, testClockMs_));
}

EventCallResult TestPlayer::Engage(std::uint32_t targetActorId)
{
    return ToEventCallResult(
        application_.Runtime().EngagePlayer(sessionId_, targetActorId));
}

EventCallResult TestPlayer::Disengage()
{
    return ToEventCallResult(application_.Runtime().DisengagePlayer(sessionId_));
}

EventCallResult TestPlayer::AdvanceActionTick(std::uint64_t deltaMs)
{
    if (testClockMs_ == 0)
    {
        testClockMs_ = TestClockNowMillis();
    }
    testClockMs_ += deltaMs;
    return ToEventCallResult(
        application_.Runtime().TickBattleCommandsAt(sessionId_, testClockMs_));
}

std::uint32_t TestPlayer::FindDirector(const std::string& scriptPath) const
{
    const bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session == nullptr)
    {
        return 0;
    }

    for (const bahamut::map::MapDirectorState& director : session->directors)
    {
        if (director.scriptPath == scriptPath)
        {
            return director.actorId;
        }
    }
    return 0;
}

std::uint32_t TestPlayer::SeedDirector(const std::string& scriptPath)
{
    bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session == nullptr)
    {
        return 0;
    }

    std::uint32_t directorIndex = 0;
    std::uint32_t actorId =
        bahamut::map::MakeDirectorActorId(session->zoneId, directorIndex);
    const auto actorIdTaken = [session](std::uint32_t candidate)
    {
        for (const bahamut::map::MapDirectorState& existing : session->directors)
        {
            if (existing.actorId == candidate)
            {
                return true;
            }
        }
        return false;
    };
    while (actorIdTaken(actorId))
    {
        ++directorIndex;
        actorId = bahamut::map::MakeDirectorActorId(session->zoneId, directorIndex);
    }

    bahamut::map::MapDirectorState director;
    director.actorId    = actorId;
    director.zoneId     = session->zoneId;
    director.scriptPath = scriptPath;
    director.isOwned    = true;
    session->directors.push_back(std::move(director));
    return actorId;
}

std::uint32_t TestPlayer::SeedContentArea(std::uint32_t      directorActorId,
                                          const std::string& areaName)
{
    bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session == nullptr)
    {
        return 0;
    }

    std::uint32_t contentAreaId = 0;
    const auto    idTaken       = [session](std::uint32_t candidate)
    {
        for (const bahamut::map::MapContentAreaState& existing :
             session->contentAreas)
        {
            if (existing.contentAreaId == candidate)
            {
                return true;
            }
        }
        return false;
    };
    while (idTaken(contentAreaId))
    {
        ++contentAreaId;
    }

    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId  = contentAreaId;
    contentArea.ownerSessionId = session->sessionId;
    contentArea.starterActorId =
        session->character.has_value() ? session->character->id : 0;
    contentArea.parentZoneId    = session->zoneId;
    contentArea.directorActorId = directorActorId;
    contentArea.areaName        = areaName;

    for (const bahamut::map::MapContentBattleSpawnPoint& spawnPoint :
         application_.Runtime().BattleNpcSpawns().SpawnPoints())
    {
        // A zone can hold more than one content area; a named seed takes only
        // the rows projected into that area, an unnamed one the whole zone.
        if (spawnPoint.zoneId != session->zoneId ||
            (!areaName.empty() && spawnPoint.contentAreaName != areaName))
        {
            continue;
        }

        bahamut::map::MapContentActorState rosterActor;
        rosterActor.contentAreaId = contentAreaId;
        rosterActor.actorNumber   = spawnPoint.battleNpcId;
        rosterActor.actorId       = bahamut::map::MakeContentBattleNpcActorId(
            spawnPoint.zoneId, 0, bahamut::map::ContentBattleNpcMemberNumber(spawnPoint));
        rosterActor.actorClassId    = spawnPoint.actorClassId;
        rosterActor.battleNpcId     = spawnPoint.battleNpcId;
        rosterActor.battleNpcPoolId = spawnPoint.battleNpcPoolId;
        rosterActor.isBattleNpc     = true;
        rosterActor.isHostile       = spawnPoint.isHostile;
        rosterActor.uniqueId        = std::string(spawnPoint.uniqueId);
        rosterActor.position        = spawnPoint.position;
        // The spawn paths attach the spawn metadata; a seeded roster needs the
        // same class path or a talk on the actor resolves no template.
        application_.Runtime().AttachContentSpawnMetadata(contentArea, rosterActor);
        contentArea.spawnedActorIds.push_back(rosterActor.actorId);
        contentArea.spawnedActors.push_back(std::move(rosterActor));
    }

    session->contentAreas.push_back(std::move(contentArea));
    return contentAreaId;
}

EventCallResult TestPlayer::DriveSignal(const std::string& signalName)
{
    const auto result     = application_.Runtime().ResumeLuaSignal(sessionId_, signalName);
    auto       callResult = ToEventCallResult(result);
    // Direct resumes do not dispatch packet-processor events.
    callResult.succeeded = result.error == bahamut::map::MapRuntimeError::None;
    return callResult;
}

EventCallResult TestPlayer::AdvanceEventTime(double elapsedSeconds)
{
    const auto result     = application_.Runtime().ResumeLuaTime(sessionId_, elapsedSeconds);
    auto       callResult = ToEventCallResult(result);
    // Direct resumes do not dispatch packet-processor events.
    callResult.succeeded = result.error == bahamut::map::MapRuntimeError::None;
    return callResult;
}

EventCallResult TestPlayer::AddTp(std::int32_t delta)
{
    return ToEventCallResult(application_.Runtime().AddTP(sessionId_, delta));
}

std::string TestPlayer::CoroutineWaitSignal() const
{
    const bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session == nullptr || !session->backgroundCoroutineWait.has_value())
    {
        return {};
    }

    const bahamut::map::MapEventCoroutineWait& wait = *session->backgroundCoroutineWait;
    if (wait.waitKind != bahamut::map::MapCoroutineWaitKind::Signal)
    {
        return {};
    }

    return wait.signalName;
}

void TestPlayer::TickEventCoroutines(std::uint64_t deltaMs)
{
    if (testClockMs_ == 0)
    {
        testClockMs_ = TestClockNowMillis();
    }
    testClockMs_ += deltaMs;
    application_.Runtime().TickEventCoroutines(testClockMs_);
}

void TestPlayer::TickContentUpdate()
{
    if (testClockMs_ == 0)
    {
        testClockMs_ = TestClockNowMillis();
    }
    application_.Runtime().TickContentUpdate(testClockMs_);
}

bool TestPlayer::HasPendingSessionSends() const
{
    return application_.Runtime().HasPendingSessionSends(sessionId_);
}

EventCallResult TestPlayer::DrainPendingSessionSends()
{
    EventCallResult callResult;
    callResult.succeeded = true;
    std::vector<bahamut::protocol::SubPacket> drained =
        application_.Runtime().DrainPendingSessionSends(sessionId_);
    callResult.clientSends.reserve(drained.size());
    for (const bahamut::protocol::SubPacket& packet : drained)
    {
        callResult.clientSends.push_back(ToClientSendView(packet));
    }
    return callResult;
}

double TestPlayer::CoroutineWaitTime() const
{
    const bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session == nullptr)
    {
        return -1.0;
    }

    // A command's time wait parks beside a signal waiter in the timed slot.
    for (const auto* park : { &session->timedCoroutineWait, &session->backgroundCoroutineWait })
    {
        if (park->has_value() && (*park)->waitKind == bahamut::map::MapCoroutineWaitKind::Time)
        {
            return (*park)->waitSeconds;
        }
    }
    return -1.0;
}

EventCallResult TestPlayer::CompleteZoneIn()
{
    EventCallResult                             callResult;
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildZoneInCompletePacket(sessionId_, 0);
    if (!packet.has_value())
    {
        callResult.errorName = "PacketBuildFailed";
        return callResult;
    }

    const bahamut::protocol::SubPacket       packets[] = { *packet };
    std::optional<std::vector<std::uint8_t>> bytes     = SerializeStream(packets);
    if (!bytes.has_value())
    {
        callResult.errorName = "SerializeFailed";
        return callResult;
    }

    return ToEventCallResult(
        application_.Runtime().ProcessClientPacketStream(*bytes));
}

EventCallResult TestPlayer::AdvanceWorldTick(std::uint64_t deltaMs)
{
    if (testClockMs_ == 0)
    {
        testClockMs_ = TestClockNowMillis();
    }
    testClockMs_ += deltaMs;

    const bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session == nullptr)
    {
        bahamut::map::MapZoneTickResult missingResult;
        missingResult.error = bahamut::map::MapZoneTickError::MissingZone;
        return ToEventCallResult(missingResult);
    }

    return ToEventCallResult(
        application_.Runtime().TickZoneAt(session->zoneId, testClockMs_));
}

void TestPlayer::InstallRegionWeatherPools(
    const std::vector<std::pair<std::uint16_t, std::vector<std::uint16_t>>>& pools)
{
    std::vector<bahamut::map::RegionWeatherPool> regionPools;
    regionPools.reserve(pools.size());
    for (const auto& entry : pools)
    {
        bahamut::map::RegionWeatherPool pool;
        pool.regionId   = entry.first;
        pool.weatherIds = entry.second;
        regionPools.push_back(std::move(pool));
    }

    bahamut::map::RegionWeatherPoolRegistryBuildResult build =
        bahamut::map::BuildRegionWeatherPoolRegistry(regionPools);
    if (build.Succeeded() && build.registry.has_value())
    {
        application_.Runtime().SetRegionWeatherPools(std::move(*build.registry));
    }
}

std::uint32_t TestPlayer::Hp() const
{
    const bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session == nullptr || !session->character.has_value())
    {
        return 0;
    }
    return static_cast<std::uint32_t>(session->character->parameters.hp);
}

std::uint32_t TestPlayer::HpMax() const
{
    const bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session == nullptr || !session->character.has_value())
    {
        return 0;
    }
    return static_cast<std::uint32_t>(session->character->parameters.hpMax);
}

std::uint32_t TestPlayer::Mp() const
{
    const bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session == nullptr || !session->character.has_value())
    {
        return 0;
    }
    return static_cast<std::uint32_t>(session->character->parameters.mp);
}

void TestPlayer::SetHp(std::uint32_t value)
{
    static_cast<void>(application_.Runtime().SetActorHp(sessionId_, value));
}

float TestPlayer::SpeedMultiplier() const
{
    const bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session == nullptr)
    {
        return 1.0F;
    }
    return session->speedMultiplier;
}

std::string TestPlayer::LifeState() const
{
    const bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session == nullptr)
    {
        return "";
    }
    return std::string(bahamut::map::ToString(session->playerState));
}

std::uint32_t TestPlayer::DeathTimerMs() const
{
    const bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session == nullptr)
    {
        return 0;
    }
    return session->deathTimerMs;
}

EventCallResult TestPlayer::AdvancePlayerKOTick(std::uint64_t deltaMs)
{
    if (testClockMs_ == 0)
    {
        const bahamut::map::MapSession* session =
            application_.Runtime().Sessions().GetSession(sessionId_);
        if (session != nullptr && session->koLastTickMs > 0)
        {
            testClockMs_ = session->koLastTickMs;
        }
        else
        {
            testClockMs_ = TestClockNowMillis();
        }
    }
    testClockMs_ += deltaMs;
    return ToEventCallResult(
        application_.Runtime().TickPlayerKOAt(sessionId_, testClockMs_));
}

EventCallResult TestPlayer::Revive()
{
    return ToEventCallResult(application_.Runtime().RevivePlayer(sessionId_));
}

EventCallResult TestPlayer::KnockOut()
{
    EventCallResult                 callResult;
    const bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session == nullptr || !session->character.has_value())
    {
        callResult.errorName = "MissingSession";
        return callResult;
    }

    const bahamut::map::MapPlayerDamageResult damage = application_.Runtime().DamagePlayer(
        sessionId_, 0U, session->character->parameters.hp, TestClockNowMillis());
    callResult.succeeded = damage.Succeeded();
    for (const bahamut::protocol::SubPacket& packet : damage.clientSends)
    {
        callResult.clientSends.push_back(ToClientSendView(packet));
    }
    return callResult;
}

void TestPlayer::SeedHomePoint(std::uint32_t aetheryteId)
{
    bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session == nullptr || !session->character.has_value())
    {
        return;
    }

    session->character->homepoint        = aetheryteId;
    std::vector<std::uint32_t>& unlocked = session->character->unlockedAetherytes;
    if (std::find(unlocked.begin(), unlocked.end(), aetheryteId) == unlocked.end())
    {
        unlocked.push_back(aetheryteId);
    }
}

void TestPlayer::RegisterBattleCommand(
    std::uint32_t      commandId,
    std::uint8_t       commandType,
    const std::string& scriptName,
    std::uint16_t      basePotency,
    std::uint16_t      mainTarget)
{
    bahamut::map::BattleCommandSpec spec;
    spec.commandType = static_cast<bahamut::map::BattleCommandType>(commandType);
    spec.scriptName  = scriptName;
    spec.basePotency = basePotency;
    spec.mainTarget  = mainTarget;
    application_.Runtime().BattleCommands().Register(commandId, std::move(spec));
}

EventCallResult TestPlayer::CastBattleCommand(
    std::uint16_t commandId,
    std::uint32_t targetActorId)
{
    if (testClockMs_ == 0)
    {
        testClockMs_ = TestClockNowMillis();
    }
    return ToEventCallResult(
        application_.Runtime().CastBattleCommand(
            sessionId_, commandId, targetActorId, testClockMs_));
}

std::uint32_t TestPlayer::Tp() const
{
    const bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session == nullptr || !session->character.has_value())
    {
        return 0;
    }
    return static_cast<std::uint32_t>(session->character->parameters.tp);
}

void TestPlayer::SetTp(std::uint16_t value)
{
    bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session == nullptr || !session->character.has_value())
    {
        return;
    }
    session->character->parameters.tp = value;
}

void TestPlayer::SeedCurrentTarget(std::uint32_t actorId)
{
    bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session != nullptr)
    {
        session->currentTarget = actorId;
    }
}

void TestPlayer::SeedCharVar(const std::string& name, std::int32_t value)
{
    bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session == nullptr || !session->character.has_value())
    {
        return;
    }

    auto&      vars  = session->character->vars;
    const auto found = std::find_if(
        vars.begin(),
        vars.end(),
        [&name](const bahamut::map::CharacterVar& var)
        {
            return var.name == name;
        });
    if (found != vars.end())
    {
        found->value = value;
    }
    else
    {
        vars.push_back({ name, value, 0U });
    }

    // Post-login seeds bypass the action drains, so the world-handle snapshot
    // has to be rebuilt here or scripted getPCInWorld reads miss the seed.
    application_.Runtime().RefreshLuaPlayersInWorld();
}

std::int32_t TestPlayer::GetCharVar(const std::string& name) const
{
    const bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session == nullptr || !session->character.has_value())
    {
        return 0;
    }
    const auto& vars  = session->character->vars;
    const auto  found = std::find_if(
        vars.begin(),
        vars.end(),
        [&name](const bahamut::map::CharacterVar& var)
        {
            return var.name == name;
        });
    return found == vars.end() ? 0 : found->value;
}

// Raw quantity sum across qualities, for spec assertions.
std::uint32_t TestPlayer::ItemCount(const std::uint16_t packageId, const std::uint32_t itemId) const
{
    const bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session == nullptr || !session->character.has_value())
    {
        return 0;
    }
    std::uint32_t count = 0;
    for (const auto& package : session->character->itemPackages)
    {
        if (package.packageId != packageId)
        {
            continue;
        }
        for (const auto& item : package.items)
        {
            if (item.itemId == itemId)
            {
                count += item.quantity;
            }
        }
    }
    return count;
}

std::uint8_t TestPlayer::GetSNpcSkin() const
{
    const bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session == nullptr || !session->character.has_value())
    {
        return 0;
    }
    return session->character->companion.skin;
}

std::uint8_t TestPlayer::GetSNpcPersonality() const
{
    const bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session == nullptr || !session->character.has_value())
    {
        return 0;
    }
    return session->character->companion.personality;
}

std::string TestPlayer::GetSNpcNickname() const
{
    const bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session == nullptr || !session->character.has_value())
    {
        return std::string();
    }
    return session->character->companion.nickname;
}

void TestPlayer::SeedLocalVar(const std::string& name, std::uint32_t value)
{
    bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session == nullptr)
    {
        return;
    }

    session->localVars[name] = value;
    application_.Runtime().RefreshLuaPlayersInWorld();
}

void TestPlayer::SetContentGroupId(std::uint64_t value)
{
    bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session == nullptr)
    {
        return;
    }
    session->currentContentGroupId = value;
}

void TestPlayer::SeedCurrentEvent(
    std::uint32_t      ownerActorId,
    const std::string& eventName,
    std::uint8_t       eventType)
{
    bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session == nullptr)
    {
        return;
    }
    session->currentEventOwner = ownerActorId;
    session->currentEventName  = eventName;
    session->currentEventType  = eventType;
}

void TestPlayer::SeedStreamedActor(std::uint32_t actorId)
{
    bahamut::map::MapSession* session =
        application_.Runtime().Sessions().GetSession(sessionId_);
    if (session == nullptr ||
        bahamut::map::ZoneIdFromNpcActorId(actorId) != session->zoneId ||
        (actorId & bahamut::map::kContentActorNumberOffset) != 0U)
    {
        return;
    }
    if (std::find(session->streamedActorIds.begin(),
                  session->streamedActorIds.end(),
                  actorId) ==
        session->streamedActorIds.end())
    {
        session->streamedActorIds.push_back(actorId);
    }
}

} // namespace bahamut::test
