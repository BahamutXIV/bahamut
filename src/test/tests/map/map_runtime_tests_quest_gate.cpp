#include "harness/require.h"
#include "harness/starter_actions.h"
#include "map_runtime_tests_common.h"

#include "actor/script/script_actors.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <memory>

// Quest-gated placements: a spawn row bound through actor_spawn_quest_gates
// streams only while the session holds one of its quests as an in-progress scenario row.

namespace
{

constexpr std::uint32_t kGateQuestId   = 111606;
constexpr std::uint32_t kOtherQuestId  = 111806;
constexpr std::uint32_t kZoneId        = 166;
constexpr std::uint32_t kUngatedNumber = 701;
constexpr std::uint32_t kGatedNumber   = 702;
constexpr std::uint32_t kExtraNumber   = 703;

constexpr std::string_view kPrivateAreaName = "PrivateAreaMasterPast";

std::uint32_t UngatedId()
{
    return bahamut::map::MakeNpcActorId(kZoneId, kUngatedNumber);
}

std::uint32_t GatedId()
{
    return bahamut::map::MakeNpcActorId(kZoneId, kGatedNumber);
}

std::uint32_t ExtraId()
{
    return bahamut::map::MakeNpcActorId(kZoneId, kExtraNumber);
}

bahamut::map::ScriptActorSpawnDefinition MakeRosterActor(
    std::uint32_t actorNumber,
    std::string   uniqueId,
    std::uint32_t requiredQuestId,
    bool          inPrivateArea,
    double        offsetX = 0.0)
{
    const std::vector<bahamut::map::ScriptActorSpawnDefinition> templates =
        bahamut::test::ProductionActorSpawnDefinitions(kZoneId);
    bahamut::map::ScriptActorSpawnDefinition actor = templates[0];
    actor.actorNumber                              = actorNumber;
    actor.actorId                                  = bahamut::map::MakeNpcActorId(kZoneId, actorNumber);
    actor.uniqueId                                 = std::move(uniqueId);
    actor.zoneId                                   = kZoneId;
    actor.requiredQuestIds.clear();
    if (requiredQuestId != 0)
    {
        actor.requiredQuestIds.push_back(requiredQuestId);
    }
    actor.position.x += offsetX;
    if (inPrivateArea)
    {
        actor.privateAreaName  = std::string(kPrivateAreaName);
        actor.privateAreaLevel = 0;
    }
    else
    {
        actor.privateAreaName.clear();
        actor.privateAreaLevel = 0;
    }
    return actor;
}

bahamut::map::CharacterScenarioQuest MakeGateQuestRow(std::uint32_t questId = kGateQuestId)
{
    return { 0, questId, "{}", 0, 0 };
}

struct GateHarness
{
    std::optional<bahamut::test::TestChar>          character;
    bahamut::map::ZoneRegistry                      zoneRegistry = bahamut::test::ProductionZoneRegistry();
    std::unique_ptr<FakeMapLuaRuntime>              luaRuntime;
    std::unique_ptr<bahamut::map::SeededMapRuntime> runtime;
    bahamut::map::MapRuntimeResult                  login;
    bool                                            ready = false;

    [[nodiscard]] bahamut::map::MapSession* Session() const
    {
        return runtime->Sessions().GetSession(0x100);
    }

    [[nodiscard]] bool Streamed(std::uint32_t actorId) const
    {
        const bahamut::map::MapSession* session = Session();
        return session != nullptr &&
               std::find(session->streamedActorIds.begin(), session->streamedActorIds.end(), actorId) !=
                   session->streamedActorIds.end();
    }

    void DropQuest(std::uint32_t questId = kGateQuestId) const
    {
        std::erase_if(
            Session()->character->scenarioQuests,
            [questId](const bahamut::map::CharacterScenarioQuest& row)
            {
                return row.questId == questId;
            });
    }

    void GrantQuest(std::uint32_t questId = kGateQuestId) const
    {
        Session()->character->scenarioQuests.push_back(MakeGateQuestRow(questId));
    }
};

struct HarnessOptions
{
    bool holdsQuest     = false;
    bool privateArea    = false;
    bool withLuaRuntime = false;
};

std::unique_ptr<GateHarness> OpenGateSession(
    const HarnessOptions&                                        options,
    const std::vector<bahamut::map::ScriptActorSpawnDefinition>& roster)
{
    auto harness = std::make_unique<GateHarness>();

    bahamut::map::CharacterCore character = bahamut::test::MakeTestCharacter(2, 0x100, "Aldric");
    if (options.privateArea)
    {
        character.currentPrivateArea     = std::string(kPrivateAreaName);
        character.currentPrivateAreaType = 0;
    }
    if (options.holdsQuest)
    {
        character.scenarioQuests.push_back(MakeGateQuestRow());
    }
    harness->character.emplace(bahamut::test::TestChar::Create(std::move(character)));

    if (options.withLuaRuntime)
    {
        harness->luaRuntime                    = std::make_unique<FakeMapLuaRuntime>();
        harness->luaRuntime->eventHookExecuted = false;
        harness->runtime                       = std::make_unique<bahamut::map::SeededMapRuntime>(harness->zoneRegistry, *harness->luaRuntime);
    }
    else
    {
        harness->runtime = std::make_unique<bahamut::map::SeededMapRuntime>(harness->zoneRegistry);
    }
    harness->runtime->SetForcedInstanceActorSpawn(roster);

    std::optional<bahamut::protocol::SubPacket> loginPacket = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        loginPacket.has_value() ? MakeStream({ *loginPacket }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "quest-gate login stream should build");

    harness->login = RunControlThenClientStream(
        *harness->runtime,
        harness->runtime->ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    BAHAMUT_REQUIRE(harness->login.Succeeded(), "quest-gate login should process");
    harness->ready = true;
    return harness;
}

// Chat runs no position stream, so it isolates the end-of-request pass.
std::optional<bahamut::protocol::SubPacket> BuildPlainChatPacket()
{
    constexpr std::string_view    message = "hello";
    bahamut::protocol::ByteWriter payload(
        bahamut::protocol::map::kChatMessagePrefixSize + bahamut::protocol::map::kChatMessageTextSize);
    const std::vector<std::uint8_t> text(message.begin(), message.end());
    if (!payload.WriteUInt64(0) || !payload.WriteFloat32(0.0F) || !payload.WriteFloat32(0.0F) ||
        !payload.WriteFloat32(0.0F) || !payload.WriteFloat32(0.0F) ||
        !payload.WriteUInt32(bahamut::protocol::map::kMessageTypeGeneralInfo) ||
        !payload.WriteBytes(text) || !payload.WriteUInt8(0))
    {
        return std::nullopt;
    }
    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Chat),
        0x100,
        payload.Bytes());
}

bahamut::map::MapRuntimeResult SendChat(GateHarness& harness)
{
    std::optional<bahamut::protocol::SubPacket> chat = BuildPlainChatPacket();
    BAHAMUT_REQUIRE(chat.has_value(), "quest-gate chat packet should build");
    return ProcessClientPacket(*harness.runtime, *chat);
}

bahamut::map::MapRuntimeResult SendPositionUpdate(GateHarness& harness, double x, double y, double z)
{
    std::optional<bahamut::protocol::SubPacket> move = BuildPositionUpdatePacket(
        0x100, static_cast<float>(x), static_cast<float>(y), static_cast<float>(z), 1.5F, 2);
    BAHAMUT_REQUIRE(move.has_value(), "quest-gate position packet should build");
    return ProcessClientPacket(*harness.runtime, *move);
}

bool ShipsAddActor(const bahamut::map::MapRuntimeResult& result, std::uint32_t actorId)
{
    return ContainsAddActorFromSource(result.zoneInClientSends, actorId) ||
           ContainsAddActorFromSource(result.clientSends, actorId);
}

bool ShipsRemoveActor(const bahamut::map::MapRuntimeResult& result, std::uint32_t actorId)
{
    return ContainsOpcodeFromSource(
        result.clientSends, bahamut::protocol::MapServerOpcode::RemoveActor, actorId);
}

} // namespace

TEST_CASE("Quest gated placement withholds from session without quest", "[map][map-runtime-quest-gate]")
{
    const std::vector<bahamut::map::ScriptActorSpawnDefinition> roster = {
        MakeRosterActor(kUngatedNumber, "Ungated", 0, false),
        MakeRosterActor(kGatedNumber, "Gated", kGateQuestId, false),
    };
    std::unique_ptr<GateHarness> harness = OpenGateSession({}, roster);

    BAHAMUT_REQUIRE(harness->ready, "quest-gate session without the quest should log in");
    BAHAMUT_REQUIRE(ContainsAddActorFromSource(harness->login.zoneInClientSends, UngatedId()), "an ungated placement should still ship in the zone-in burst");
    BAHAMUT_REQUIRE(!ContainsAddActorFromSource(harness->login.zoneInClientSends, GatedId()), "a gated placement should not ship to a session without its quest");
    BAHAMUT_REQUIRE((harness->Streamed(UngatedId()) && !harness->Streamed(GatedId())), "a withheld gated placement should stay out of the streamed record so it can catch up");
}

TEST_CASE("Quest gated placement streams for session holding quest", "[map][map-runtime-quest-gate]")
{
    const std::vector<bahamut::map::ScriptActorSpawnDefinition> roster = {
        MakeRosterActor(kUngatedNumber, "Ungated", 0, false),
        MakeRosterActor(kGatedNumber, "Gated", kGateQuestId, false),
    };
    HarnessOptions options;
    options.holdsQuest                   = true;
    std::unique_ptr<GateHarness> harness = OpenGateSession(options, roster);

    BAHAMUT_REQUIRE(harness->ready, "quest-gate session holding the quest should log in");
    BAHAMUT_REQUIRE(ContainsAddActorFromSource(harness->login.zoneInClientSends, UngatedId()), "an ungated placement should ship alongside a gated one");
    BAHAMUT_REQUIRE(ContainsAddActorFromSource(harness->login.zoneInClientSends, GatedId()), "a gated placement should ship to a session holding its quest");
    BAHAMUT_REQUIRE(harness->Streamed(GatedId()), "a shipped gated placement should be recorded as streamed");
}

TEST_CASE("Quest gated placement shares private area key with ungated rows", "[map][map-runtime-quest-gate]")
{
    // Same (zone, private area, level) key on every row: only the row gate separates them.
    const std::vector<bahamut::map::ScriptActorSpawnDefinition> roster = {
        MakeRosterActor(kUngatedNumber, "EchoA", 0, true),
        MakeRosterActor(kExtraNumber, "EchoB", 0, true),
        MakeRosterActor(kGatedNumber, "Gated", kGateQuestId, true),
    };

    HarnessOptions without;
    without.privateArea                  = true;
    std::unique_ptr<GateHarness> noQuest = OpenGateSession(without, roster);
    BAHAMUT_REQUIRE(noQuest->ready, "private-area session without the quest should log in");
    BAHAMUT_REQUIRE((ContainsAddActorFromSource(noQuest->login.zoneInClientSends, UngatedId()) && ContainsAddActorFromSource(noQuest->login.zoneInClientSends, ExtraId())), "ungated rows sharing the private-area key should still ship");
    BAHAMUT_REQUIRE(!ContainsAddActorFromSource(noQuest->login.zoneInClientSends, GatedId()), "the gated row sharing the private-area key should be withheld");
    noQuest.reset();

    HarnessOptions with;
    with.privateArea                      = true;
    with.holdsQuest                       = true;
    std::unique_ptr<GateHarness> hasQuest = OpenGateSession(with, roster);
    BAHAMUT_REQUIRE(hasQuest->ready, "private-area session holding the quest should log in");
    BAHAMUT_REQUIRE((ContainsAddActorFromSource(hasQuest->login.zoneInClientSends, UngatedId()) && ContainsAddActorFromSource(hasQuest->login.zoneInClientSends, ExtraId()) && ContainsAddActorFromSource(hasQuest->login.zoneInClientSends, GatedId())), "every row sharing the private-area key should ship once the quest is held");
}

TEST_CASE("Quest gated placement continuous stream honors gate", "[map][map-runtime-quest-gate]")
{
    const std::vector<bahamut::map::ScriptActorSpawnDefinition> roster = {
        MakeRosterActor(kUngatedNumber, "Ungated", 0, false),
        MakeRosterActor(kGatedNumber, "Gated", kGateQuestId, false, 200.0),
    };
    const bahamut::map::ScriptActorSpawnDefinition& distant = roster[1];

    std::unique_ptr<GateHarness> noQuest = OpenGateSession({}, roster);
    BAHAMUT_REQUIRE(noQuest->ready, "continuous-stream session without the quest should log in");
    const bahamut::map::MapRuntimeResult withoutQuest =
        SendPositionUpdate(*noQuest, distant.position.x, distant.position.y, distant.position.z);
    BAHAMUT_REQUIRE(withoutQuest.Succeeded(), "continuous-stream approach without the quest should process");
    BAHAMUT_REQUIRE(!ShipsAddActor(withoutQuest, GatedId()), "the continuous stream should not deliver a gated placement without its quest");
    BAHAMUT_REQUIRE(!noQuest->Streamed(GatedId()), "the continuous stream should not record a withheld gated placement");
    noQuest.reset();

    HarnessOptions options;
    options.holdsQuest                = true;
    std::unique_ptr<GateHarness> held = OpenGateSession(options, roster);
    BAHAMUT_REQUIRE(held->ready, "continuous-stream session holding the quest should log in");
    BAHAMUT_REQUIRE(!ContainsAddActorFromSource(held->login.zoneInClientSends, GatedId()), "the far gated placement should wait for proximity even with the quest");
    const bahamut::map::MapRuntimeResult approach =
        SendPositionUpdate(*held, distant.position.x, distant.position.y, distant.position.z);
    BAHAMUT_REQUIRE(approach.Succeeded(), "continuous-stream approach holding the quest should process");
    BAHAMUT_REQUIRE(ContainsAddActorFromSource(approach.clientSends, GatedId()), "the continuous stream should deliver a gated placement to a session holding its quest");
    BAHAMUT_REQUIRE(held->Streamed(GatedId()), "the delivered gated placement should be recorded");
}

TEST_CASE("Quest gated placement despawns when quest is lost", "[map][map-runtime-quest-gate]")
{
    const std::vector<bahamut::map::ScriptActorSpawnDefinition> roster = {
        MakeRosterActor(kUngatedNumber, "Ungated", 0, false),
        MakeRosterActor(kGatedNumber, "Gated", kGateQuestId, false),
    };
    HarnessOptions options;
    options.holdsQuest = true;

    // End-of-request pass: a chat request runs no position stream.
    std::unique_ptr<GateHarness> viaRefresh = OpenGateSession(options, roster);
    BAHAMUT_REQUIRE((viaRefresh->ready && viaRefresh->Streamed(GatedId())), "despawn fixture should start with the gated placement streamed");
    viaRefresh->DropQuest();
    viaRefresh->Session()->pendingActorSpawnHookRefresh = true;
    const bahamut::map::MapRuntimeResult refreshResult  = SendChat(*viaRefresh);
    BAHAMUT_REQUIRE(refreshResult.Succeeded(), "despawn chat request should process");
    BAHAMUT_REQUIRE(ShipsRemoveActor(refreshResult, GatedId()), "losing the quest should remove the gated placement at the end of the request");
    BAHAMUT_REQUIRE(!ShipsRemoveActor(refreshResult, UngatedId()), "losing the quest should not remove an ungated placement");
    BAHAMUT_REQUIRE((!viaRefresh->Streamed(GatedId()) && viaRefresh->Streamed(UngatedId())), "the despawned placement should leave the streamed record and the ungated one stay");
    viaRefresh.reset();

    // Position pass: no refresh flag, so only the stream's own despawn call can remove it.
    std::unique_ptr<GateHarness> viaStream = OpenGateSession(options, roster);
    BAHAMUT_REQUIRE((viaStream->ready && viaStream->Streamed(GatedId())), "stream despawn fixture should start with the gated placement streamed");
    viaStream->DropQuest();
    const bahamut::map::CharacterPosition position = viaStream->Session()->character->position;
    const bahamut::map::MapRuntimeResult  moveResult =
        SendPositionUpdate(*viaStream, position.x, position.y, position.z);
    BAHAMUT_REQUIRE(moveResult.Succeeded(), "despawn position update should process");
    BAHAMUT_REQUIRE(ShipsRemoveActor(moveResult, GatedId()), "a position update should despawn a placement whose quest was lost");
    BAHAMUT_REQUIRE(!viaStream->Streamed(GatedId()), "the stream-despawned placement should leave the record");
}

TEST_CASE("Quest gated placement despawn waits for open event", "[map][map-runtime-quest-gate]")
{
    const std::vector<bahamut::map::ScriptActorSpawnDefinition> roster = {
        MakeRosterActor(kUngatedNumber, "Ungated", 0, false),
        MakeRosterActor(kGatedNumber, "Gated", kGateQuestId, false),
    };
    HarnessOptions options;
    options.holdsQuest                   = true;
    std::unique_ptr<GateHarness> harness = OpenGateSession(options, roster);
    BAHAMUT_REQUIRE((harness->ready && harness->Streamed(GatedId())), "event-wait fixture should start with the gated placement streamed");

    bahamut::map::MapSession* session = harness->Session();
    session->currentEventOwner        = UngatedId();
    session->currentEventName         = "talkDefault";
    harness->DropQuest();
    session->pendingActorSpawnHookRefresh = true;

    const bahamut::map::MapRuntimeResult duringEvent = SendChat(*harness);
    BAHAMUT_REQUIRE(duringEvent.Succeeded(), "event-wait chat request should process");
    BAHAMUT_REQUIRE(!ShipsRemoveActor(duringEvent, GatedId()), "an open event should defer the despawn");
    BAHAMUT_REQUIRE(harness->Streamed(GatedId()), "a deferred despawn should leave the placement recorded");

    session                    = harness->Session();
    session->currentEventOwner = 0;
    session->currentEventName.clear();
    const bahamut::map::CharacterPosition position = session->character->position;
    const bahamut::map::MapRuntimeResult  afterEvent =
        SendPositionUpdate(*harness, position.x, position.y, position.z);
    BAHAMUT_REQUIRE(afterEvent.Succeeded(), "post-event position update should process");
    BAHAMUT_REQUIRE(ShipsRemoveActor(afterEvent, GatedId()), "the deferred despawn should run on the first update after the event ends");
}

TEST_CASE("Quest gated placement streams when quest is accepted", "[map][map-runtime-quest-gate]")
{
    const std::vector<bahamut::map::ScriptActorSpawnDefinition> nearRoster = {
        MakeRosterActor(kGatedNumber, "Gated", kGateQuestId, false),
    };

    // Public session: accepted inside the radius streams at the end of the request.
    std::unique_ptr<GateHarness> publicNear = OpenGateSession({}, nearRoster);
    BAHAMUT_REQUIRE((publicNear->ready && !publicNear->Streamed(GatedId())), "accept fixture should start without the gated placement");
    publicNear->GrantQuest();
    publicNear->Session()->pendingActorSpawnHookRefresh = true;
    const bahamut::map::MapRuntimeResult accepted       = SendChat(*publicNear);
    BAHAMUT_REQUIRE(accepted.Succeeded(), "accept chat request should process");
    BAHAMUT_REQUIRE(ContainsAddActorFromSource(accepted.clientSends, GatedId()), "accepting the quest should stream its gated placement in the same request");
    BAHAMUT_REQUIRE(publicNear->Streamed(GatedId()), "the accepted placement should be recorded");
    publicNear.reset();

    // Public session: the stream radius still applies to an accepted quest.
    const std::vector<bahamut::map::ScriptActorSpawnDefinition> farRoster = {
        MakeRosterActor(kGatedNumber, "Gated", kGateQuestId, false, 200.0),
    };
    std::unique_ptr<GateHarness> publicFar = OpenGateSession({}, farRoster);
    BAHAMUT_REQUIRE(publicFar->ready, "far accept fixture should log in");
    publicFar->GrantQuest();
    publicFar->Session()->pendingActorSpawnHookRefresh = true;
    const bahamut::map::MapRuntimeResult farAccepted   = SendChat(*publicFar);
    BAHAMUT_REQUIRE(farAccepted.Succeeded(), "far accept chat request should process");
    BAHAMUT_REQUIRE((!ContainsAddActorFromSource(farAccepted.clientSends, GatedId()) && !publicFar->Streamed(GatedId())), "an accepted quest should not stream a placement outside the radius");
    publicFar.reset();

    // Private area: no proximity filter, even for a distant placement.
    const std::vector<bahamut::map::ScriptActorSpawnDefinition> areaRoster = {
        MakeRosterActor(kGatedNumber, "Gated", kGateQuestId, true, 200.0),
    };
    HarnessOptions options;
    options.privateArea                 = true;
    std::unique_ptr<GateHarness> inArea = OpenGateSession(options, areaRoster);
    BAHAMUT_REQUIRE((inArea->ready && !inArea->Streamed(GatedId())), "private-area accept fixture should start without the gated placement");
    inArea->GrantQuest();
    inArea->Session()->pendingActorSpawnHookRefresh   = true;
    const bahamut::map::MapRuntimeResult areaAccepted = SendChat(*inArea);
    BAHAMUT_REQUIRE(areaAccepted.Succeeded(), "private-area accept chat request should process");
    BAHAMUT_REQUIRE((ContainsAddActorFromSource(areaAccepted.clientSends, GatedId()) && inArea->Streamed(GatedId())), "accepting the quest should stream a private-area placement without a radius");
}

TEST_CASE("Quest gated actor cannot start talk event", "[map][map-runtime-quest-gate]")
{
    const std::vector<bahamut::map::ScriptActorSpawnDefinition> roster = {
        MakeRosterActor(kGatedNumber, "Gated", kGateQuestId, false),
    };

    const auto startTalk = [&roster](bool holdsQuest) -> int
    {
        HarnessOptions options;
        options.holdsQuest                   = holdsQuest;
        options.withLuaRuntime               = true;
        std::unique_ptr<GateHarness> harness = OpenGateSession(options, roster);
        if (!harness->ready)
        {
            return -1;
        }

        std::optional<bahamut::protocol::SubPacket> eventStart =
            BuildEventStartPacket(0x100, 0x100, GatedId(), 0, 0, 1, "talkDefault", { 0x0F });
        if (!eventStart.has_value())
        {
            return -1;
        }
        const bahamut::map::MapRuntimeResult result = ProcessClientPacket(*harness->runtime, *eventStart);
        const bool                           sawEnd =
            std::any_of(
                result.clientSends.begin(),
                result.clientSends.end(),
                [](const bahamut::protocol::SubPacket& packet)
                {
                    return HasOpcode(packet, bahamut::protocol::MapServerOpcode::EndEvent);
                });
        // An accepted start records an event state for the owner. A released one sends EndEvent
        // before any state is recorded.
        const bool started = std::any_of(
            result.eventStates.begin(),
            result.eventStates.end(),
            [](const bahamut::map::MapRuntimeEventState& state)
            {
                return state.kind == bahamut::map::MapRuntimeEventStateKind::Started &&
                       state.ownerActorId == GatedId();
            });
        if (started)
        {
            return 1;
        }
        if (sawEnd)
        {
            return 0;
        }
        return -1;
    };

    BAHAMUT_REQUIRE(startTalk(true) == 1, "a session holding the quest should start a talk event on the gated actor");
    BAHAMUT_REQUIRE(startTalk(false) == 0, "a session without the quest should have the gated actor's talk event released");
}

TEST_CASE("Two quest placement stays while either quest is held", "[map][map-runtime-quest-gate]")
{
    std::vector<bahamut::map::ScriptActorSpawnDefinition> roster = {
        MakeRosterActor(kGatedNumber, "Gated", kGateQuestId, false),
    };
    roster[0].requiredQuestIds.push_back(kOtherQuestId);

    const auto refresh = [](GateHarness& harness)
    {
        harness.Session()->pendingActorSpawnHookRefresh = true;
        const bahamut::map::MapRuntimeResult result     = SendChat(harness);
        BAHAMUT_REQUIRE(result.Succeeded(), "two-quest chat request should process");
        return result;
    };

    for (const std::uint32_t first : { kGateQuestId, kOtherQuestId })
    {
        const std::uint32_t second = first == kGateQuestId ? kOtherQuestId : kGateQuestId;

        HarnessOptions options;
        options.withLuaRuntime               = true;
        std::unique_ptr<GateHarness> harness = OpenGateSession(options, roster);
        BAHAMUT_REQUIRE((harness->ready && !harness->Streamed(GatedId())), "two-quest fixture should start without the gated placement");

        harness->GrantQuest(first);
        BAHAMUT_REQUIRE(ContainsAddActorFromSource(refresh(*harness).clientSends, GatedId()), "either quest alone should stream the placement");

        harness->GrantQuest(second);
        (void)refresh(*harness);
        harness->DropQuest(first);
        BAHAMUT_REQUIRE(!ShipsRemoveActor(refresh(*harness), GatedId()), "losing one quest should keep the placement");
        BAHAMUT_REQUIRE(harness->Streamed(GatedId()), "the kept placement should stay recorded");

        harness->DropQuest(second);
        BAHAMUT_REQUIRE(ShipsRemoveActor(refresh(*harness), GatedId()), "losing both quests should remove the placement");
        BAHAMUT_REQUIRE(!harness->Streamed(GatedId()), "the removed placement should leave the record");

        std::optional<bahamut::protocol::SubPacket> eventStart =
            BuildEventStartPacket(0x100, 0x100, GatedId(), 0, 0, 1, "talkDefault", { 0x0F });
        BAHAMUT_REQUIRE(eventStart.has_value(), "two-quest event packet should build");
        const bahamut::map::MapRuntimeResult talk = ProcessClientPacket(*harness->runtime, *eventStart);
        BAHAMUT_REQUIRE(std::any_of(talk.clientSends.begin(), talk.clientSends.end(), [](const bahamut::protocol::SubPacket& packet)
                                    {
                                        return HasOpcode(packet, bahamut::protocol::MapServerOpcode::EndEvent);
                                    }),
                        "a closed two-quest gate should release the talk event");
        BAHAMUT_REQUIRE(std::none_of(talk.eventStates.begin(), talk.eventStates.end(), [](const bahamut::map::MapRuntimeEventState& state)
                                     {
                                         return state.kind == bahamut::map::MapRuntimeEventStateKind::Started;
                                     }),
                        "a closed two-quest gate should record no started event");
    }
}

TEST_CASE("World manager spawn actor clears placement gate", "[map][map-runtime-quest-gate]")
{
    std::vector<bahamut::map::ScriptActorSpawnDefinition> roster = {
        MakeRosterActor(kUngatedNumber, "Ungated", 0, false),
        MakeRosterActor(kGatedNumber, "Gated", kGateQuestId, false),
    };
    // The spawn copies the first roster row of its class, so the gated row needs a class of its own.
    roster[1].actorClassId += 100000;
    HarnessOptions options;
    options.withLuaRuntime               = true;
    std::unique_ptr<GateHarness> harness = OpenGateSession(options, roster);
    BAHAMUT_REQUIRE(harness->ready, "world-manager gate fixture should log in");

    // Spawn a copy of the gated row's class from an event hook, as a script would.
    bahamut::map::MapLuaRuntimeAction spawn;
    spawn.kind                               = bahamut::map::MapLuaRuntimeActionKind::WorldManagerSpawnActor;
    spawn.contentActorClassId                = roster[1].actorClassId;
    spawn.contentActorPosition               = harness->Session()->character->position;
    harness->luaRuntime->eventHookExecuted   = true;
    harness->luaRuntime->eventRuntimeActions = { spawn };

    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x100, UngatedId(), 0, 0, 2, "talkDefault", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "world-manager gate event packet should build");
    const std::vector<std::uint32_t>     before  = harness->Session()->streamedActorIds;
    const bahamut::map::MapRuntimeResult spawned = ProcessClientPacket(*harness->runtime, *eventStart);
    BAHAMUT_REQUIRE(spawned.Succeeded(), "world-manager spawn event should process");

    bahamut::map::MapSession*    session = harness->Session();
    std::optional<std::uint32_t> copyId;
    for (const std::uint32_t actorId : session->streamedActorIds)
    {
        if (std::find(before.begin(), before.end(), actorId) == before.end() &&
            ContainsAddActorFromSource(spawned.clientSends, actorId))
        {
            copyId = actorId;
        }
    }
    BAHAMUT_REQUIRE(copyId.has_value(), "the spawn action should stream a copy of the gated class");

    // A re-stream is the observable difference: a copy that kept the gate would be withheld.
    std::erase(session->streamedActorIds, *copyId);
    const bahamut::map::CharacterPosition position = session->character->position;
    const bahamut::map::MapRuntimeResult  restream =
        SendPositionUpdate(*harness, position.x, position.y, position.z);
    BAHAMUT_REQUIRE(restream.Succeeded(), "world-manager gate position update should process");
    BAHAMUT_REQUIRE(ContainsAddActorFromSource(restream.clientSends, *copyId), "a spawned copy of a gated class should stream to a session without the quest");
}

TEST_CASE("Production seed gates the Com0g6 Echo rows and leaves the Man0g1 Echo row ungated", "[map][map-runtime-quest-gate]")
{
    constexpr std::uint32_t                                     kEchoZoneId = 206;
    const std::vector<bahamut::map::ScriptActorSpawnDefinition> definitions =
        bahamut::test::ProductionActorSpawnDefinitions(kEchoZoneId);

    std::size_t gatedInZone = 0;
    for (const bahamut::map::ScriptActorSpawnDefinition& actor : definitions)
    {
        gatedInZone += actor.requiredQuestIds.empty() ? 0U : 1U;
    }

    const auto find = [&definitions](std::string_view uniqueId) -> const bahamut::map::ScriptActorSpawnDefinition*
    {
        for (const bahamut::map::ScriptActorSpawnDefinition& actor : definitions)
        {
            if (actor.uniqueId == uniqueId)
            {
                return &actor;
            }
        }
        return nullptr;
    };
    const bahamut::map::ScriptActorSpawnDefinition* lewin = find("Com0g6_Lewin");
    const bahamut::map::ScriptActorSpawnDefinition* cid   = find("Com0g6_Cid");
    const bahamut::map::ScriptActorSpawnDefinition* yda   = find("Man0g1_Yda_Echo");
    BAHAMUT_REQUIRE((lewin != nullptr && cid != nullptr && yda != nullptr), "the Echo placements should exist in the production roster");

    // Beyond the Com0g6 pair, the owned roster gates the Com0l6 Limsa Cid, the
    // seven Com0u6 landing cast rows and the 139 quest-staging rows, 14 of them
    // in Gridania.
    bahamut::map::QueryScriptActors                 repository;
    const bahamut::map::ActorSpawnDefinitionsResult all =
        repository.GetActorSpawnDefinitions(bahamut::test::ProductionZoneRegistry());
    BAHAMUT_REQUIRE(all.Succeeded(), "the full production spawn query should succeed");
    const std::size_t gatedEverywhere = static_cast<std::size_t>(std::count_if(
        all.definitions.begin(),
        all.definitions.end(),
        [](const bahamut::map::ScriptActorSpawnDefinition& actor)
        {
            return !actor.requiredQuestIds.empty();
        }));

    const std::vector<std::uint32_t> echoGate{ kGateQuestId };
    BAHAMUT_REQUIRE((lewin->requiredQuestIds == echoGate && cid->requiredQuestIds == echoGate), "Com0g6 Lewin and Cid should carry the Com0g6 quest gate");
    BAHAMUT_REQUIRE((lewin->privateAreaName == kPrivateAreaName && lewin->privateAreaLevel == 0 && cid->privateAreaName == kPrivateAreaName && cid->privateAreaLevel == 0 && yda->privateAreaName == kPrivateAreaName && yda->privateAreaLevel == 0), "the gated rows should share the Echo's private-area key");
    BAHAMUT_REQUIRE((gatedInZone == 16 && gatedEverywhere == 149), "the production seed should gate the two Com0g6 placements, the Com0l6 Limsa Cid, seven Com0u6 and 139 quest-staging rows");
    for (const bahamut::map::ScriptActorSpawnDefinition& actor : definitions)
    {
        if (actor.uniqueId.starts_with("Man0g1_") && actor.uniqueId.ends_with("_Echo"))
        {
            BAHAMUT_REQUIRE(actor.requiredQuestIds.empty(), "a Man0g1 Echo row should stay ungated");
        }
    }

    // Zone-in inside the shared key: the Echo streams for everyone, Lewin and Cid only for Com0g6.
    for (const bool holdsQuest : { false, true })
    {
        auto                        harness   = std::make_unique<GateHarness>();
        bahamut::map::CharacterCore character = bahamut::test::MakeTestCharacter(2, 0x100, "Aldric");
        character.currentZoneId               = kEchoZoneId;
        character.currentPrivateArea          = std::string(kPrivateAreaName);
        character.currentPrivateAreaType      = 0;
        if (holdsQuest)
        {
            character.scenarioQuests.push_back(MakeGateQuestRow());
        }
        harness->character.emplace(bahamut::test::TestChar::Create(std::move(character)));
        harness->runtime = std::make_unique<bahamut::map::SeededMapRuntime>(harness->zoneRegistry);
        harness->runtime->SetForcedInstanceActorSpawn(definitions);

        std::optional<bahamut::protocol::SubPacket> loginPacket = BuildLanguageCodePacket(0x100, 1);
        std::optional<std::vector<std::uint8_t>>    bytes =
            loginPacket.has_value() ? MakeStream({ *loginPacket }) : std::nullopt;
        BAHAMUT_REQUIRE(bytes.has_value(), "production Echo login stream should build");
        harness->login = RunControlThenClientStream(
            *harness->runtime,
            harness->runtime->ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
            *bytes);
        BAHAMUT_REQUIRE(harness->login.Succeeded(), "production Echo login should process");
        BAHAMUT_REQUIRE(ContainsAddActorFromSource(harness->login.zoneInClientSends, yda->actorId), "the Man0g1 Echo should stream whether or not the quest is held");
        BAHAMUT_REQUIRE((ContainsAddActorFromSource(harness->login.zoneInClientSends, lewin->actorId) == holdsQuest && ContainsAddActorFromSource(harness->login.zoneInClientSends, cid->actorId) == holdsQuest), "Lewin and Cid should stream only to a session holding Com0g6");
    }
}
