#include <catch2/catch_test_macros.hpp>

// Actor onSpawn dispatch: the offer/section overhead marker (0x00E3) is
// produced only by bahamut.questDispatch.applySpawnGraphic, which only an
// actor script's onSpawn reaches. These cases drive the real Lua runtime so a
// missing dispatch shows up as a missing marker rather than a mocked call.

#include "harness/require.h"
#include "harness/starter_actions.h"
#include "map_runtime_tests_common.h"

#include "actor/script/script_actor_lookup.h"
#include "harness/lua_content_behavior_harness.h"
#include "lua/lua_host.h"
#include "lua/lua_host_runtime.h"

namespace
{

constexpr std::uint32_t    kLimsaZoneId                = 133;
constexpr std::string_view kLimsaZoneName              = "sea0Town01";
constexpr std::uint32_t    kBaderonClassId             = 1000137;
constexpr std::uint32_t    kBaderonActorNumber         = 23;
constexpr std::uint32_t    kShapelessMelodyQuestId     = 110001;
constexpr std::uint32_t    kTreasuresOfTheMainQuestId  = 110002;
constexpr std::uint32_t    kLegendsAdriftQuestId       = 110003;
constexpr std::uint32_t    kLegendsAdriftOfferLevel    = 8;
constexpr std::uint32_t    kNeverTheTwainQuestId       = 110004;
constexpr std::uint32_t    kNeverTheTwainOfferLevel    = 13;
constexpr std::uint32_t    kLegendsAdriftTurnInPhase   = 122;
constexpr std::uint32_t    kWhatAPirateWantsOfferLevel = 15;

std::uint32_t BaderonActorId()
{
    return bahamut::map::MakeNpcActorId(kLimsaZoneId, kBaderonActorNumber);
}

bahamut::map::ScriptActorSpawnDefinition MakeBaderonSpawn()
{
    bahamut::map::ScriptActorSpawnDefinition actor;
    actor.actorId      = BaderonActorId();
    actor.actorNumber  = kBaderonActorNumber;
    actor.actorClassId = kBaderonClassId;
    actor.uniqueId     = "Baderon";
    actor.zoneId       = kLimsaZoneId;
    actor.zoneName     = std::string(kLimsaZoneName);
    actor.classPath    = "/Chara/Npc/Populace/PopulaceStandard";
    actor.className    = "PopulaceStandard";
    return actor;
}

std::vector<bahamut::map::MapLuaStaticActorEntry> MakeBaderonScriptActors()
{
    bahamut::map::MapLuaStaticActorEntry entry;
    entry.actorId      = BaderonActorId();
    entry.actorName    = "Baderon";
    entry.actorClassId = kBaderonClassId;
    entry.classPath    = "/Chara/Npc/Populace/PopulaceStandard";
    entry.className    = "PopulaceStandard";
    return { std::move(entry) };
}

// The quest complete GM command and the offer scenes resolve their quest
// actor through the static actor table.
std::vector<bahamut::map::MapLuaStaticActorEntry> MakeQuestStaticActors()
{
    bahamut::map::MapLuaStaticActorEntry treasuresOfTheMain;
    treasuresOfTheMain.actorId =
        bahamut::map::kCharacterScenarioQuestPrefix | kTreasuresOfTheMainQuestId;
    treasuresOfTheMain.actorName = "Man0l1";
    treasuresOfTheMain.classPath = "/Quest/man/Man0l1";
    treasuresOfTheMain.className = "Man0l1";
    treasuresOfTheMain.isQuest   = true;

    bahamut::map::MapLuaStaticActorEntry legendsAdrift;
    legendsAdrift.actorId =
        bahamut::map::kCharacterScenarioQuestPrefix | kLegendsAdriftQuestId;
    legendsAdrift.actorName = "Man1l0";
    legendsAdrift.classPath = "/Quest/man/Man1l0";
    legendsAdrift.className = "Man1l0";
    legendsAdrift.isQuest   = true;

    bahamut::map::MapLuaStaticActorEntry neverTheTwain;
    neverTheTwain.actorId =
        bahamut::map::kCharacterScenarioQuestPrefix | kNeverTheTwainQuestId;
    neverTheTwain.actorName = "Man2l0";
    neverTheTwain.classPath = "/Quest/man/Man2l0";
    neverTheTwain.className = "Man2l0";
    neverTheTwain.isQuest   = true;

    return { std::move(treasuresOfTheMain), std::move(legendsAdrift), std::move(neverTheTwain) };
}

std::vector<bahamut::map::MapLuaZoneEntry> MakeLimsaLuaZones()
{
    bahamut::map::MapLuaZoneEntry zone;
    zone.zoneId   = kLimsaZoneId;
    zone.zoneName = std::string(kLimsaZoneName);
    return { std::move(zone) };
}

bahamut::map::ZoneRegistry MakeLimsaZoneRegistry()
{
    bahamut::map::ZoneRegistry registry;
    (void)registry.AddZone(MakeZone(kLimsaZoneId, std::string(kLimsaZoneName)));
    return registry;
}

bahamut::map::CharacterCore MakeGladiatorInLimsa(std::uint16_t level)
{
    bahamut::map::CharacterCore character = MakeCharacter(kLimsaZoneId);
    character.parameters.mainSkill        = bahamut::ClassId::Gla;
    character.parameters.mainSkillLevel   = level;
    character.classLevels.gla             = level;
    character.gmLevel                     = 5;
    // A returning character: the first-login starter loadout is not under test.
    character.playTime = 1;
    return character;
}

struct QuestGraphicHit
{
    std::size_t  index = 0;
    std::int32_t code  = 0;
};

std::vector<QuestGraphicHit> QuestGraphicsFrom(
    std::span<const bahamut::protocol::SubPacket> packets,
    std::uint32_t                                 actorId)
{
    std::vector<QuestGraphicHit> hits;
    for (std::size_t index = 0; index < packets.size(); ++index)
    {
        const bahamut::protocol::SubPacket& packet = packets[index];
        if (!HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorQuestGraphic) ||
            packet.header.sourceId != actorId || packet.payload.size() < 4)
        {
            continue;
        }
        hits.push_back({ index, static_cast<std::int32_t>(ReadUInt32At(packet.payload, 0)) });
    }
    return hits;
}

bool ContainsQuestGraphic(
    std::span<const bahamut::protocol::SubPacket> packets,
    std::uint32_t                                 actorId,
    std::int32_t                                  code)
{
    for (const QuestGraphicHit& hit : QuestGraphicsFrom(packets, actorId))
    {
        if (hit.code == code)
        {
            return true;
        }
    }
    return false;
}

std::optional<bahamut::protocol::SubPacket> BuildChatMessagePacket(
    std::uint32_t    sessionId,
    std::string_view message)
{
    bahamut::protocol::ByteWriter payload(
        bahamut::protocol::map::kChatMessagePrefixSize +
        bahamut::protocol::map::kChatMessageTextSize);
    if (!payload.WriteUInt64(0) || !payload.WriteFloat32(0.0F) ||
        !payload.WriteFloat32(0.0F) || !payload.WriteFloat32(0.0F) ||
        !payload.WriteFloat32(0.0F) ||
        !payload.WriteUInt32(bahamut::protocol::map::kMessageTypeGeneralInfo) ||
        !WriteString(payload, message) || !payload.WriteUInt8(0))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Chat),
        sessionId,
        payload.Bytes());
}

// A spawn pass whose one recorded action the runtime always rejects. It stands
// in for a content script whose onSpawn records something the action apply
// refuses, which is what makes the deferred marker pass fail after the request
// it decorates has already saved.
class RejectedSpawnActionRuntime final : public bahamut::map::IMapLuaRuntime
{
public:
    bahamut::map::MapLuaRuntimeStatus CallPlayerHook(
        bahamut::map::MapLuaHookKind hook,
        bahamut::map::MapSession&    session,
        std::uint32_t                zoneId,
        std::string_view             zoneName) override
    {
        // Arms the deferred pass the way a class level change or a quest
        // completion does, without needing either to reach the database.
        session.pendingActorSpawnHookRefresh = true;

        bahamut::map::MapLuaRuntimeStatus status;
        status.hook        = hook;
        status.sessionId   = session.sessionId;
        status.characterId = session.character.has_value() ? session.character->id : 0;
        status.zoneId      = zoneId;
        status.zoneName    = std::string(zoneName);
        return status;
    }

    bahamut::map::MapLuaRuntimeStatus CallActorSpawnHooks(
        bahamut::map::MapSession&      session,
        std::uint32_t                  zoneId,
        std::string_view               zoneName,
        std::span<const std::uint32_t> actorIds) override
    {
        bahamut::map::MapLuaRuntimeStatus status;
        status.hook         = bahamut::map::MapLuaHookKind::Actor;
        status.sessionId    = session.sessionId;
        status.characterId  = session.character.has_value() ? session.character->id : 0;
        status.zoneId       = zoneId;
        status.zoneName     = std::string(zoneName);
        status.scriptPath   = "zones/Limsa_Lominsa/npcs/Baderon";
        status.functionName = "onSpawn";
        status.executed     = !actorIds.empty();
        if (status.executed)
        {
            ++spawnPasses;
            bahamut::map::MapLuaRuntimeAction action;
            action.kind = bahamut::map::MapLuaRuntimeActionKind::InvalidGuildleveCall;
            status.runtimeActions.push_back(action);
        }
        return status;
    }

    std::size_t spawnPasses = 0;
};

// Login, the streamed Baderon spawn, and the ZoneInComplete ack the client
// sends once it has instantiated the burst.
struct LimsaSpawnFixture
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface;
    bahamut::map::ZoneRegistry                                zoneRegistry;
    bahamut::lua::LuaHost                                     host;
    bahamut::map::LuaHostMapRuntime                           luaRuntime;
    bahamut::map::SeededMapRuntime                            runtime;

    explicit LimsaSpawnFixture(bahamut::map::CharacterCore character)
    : characterInterface(std::move(character))
    , zoneRegistry(MakeLimsaZoneRegistry())
    , host(bahamut::tests::harness::ProjectScriptsRoot())
    , luaRuntime(
          host,
          MakeQuestStaticActors(),
          MakeBaderonScriptActors(),
          {},
          MakeLimsaLuaZones())
    , runtime(zoneRegistry, luaRuntime)
    {
        luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
        runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());
        runtime.SetLevelGrowth(MakeTestLevelGrowth());
        runtime.SetForcedInstanceActorSpawn({ MakeBaderonSpawn() });
    }

    void Login(bahamut::map::MapRuntimeResult& loginResult)
    {
        std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
        std::optional<std::vector<std::uint8_t>>    bytes =
            login.has_value() ? MakeStream({ *login }) : std::nullopt;
        BAHAMUT_REQUIRE(bytes.has_value(), "spawn hook login stream should build");

        loginResult = RunControlThenClientStream(
            runtime,
            runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
            *bytes);
        BAHAMUT_REQUIRE(loginResult.Succeeded(), "spawn hook login should process");
    }

    void ZoneInComplete(bahamut::map::MapRuntimeResult& ackResult)
    {
        std::optional<bahamut::protocol::SubPacket> ack = BuildZoneInCompletePacket(0x100, 1, 0);
        std::optional<std::vector<std::uint8_t>>    bytes =
            ack.has_value() ? MakeStream({ *ack }) : std::nullopt;
        BAHAMUT_REQUIRE(bytes.has_value(), "spawn hook zone-in ack stream should build");

        ackResult = runtime.ProcessClientPacketStream(*bytes);
        BAHAMUT_REQUIRE(ackResult.Succeeded(), "spawn hook zone-in ack should process");
    }

    [[nodiscard]] bahamut::map::MapRuntimeResult SendChat(std::string_view message)
    {
        std::optional<bahamut::protocol::SubPacket> chat = BuildChatMessagePacket(0x100, message);
        std::optional<std::vector<std::uint8_t>>    bytes =
            chat.has_value() ? MakeStream({ *chat }) : std::nullopt;
        if (!bytes.has_value())
        {
            bahamut::map::MapRuntimeResult failure;
            failure.error = bahamut::map::MapRuntimeError::PacketBuildFailed;
            return failure;
        }
        return runtime.ProcessClientPacketStream(*bytes);
    }
};

// Legends Adrift offers on Baderon at level 8 once Treasures of the Main
// is complete. Without an onSpawn dispatch the marker never reaches the client.
TEST_CASE("Zone in emits offer quest graphic for eligible NPC", "[map][map-runtime-spawn-hooks]")
{
    bahamut::map::CharacterCore character = MakeGladiatorInLimsa(kLegendsAdriftOfferLevel);
    character.completedQuests             = { kShapelessMelodyQuestId, kTreasuresOfTheMainQuestId };

    LimsaSpawnFixture              fixture(std::move(character));
    bahamut::map::MapRuntimeResult loginResult;
    bahamut::map::MapRuntimeResult ackResult;
    fixture.Login(loginResult);
    fixture.ZoneInComplete(ackResult);

    const bahamut::map::MapSession* session = fixture.runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && std::find(session->streamedActorIds.begin(), session->streamedActorIds.end(), BaderonActorId()) != session->streamedActorIds.end()), "zone-in should stream Baderon before any spawn hook runs");
    BAHAMUT_REQUIRE(ContainsQuestGraphic(ackResult.clientSends, BaderonActorId(), bahamut::protocol::map::kSetActorQuestGraphicQuest), "zone-in completion should emit Baderon's offer marker");
}

// The offer is level gated, so the marker has to appear on the level change
// rather than waiting for the next zone-in.
TEST_CASE("Set player level refreshes offer quest graphic", "[map][map-runtime-spawn-hooks]")
{
    bahamut::map::CharacterCore character =
        MakeGladiatorInLimsa(static_cast<std::uint16_t>(kLegendsAdriftOfferLevel - 1));
    character.completedQuests = { kShapelessMelodyQuestId, kTreasuresOfTheMainQuestId };

    LimsaSpawnFixture              fixture(std::move(character));
    bahamut::map::MapRuntimeResult loginResult;
    bahamut::map::MapRuntimeResult ackResult;
    fixture.Login(loginResult);
    fixture.ZoneInComplete(ackResult);

    bahamut::map::GmCommandRegistryLoadResult load = fixture.runtime.LoadGmCommands(fixture.host);
    BAHAMUT_REQUIRE(load.succeeded, "spawn hook fixture should load the project GM commands");

    BAHAMUT_REQUIRE(!ContainsQuestGraphic(ackResult.clientSends, BaderonActorId(), bahamut::protocol::map::kSetActorQuestGraphicQuest), "a below-level character should get no offer marker at zone-in");

    bahamut::map::MapRuntimeResult levelResult = fixture.SendChat("!setplayerlevel 8");

    BAHAMUT_REQUIRE(levelResult.Succeeded(), "setplayerlevel should process");
    BAHAMUT_REQUIRE(ContainsQuestGraphic(levelResult.clientSends, BaderonActorId(), bahamut::protocol::map::kSetActorQuestGraphicQuest), "crossing the offer's level gate should ship the offer marker");
}

// Completing Treasures of the Main swaps Baderon's turn-in marker for the
// follow-up quest's offer marker, and the offer must be the last word.
TEST_CASE("Complete quest refreshes follow up offer graphic", "[map][map-runtime-spawn-hooks]")
{
    bahamut::map::CharacterCore character = MakeGladiatorInLimsa(kLegendsAdriftOfferLevel);
    character.completedQuests             = { kShapelessMelodyQuestId };
    character.scenarioQuests.push_back({ 0, kTreasuresOfTheMainQuestId, "{}", 0, 92 });
    character.vars.push_back({ "Quest[110002]Prog", 92, 0 });

    LimsaSpawnFixture              fixture(std::move(character));
    bahamut::map::MapRuntimeResult loginResult;
    bahamut::map::MapRuntimeResult ackResult;
    fixture.Login(loginResult);
    fixture.ZoneInComplete(ackResult);

    bahamut::map::GmCommandRegistryLoadResult load = fixture.runtime.LoadGmCommands(fixture.host);
    BAHAMUT_REQUIRE(load.succeeded, "spawn hook fixture should load the project GM commands");

    BAHAMUT_REQUIRE(ContainsQuestGraphic(ackResult.clientSends, BaderonActorId(), bahamut::protocol::map::kSetActorQuestGraphicQuestImportant), "the owned quest's final phase should mark Baderon as the turn-in");

    bahamut::map::MapRuntimeResult completeResult =
        fixture.SendChat("!quest complete 110002");
    const std::vector<QuestGraphicHit> hits =
        QuestGraphicsFrom(completeResult.clientSends, BaderonActorId());
    // The completion message opens the completion's own packet run. The ENpc
    // clear would be the sharper anchor, but it only ships for ENpcs a live
    // sequence swap left stale, and a hydrated quest has none.
    const std::optional<std::size_t> completionMessageIndex = FindOpcodeIndex(
        completeResult.clientSends,
        bahamut::protocol::MapServerOpcode::GameMessageWithoutActor2);

    BAHAMUT_REQUIRE(completeResult.Succeeded(), "quest complete should process");
    BAHAMUT_REQUIRE((!hits.empty() && hits.back().code == bahamut::protocol::map::kSetActorQuestGraphicQuest), "completion should leave the follow-up offer marker on Baderon");
    BAHAMUT_REQUIRE((completionMessageIndex.has_value() && hits.back().index > *completionMessageIndex), "the re-derived offer marker must trail the completion's own "
                                                                                                         "packets so a clear cannot overwrite it");
}

// A character parked at the Legends Adrift turn-in phase.
bahamut::map::CharacterCore MakeLegendsAdriftTurnInCharacter(std::uint16_t level)
{
    bahamut::map::CharacterCore character = MakeGladiatorInLimsa(level);
    character.completedQuests             = { kShapelessMelodyQuestId, kTreasuresOfTheMainQuestId };
    character.scenarioQuests.push_back({ 0, kLegendsAdriftQuestId, "{}", 0, kLegendsAdriftTurnInPhase });
    character.vars.push_back({ "Quest[110003]Prog", kLegendsAdriftTurnInPhase, 0 });
    return character;
}

struct LegendsAdriftTurnInRun
{
    bahamut::map::MapRuntimeResult ackResult;
    bahamut::map::MapRuntimeResult completeResult;
    std::vector<QuestGraphicHit>   hits;
    std::optional<std::size_t>     completionMessageIndex;
};

// Log in at the turn-in phase, then complete Legends Adrift through the same
// PlayerCompleteQuest action the turn-in scene records.
void CompleteLegendsAdrift(LimsaSpawnFixture& fixture, LegendsAdriftTurnInRun& run)
{
    bahamut::map::MapRuntimeResult loginResult;
    fixture.Login(loginResult);
    fixture.ZoneInComplete(run.ackResult);

    bahamut::map::GmCommandRegistryLoadResult load = fixture.runtime.LoadGmCommands(fixture.host);
    BAHAMUT_REQUIRE(load.succeeded, "spawn hook fixture should load the project GM commands");

    BAHAMUT_REQUIRE(ContainsQuestGraphic(run.ackResult.clientSends, BaderonActorId(), bahamut::protocol::map::kSetActorQuestGraphicQuestImportant), "the Legends Adrift turn-in phase should mark Baderon as the turn-in");

    run.completeResult = fixture.SendChat("!quest complete 110003");
    BAHAMUT_REQUIRE(run.completeResult.Succeeded(), "quest complete 110003 should process");

    run.hits                   = QuestGraphicsFrom(run.completeResult.clientSends, BaderonActorId());
    run.completionMessageIndex = FindOpcodeIndex(
        run.completeResult.clientSends,
        bahamut::protocol::MapServerOpcode::GameMessageWithoutActor2);
}

std::optional<LegendsAdriftTurnInRun> CompleteLegendsAdriftAtLevel(std::uint16_t level)
{
    LimsaSpawnFixture      fixture(MakeLegendsAdriftTurnInCharacter(level));
    LegendsAdriftTurnInRun run;
    CompleteLegendsAdrift(fixture, run);

    return run;
}

// delegateEvent ships as RunEventFunction carrying the scene name as a
// NUL-terminated Lua string parameter.
bool ContainsDelegatedEvent(
    std::span<const bahamut::protocol::SubPacket> packets,
    std::string_view                              sceneName)
{
    std::string terminated(sceneName);
    terminated.push_back('\0');
    for (const bahamut::protocol::SubPacket& packet : packets)
    {
        if (!HasOpcode(packet, bahamut::protocol::MapServerOpcode::RunEventFunction))
        {
            continue;
        }

        const std::string_view payload(
            reinterpret_cast<const char*>(packet.payload.data()), packet.payload.size());
        if (payload.find(terminated) != std::string_view::npos)
        {
            return true;
        }
    }
    return false;
}

// Completing Legends Adrift at level 13 hands Baderon straight to Never the
// Twain Shall Meet: the offer marker ships in the completion's own request.
TEST_CASE("Completing Legends Adrift at the offer level leaves the Never the Twain marker on Baderon", "[map][map-runtime-spawn-hooks]")
{
    std::optional<LegendsAdriftTurnInRun> run =
        CompleteLegendsAdriftAtLevel(static_cast<std::uint16_t>(kNeverTheTwainOfferLevel));
    REQUIRE(run.has_value());

    BAHAMUT_REQUIRE((!run->hits.empty() && run->hits.back().code == bahamut::protocol::map::kSetActorQuestGraphicQuest), "completing Legends Adrift at level 13 should leave Never the Twain's offer marker on Baderon");
    BAHAMUT_REQUIRE((run->completionMessageIndex.has_value() && run->hits.back().index > *run->completionMessageIndex), "the Never the Twain offer marker must trail the completion's own packets");
}

// The completion leaves the Never the Twain offer marker on Baderon, the
// next talk opens its offer scene, and the accept adds the quest at its
// first phase and re-derives Baderon's marker in the same request.
void RunBaderonTalkAfterLegendsAdriftAcceptsNeverTheTwain(
    std::uint16_t    level,
    std::int32_t     graphicAfterAccept,
    std::string_view graphicAfterAcceptMessage)
{
    LimsaSpawnFixture      fixture(MakeLegendsAdriftTurnInCharacter(level));
    LegendsAdriftTurnInRun run;
    CompleteLegendsAdrift(fixture, run);

    BAHAMUT_REQUIRE((!run.hits.empty() && run.hits.back().code == bahamut::protocol::map::kSetActorQuestGraphicQuest), "completing Legends Adrift should leave an offer marker on Baderon");

    std::optional<bahamut::protocol::SubPacket> talk =
        BuildEventStartPacket(0x100, BaderonActorId(), BaderonActorId(), 0x410, 0x510, 1, "talkDefault", { 0x0F });
    std::optional<bahamut::protocol::SubPacket> reply =
        BuildEventUpdatePacket(0x100, BaderonActorId(), 0x411, 0x511, 0x611, 1, LuaNumberTail(1));
    BAHAMUT_REQUIRE((talk.has_value() && reply.has_value()), "Baderon talk packets should build");

    const bahamut::map::MapRuntimeResult talkResult = ProcessClientPacket(fixture.runtime, *talk);
    BAHAMUT_REQUIRE(talkResult.Succeeded(), "the Baderon talk after the completion should process");
    BAHAMUT_REQUIRE(ContainsDelegatedEvent(talkResult.clientSends, "processEvent000"), "the Baderon talk after the completion should open the Never the Twain offer scene");

    const bahamut::map::MapRuntimeResult acceptResult = ProcessClientPacket(fixture.runtime, *reply);
    const bahamut::map::MapSession*      session      = fixture.runtime.Sessions().GetSession(0x100);
    const bool                           accepted =
        session != nullptr && session->character.has_value() &&
        std::any_of(
            session->character->scenarioQuests.begin(),
            session->character->scenarioQuests.end(),
            [](const bahamut::map::CharacterScenarioQuest& quest)
            {
                return quest.questId == kNeverTheTwainQuestId && quest.currentPhase == 0;
            });
    const std::vector<QuestGraphicHit> acceptHits =
        QuestGraphicsFrom(acceptResult.clientSends, BaderonActorId());

    BAHAMUT_REQUIRE(acceptResult.Succeeded(), "closing the offer scene should process");
    BAHAMUT_REQUIRE(accepted, "closing the offer scene should add Never the Twain at its first phase");
    BAHAMUT_REQUIRE((session != nullptr && session->activeQuests.contains(kNeverTheTwainQuestId)), "the accepted quest should be live for same-hook ENpc refreshes");
    BAHAMUT_REQUIRE((!acceptHits.empty() && acceptHits.back().code == graphicAfterAccept), graphicAfterAcceptMessage);
}

TEST_CASE("Baderon talk after Legends Adrift accepts Never the Twain and clears the offer marker", "[map][map-runtime-spawn-hooks]")
{
    RunBaderonTalkAfterLegendsAdriftAcceptsNeverTheTwain(static_cast<std::uint16_t>(kNeverTheTwainOfferLevel), bahamut::protocol::map::kSetActorQuestGraphicNone, "accepting Never the Twain should clear Baderon's offer marker in the same request");
}

// What a Pirate Wants opens on Baderon at level 15. Its offer must not crowd
// out the main scenario follow-up on the same completion, and it takes the
// marker over only once the main scenario leg is accepted.
TEST_CASE("Baderon talk after Legends Adrift accepts Never the Twain and hands the marker to What a Pirate Wants", "[map][map-runtime-spawn-hooks]")
{
    RunBaderonTalkAfterLegendsAdriftAcceptsNeverTheTwain(static_cast<std::uint16_t>(kWhatAPirateWantsOfferLevel), bahamut::protocol::map::kSetActorQuestGraphicQuest, "accepting Never the Twain at level 15 should hand Baderon's marker to What a Pirate Wants");
}

// One level under the gate the completion offers nothing on Baderon.
TEST_CASE("Completing Legends Adrift one level below the gate leaves no offer marker on Baderon", "[map][map-runtime-spawn-hooks]")
{
    std::optional<LegendsAdriftTurnInRun> run =
        CompleteLegendsAdriftAtLevel(static_cast<std::uint16_t>(kNeverTheTwainOfferLevel - 1));
    REQUIRE(run.has_value());

    BAHAMUT_REQUIRE(run->completionMessageIndex.has_value(), "the level 12 completion should still run");
    BAHAMUT_REQUIRE(!ContainsQuestGraphic(run->completeResult.clientSends, BaderonActorId(), bahamut::protocol::map::kSetActorQuestGraphicQuest), "a level 12 character must get no Never the Twain offer marker on completion");
}

// The deferred marker pass runs after the request's own state changes have
// saved, and ipc_client drops backendSends and zone-in intents on any
// result error. A rejected action in that pass therefore must not become the
// request's error.
TEST_CASE("Deferred spawn hook rejection keeps request result", "[map][map-runtime-spawn-hooks]")
{
    bahamut::map::CharacterCore                               character = MakeGladiatorInLimsa(kLegendsAdriftOfferLevel);
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeLimsaZoneRegistry();
    RejectedSpawnActionRuntime                                luaRuntime;
    bahamut::map::SeededMapRuntime                            runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    runtime.SetLevelGrowth(MakeTestLevelGrowth());
    runtime.SetForcedInstanceActorSpawn({ MakeBaderonSpawn() });

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "rejected spawn action login stream should build");

    // Read the client stream's own result rather than a merge: the test
    // harness folds a second result's Lua diagnosis in only on an error, and
    // this request must not carry one.
    const bahamut::map::MapRuntimeResult controlResult =
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true });
    BAHAMUT_REQUIRE(controlResult.error == bahamut::map::MapRuntimeError::None, "rejected spawn action session begin should process");

    const bahamut::map::MapRuntimeResult loginResult =
        runtime.ProcessClientPacketStream(*bytes);

    BAHAMUT_REQUIRE(luaRuntime.spawnPasses != 0, "the deferred refresh should reach the actor spawn pass");
    BAHAMUT_REQUIRE(loginResult.error == bahamut::map::MapRuntimeError::None, "a rejected deferred marker pass must leave the request's error alone");
    BAHAMUT_REQUIRE(!loginResult.zoneInClientSends.empty(), "the request's own zone-in sends should survive the marker pass");
}

// The Forever Taken assembly: the path companion is a content-roster actor,
// which the script actor table never holds, so the spawn pass has to resolve
// it from the roster for the section's bubble to reach the client.
TEST_CASE("Content roster actor spawn hook emits section quest graphic", "[map][map-runtime-spawn-hooks]")
{
    constexpr std::uint32_t    kMerchantsWardZoneId      = 181;
    constexpr std::string_view kMerchantsWardZoneName    = "wil0Event01";
    constexpr std::uint32_t    kForeverTakenQuestId      = 110016;
    constexpr std::uint32_t    kForeverTakenAssemblyProg = 20;
    constexpr std::uint32_t    kPathCompanionClassId     = 1070001;

    bahamut::map::CharacterCore character = MakeCharacter(kMerchantsWardZoneId);
    character.gmLevel                     = 5;
    character.playTime                    = 1;
    character.scenarioQuests.push_back({ 0, kForeverTakenQuestId, "{}", 0, kForeverTakenAssemblyProg });
    character.vars.push_back({ "Quest[110016]Prog", kForeverTakenAssemblyProg, 0 });

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry;
    (void)zoneRegistry.AddZone(MakeZone(kMerchantsWardZoneId, std::string(kMerchantsWardZoneName)));
    bahamut::lua::LuaHost         host(bahamut::tests::harness::ProjectScriptsRoot());
    bahamut::map::MapLuaZoneEntry zone;
    zone.zoneId   = kMerchantsWardZoneId;
    zone.zoneName = std::string(kMerchantsWardZoneName);
    bahamut::map::LuaHostMapRuntime luaRuntime(host, {}, {}, {}, { zone });
    bahamut::map::SeededMapRuntime  runtime(zoneRegistry, luaRuntime);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    runtime.SetLevelGrowth(MakeTestLevelGrowth());

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    std::optional<std::vector<std::uint8_t>>    bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "content roster spawn hook login stream should build");

    const bahamut::map::MapRuntimeResult loginResult = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    BAHAMUT_REQUIRE(loginResult.Succeeded(), "content roster spawn hook login should process");

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "content roster spawn hook login should keep the character");

    const std::uint32_t companionActorId =
        bahamut::map::MakeContentBattleNpcActorId(kMerchantsWardZoneId, 0, 1);

    bahamut::map::MapContentActorState companion;
    companion.contentAreaId = 0;
    companion.actorNumber   = 1;
    companion.actorId       = companionActorId;
    companion.actorClassId  = kPathCompanionClassId;
    companion.uniqueId      = "Path_Companion";
    companion.position      = session->character->position;
    // The roster carries the spawn metadata's client path, not the raw class row.
    companion.classPath = bahamut::map::BuildScriptActorClientClassPath("/Chara/Npc/Populace/PopulaceSnpcStandard");
    companion.className = bahamut::map::BuildScriptActorClassName(companion.classPath);

    bahamut::map::MapContentAreaState area;
    area.contentAreaId   = 0;
    area.ownerSessionId  = 0x100;
    area.starterActorId  = 0x100;
    area.parentZoneId    = kMerchantsWardZoneId;
    area.areaName        = "SimpleContentMan30401";
    area.spawnedActorIds = { companionActorId };
    area.spawnedActors   = { companion };
    session->contentAreas.push_back(area);

    const std::array<std::uint32_t, 1>      streamed = { companionActorId };
    const bahamut::map::MapLuaRuntimeStatus status =
        luaRuntime.CallActorSpawnHooks(*session, kMerchantsWardZoneId, kMerchantsWardZoneName, streamed);

    bool marked = false;
    for (const bahamut::map::MapLuaRuntimeAction& action : status.runtimeActions)
    {
        if (action.kind == bahamut::map::MapLuaRuntimeActionKind::SetActorQuestGraphic &&
            action.actorId == companionActorId &&
            action.questGraphic == bahamut::protocol::map::kSetActorQuestGraphicQuest)
        {
            marked = true;
        }
    }

    BAHAMUT_REQUIRE(status.error == bahamut::map::MapLuaRuntimeError::None, "the content roster spawn pass should run without a Lua error");
    BAHAMUT_REQUIRE(status.executed, "the content roster actor should reach its template onSpawn");
    BAHAMUT_REQUIRE(marked, "the Forever Taken assembly section should mark the companion with the quest bubble");
}

} // namespace
