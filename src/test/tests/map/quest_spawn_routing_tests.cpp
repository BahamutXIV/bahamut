#include "map_lua_runtime_tests_common.h"

#include "common/db/fake_database.h"
#include "harness/test_application.h"
#include "harness/test_player.h"
#include "lua/lua_host.h"
#include "map/map_runtime_social.h"
#include "mob/mob_state.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/s2c/0x0136_set_event_status.h"
#include "protocol/game/s2c/game_message_variants.h"
#include "protocol/game/support/lua_params.h"
#include "settings.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <sol/sol.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace
{

struct ProductionRouteSpec
{
    std::string_view             label;
    std::uint32_t                zoneId = 0;
    std::string_view             uniqueId;
    std::uint32_t                actorClassId = 0;
    std::string_view             privateAreaName;
    std::uint32_t                privateAreaLevel = 0;
    std::uint8_t                 initialTown      = 0;
    std::uint32_t                questId          = 0;
    std::uint32_t                questPhase       = 0;
    std::uint8_t                 eventType        = 0;
    std::string_view             eventName;
    std::string_view             delegatedEvent;
    std::array<std::uint16_t, 4> counters{};
};

[[nodiscard]] bahamut::map::ScriptActorSpawnDefinition FindProductionActor(
    const ProductionRouteSpec& spec)
{
    const std::vector<bahamut::map::ScriptActorSpawnDefinition> actors =
        bahamut::test::ProductionActorSpawnDefinitions(spec.zoneId);
    const auto found = std::find_if(
        actors.begin(),
        actors.end(),
        [&spec](const bahamut::map::ScriptActorSpawnDefinition& actor)
        {
            return actor.uniqueId == spec.uniqueId &&
                   actor.privateAreaName == spec.privateAreaName &&
                   actor.privateAreaLevel == spec.privateAreaLevel;
        });

    REQUIRE(found != actors.end());
    return *found;
}

void ExerciseProductionRoute(const ProductionRouteSpec& spec)
{
    const bahamut::map::ScriptActorSpawnDefinition actor = FindProductionActor(spec);
    INFO(std::string("production spawn: ") + std::string(spec.uniqueId));

    CHECK(actor.zoneId == spec.zoneId);
    CHECK(actor.actorClassId == spec.actorClassId);
    CHECK(actor.privateAreaName == spec.privateAreaName);
    CHECK(actor.privateAreaLevel == spec.privateAreaLevel);
    CHECK(bahamut::test::ProductionScriptActorId(
              spec.zoneId,
              std::string(spec.uniqueId),
              std::string(spec.privateAreaName),
              spec.privateAreaLevel) == actor.actorId);

    bahamut::test::PlayerSpec player;
    player.sessionId              = 0x100;
    player.zoneId                 = spec.zoneId;
    player.name                   = std::string("QuestRoute_") + std::string(spec.label);
    player.initialTown            = spec.initialTown;
    player.currentPrivateArea     = spec.privateAreaName.empty()
                                        ? std::nullopt
                                        : std::optional<std::string>(std::string(spec.privateAreaName));
    player.currentPrivateAreaType = spec.privateAreaLevel;
    player.quests.push_back(
        { spec.questId, spec.questPhase, 0, spec.counters });

    bahamut::settings::Init(std::filesystem::current_path());
    bahamut::test::TestApplication application{ bahamut::test::ProductionMapStaticData() };
    bahamut::map::CharacterCore    character = bahamut::test::MakeTestCharacter(player);
    character.position                       = actor.position;
    character.vars.push_back(
        { "Quest[" + std::to_string(spec.questId) + "]Prog",
          static_cast<std::int32_t>(spec.questPhase),
          0U });
    application.RegisterCharacter(std::move(character));

    auto& runtime = application.Runtime();
    REQUIRE(runtime.ProcessSessionBegin({ player.sessionId, true }).Succeeded());

    const std::array<std::uint8_t, 8> language{ 0, 0, 0, 0, 1, 0, 0, 0 };
    const auto                        login = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Login),
        player.sessionId,
        language);
    REQUIRE(login.has_value());
    REQUIRE(bahamut::test::map_lua_runtime::ProcessClientSubPacket(runtime, *login).Succeeded());

    const auto eventStart = bahamut::test::map_lua_runtime::BuildEventStartPacket(
        player.sessionId,
        actor.actorId,
        actor.actorId,
        0x410,
        0x510,
        spec.eventType,
        spec.eventName,
        { 0x0F });
    REQUIRE(eventStart.has_value());

    const bahamut::map::MapRuntimeResult result =
        bahamut::test::map_lua_runtime::ProcessClientSubPacket(runtime, *eventStart);
    INFO(bahamut::map::ToString(result.error));
    REQUIRE(result.Succeeded());
    CHECK(result.luaRuntimeStatus.Succeeded());
    CHECK(bahamut::test::map_lua_runtime::ContainsRunEventFunction(
        result,
        spec.delegatedEvent));
}

} // namespace

TEST_CASE("main scenario Limsa routes the production Hob spawn", "[map][lua][quest][quest-spawn-routing]")
{
    ExerciseProductionRoute(
        { "LimsaHob",
          230,
          "Hob",
          1000151,
          "PrivateAreaMasterPast",
          1,
          1,
          110001,
          10,
          1,
          "talkDefault",
          "processEvent020_9" });
}

TEST_CASE("main scenario Gridania routes the production Farrimond spawn", "[map][lua][quest][quest-spawn-routing]")
{
    ExerciseProductionRoute(
        { "GridaniaFarrimond",
          155,
          "Farrimond",
          1000017,
          "PrivateAreaMasterPast",
          1,
          2,
          110005,
          10,
          1,
          "talkDefault",
          "processEvent020_4" });
}

TEST_CASE("main scenario Uldah routes the production Ascilia spawn", "[map][lua][quest][quest-spawn-routing]")
{
    ExerciseProductionRoute(
        { "UldahAscilia",
          184,
          "Ascilia",
          1000042,
          "",
          0,
          3,
          110009,
          0,
          1,
          "talkDefault",
          "processTtrNomal003" });
}

TEST_CASE("Souls Gone Wild routes both Conjurers Guild triggers", "[map][lua][quest][quest-spawn-routing]")
{
    for (const std::string_view uniqueId : { "Man0g1_Cnj_Trig", "Man0g1_Cnj_Trig_2" })
    {
        ExerciseProductionRoute(
            { "ConjurerDoor",
              206,
              uniqueId,
              1090200,
              "",
              0,
              2,
              110006,
              15,
              2,
              "pushDefault",
              "processEvent130",
              { 0, 1, 0, 0 } });
    }
}

TEST_CASE("Court in the Sands routes the production stairs trigger", "[map][lua][quest][quest-spawn-routing]")
{
    ExerciseProductionRoute(
        { "CourtStairs",
          209,
          "Man0u1_Stairs_Trig",
          1090286,
          "PrivateAreaMasterPast",
          6,
          3,
          110010,
          15,
          2,
          "pushDefault",
          "processEvent040",
          { 0, 4, 0, 0 } });
}

TEST_CASE("Court in the Sands routes the production stage trigger", "[map][lua][quest][quest-spawn-routing]")
{
    ExerciseProductionRoute(
        { "CourtStage",
          209,
          "Man0u1_Stage_Trig",
          1090288,
          "",
          0,
          3,
          110010,
          80,
          2,
          "pushDefault",
          "processEvent205" });
}

// Yda's scene class ships its push circle disabled, so the opener's target
// tutorial push is armed only by the overlay entry for class 1001000, which
// resolves the zone 166 Yda by spawn name.
TEST_CASE("Sundered Skies arms the production Yda push through its overlay entry", "[map][lua][quest][quest-spawn-routing]")
{
    constexpr std::size_t kStatusEnabledOffset = 0x00;
    constexpr std::size_t kStatusTypeOffset    = 0x04;

    ProductionRouteSpec ydaSpec;
    ydaSpec.label                                      = "GridaniaYda";
    ydaSpec.zoneId                                     = 166;
    ydaSpec.uniqueId                                   = "Yda";
    const bahamut::map::ScriptActorSpawnDefinition yda = FindProductionActor(ydaSpec);
    REQUIRE(yda.actorClassId == 1000009);

    ProductionRouteSpec papalymoSpec;
    papalymoSpec.label                                      = "GridaniaPapalymo";
    papalymoSpec.zoneId                                     = 166;
    papalymoSpec.uniqueId                                   = "Papalymo";
    const bahamut::map::ScriptActorSpawnDefinition papalymo = FindProductionActor(papalymoSpec);
    REQUIRE(papalymo.actorId != yda.actorId);

    bahamut::test::PlayerSpec player;
    player.sessionId   = 0x100;
    player.zoneId      = 166;
    player.name        = "QuestRoute_GridaniaYda";
    player.initialTown = 2;
    player.quests.push_back({ 110005, 5, 1, {} });

    bahamut::settings::Init(std::filesystem::current_path());
    bahamut::test::TestApplication application{ bahamut::test::ProductionMapStaticData() };
    auto                           recoveryCharacter = bahamut::test::MakeTestCharacter(player);
    recoveryCharacter.playTime                       = 377;
    recoveryCharacter.vars.push_back({ "Quest[110005]Prog", 5, 0U });
    application.RegisterCharacter(std::move(recoveryCharacter));

    auto& runtime = application.Runtime();
    REQUIRE(runtime.ProcessSessionBegin({ player.sessionId, true }).Succeeded());

    std::vector<bahamut::protocol::SubPacket> sends;
    const auto                                collect = [&sends](bahamut::map::MapRuntimeResult result)
    {
        INFO(bahamut::map::ToString(result.error));
        REQUIRE(result.error == bahamut::map::MapRuntimeError::None);
        for (auto* packets : { &result.zoneInClientSends, &result.clientSends })
        {
            for (bahamut::protocol::SubPacket& packet : *packets)
            {
                sends.push_back(std::move(packet));
            }
        }
    };

    const std::array<std::uint8_t, 8> language{ 0, 0, 0, 0, 1, 0, 0, 0 };
    const auto                        login = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Login),
        player.sessionId,
        language);
    REQUIRE(login.has_value());
    bahamut::map::MapRuntimeResult loginResult =
        bahamut::test::map_lua_runtime::ProcessClientSubPacket(runtime, *login);
    REQUIRE(loginResult.Succeeded());
    const auto* recovered = runtime.Sessions().GetSession(player.sessionId);
    REQUIRE(recovered != nullptr);
    REQUIRE(recovered->character.has_value());
    const auto recoveredQuest = std::find_if(
        recovered->character->scenarioQuests.begin(), recovered->character->scenarioQuests.end(), [](const auto& quest)
        {
            return quest.questId == 110005;
        });
    REQUIRE(recoveredQuest != recovered->character->scenarioQuests.end());
    CHECK(recoveredQuest->currentPhase == 0);
    CHECK(recoveredQuest->questFlags == 0);
    for (const auto& packet : loginResult.clientSends)
    {
        CHECK_FALSE(bahamut::test::map_lua_runtime::HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetEventStatus));
    }
    std::unordered_set<std::uint32_t> addedActors;
    std::unordered_set<std::uint32_t> instantiatedActors;
    for (const auto& packet : loginResult.zoneInClientSends)
    {
        if (bahamut::test::map_lua_runtime::HasOpcode(packet, bahamut::protocol::MapServerOpcode::AddActor))
        {
            addedActors.insert(packet.header.sourceId);
        }
        else if (bahamut::test::map_lua_runtime::HasOpcode(packet, bahamut::protocol::MapServerOpcode::ActorInstantiate))
        {
            REQUIRE(addedActors.contains(packet.header.sourceId));
            instantiatedActors.insert(packet.header.sourceId);
        }
        else if (bahamut::test::map_lua_runtime::HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetEventStatus))
        {
            CHECK(instantiatedActors.contains(packet.header.sourceId));
        }
    }
    for (const auto* packets : { &loginResult.zoneInClientSends, &loginResult.clientSends })
    {
        for (const auto& packet : *packets)
        {
            CHECK_FALSE(bahamut::test::map_lua_runtime::HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorQuestGraphic));
            if (packet.header.sourceId == yda.actorId &&
                bahamut::test::map_lua_runtime::HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetEventStatus) &&
                bahamut::test::map_lua_runtime::ReadUInt8At(packet.payload, kStatusTypeOffset) ==
                    bahamut::protocol::map::kSetEventStatusPush)
            {
                CHECK(bahamut::test::map_lua_runtime::ReadUInt8At(packet.payload, kStatusEnabledOffset) == 0);
            }
        }
    }
    collect(std::move(loginResult));

    bahamut::protocol::ByteWriter zoneInPayload(8);
    REQUIRE((zoneInPayload.WriteUInt32(1) && zoneInPayload.WriteUInt32(0xFFFFFFFFU)));
    const auto zoneInComplete = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::ZoneInComplete),
        player.sessionId,
        zoneInPayload.Bytes());
    REQUIRE(zoneInComplete.has_value());
    bahamut::map::MapRuntimeResult zoneInResult =
        bahamut::test::map_lua_runtime::ProcessClientSubPacket(runtime, *zoneInComplete);
    REQUIRE(zoneInResult.Succeeded());
    collect(std::move(zoneInResult));
    collect(runtime.ProcessDrainPendingSends(player.sessionId));

    std::optional<std::size_t> classDisable;
    std::optional<bool>        lastPushState;
    bool                       papalymoNoticeFound = false;
    for (std::size_t index = 0; index < sends.size(); ++index)
    {
        const bahamut::protocol::SubPacket& packet = sends[index];
        if (packet.header.sourceId == papalymo.actorId &&
            bahamut::test::map_lua_runtime::HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetEventStatus) &&
            bahamut::test::map_lua_runtime::ReadUInt8At(packet.payload, kStatusTypeOffset) ==
                bahamut::protocol::map::kSetEventStatusNotice &&
            bahamut::test::map_lua_runtime::PayloadContainsString(packet, "noticeEvent"))
        {
            papalymoNoticeFound = true;
        }
        if (packet.header.sourceId != yda.actorId ||
            !bahamut::test::map_lua_runtime::HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetEventStatus) ||
            bahamut::test::map_lua_runtime::ReadUInt8At(packet.payload, kStatusTypeOffset) !=
                bahamut::protocol::map::kSetEventStatusPush ||
            !bahamut::test::map_lua_runtime::PayloadContainsString(packet, "pushDefault"))
        {
            continue;
        }

        const bool enabled = bahamut::test::map_lua_runtime::ReadUInt8At(packet.payload, kStatusEnabledOffset) == 1;
        if (!enabled && !classDisable.has_value())
        {
            classDisable = index;
        }
        if (classDisable.has_value())
        {
            lastPushState = enabled;
        }
    }

    CHECK(classDisable.has_value());
    CHECK(lastPushState == std::optional<bool>(true));
    CHECK(papalymoNoticeFound);
}

// The quest overlay can only arm a push its class condition enables, so a
// disarmed class sends the push disabled and the client never pushes.
TEST_CASE("Their Finest Hour arms each production push trigger at its Prog", "[map][lua][quest][quest-spawn-routing]")
{
    constexpr std::size_t kStatusEnabledOffset = 0x00;
    constexpr std::size_t kStatusTypeOffset    = 0x04;

    struct PushCase
    {
        std::uint32_t zoneId;
        const char*   uniqueId;
        std::int32_t  prog;
        std::uint32_t phase;
    };

    // The ceremony arms at Prog 10 and re-arms at 20, the field entry at 30 and 40.
    constexpr std::array<PushCase, 4> kCases{ {
        { 206U, "Com0g5_Ceremony", 10, 0U },
        { 206U, "Com0g5_Ceremony", 20, 1U },
        { 154U, "Com0g5_Battle_Entry", 30, 2U },
        { 154U, "Com0g5_Battle_Entry", 40, 3U },
    } };

    for (const PushCase& pushCase : kCases)
    {
        INFO(pushCase.uniqueId << " at Prog " << pushCase.prog);
        ProductionRouteSpec triggerSpec;
        triggerSpec.label                                      = pushCase.uniqueId;
        triggerSpec.zoneId                                     = pushCase.zoneId;
        triggerSpec.uniqueId                                   = pushCase.uniqueId;
        const bahamut::map::ScriptActorSpawnDefinition trigger = FindProductionActor(triggerSpec);

        bahamut::test::PlayerSpec player;
        player.sessionId = 0x100;
        player.zoneId    = pushCase.zoneId;
        player.name      = "QuestRoute_Com0g5Push";
        player.quests.push_back({ 111605, pushCase.phase, 0, {} });

        bahamut::settings::Init(std::filesystem::current_path());
        bahamut::test::TestApplication application{ bahamut::test::ProductionMapStaticData() };
        bahamut::map::CharacterCore    character = bahamut::test::MakeTestCharacter(player);
        character.position                       = trigger.position;
        character.vars.push_back({ "Quest[111605]Prog", pushCase.prog, 0U });
        application.RegisterCharacter(std::move(character));

        auto& runtime = application.Runtime();
        REQUIRE(runtime.ProcessSessionBegin({ player.sessionId, true }).Succeeded());

        std::vector<bahamut::protocol::SubPacket> sends;
        const auto                                collect = [&sends](bahamut::map::MapRuntimeResult result)
        {
            INFO(bahamut::map::ToString(result.error));
            REQUIRE(result.error == bahamut::map::MapRuntimeError::None);
            for (auto* packets : { &result.zoneInClientSends, &result.clientSends })
            {
                for (bahamut::protocol::SubPacket& packet : *packets)
                {
                    sends.push_back(std::move(packet));
                }
            }
        };

        const std::array<std::uint8_t, 8> language{ 0, 0, 0, 0, 1, 0, 0, 0 };
        const auto                        login = bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Login),
            player.sessionId,
            language);
        REQUIRE(login.has_value());
        collect(bahamut::test::map_lua_runtime::ProcessClientSubPacket(runtime, *login));

        bahamut::protocol::ByteWriter zoneInPayload(8);
        REQUIRE((zoneInPayload.WriteUInt32(1) && zoneInPayload.WriteUInt32(0xFFFFFFFFU)));
        const auto zoneInComplete = bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::ZoneInComplete),
            player.sessionId,
            zoneInPayload.Bytes());
        REQUIRE(zoneInComplete.has_value());
        collect(bahamut::test::map_lua_runtime::ProcessClientSubPacket(runtime, *zoneInComplete));
        collect(runtime.ProcessDrainPendingSends(player.sessionId));

        std::size_t         pushStatuses = 0;
        std::optional<bool> lastPushState;
        for (const bahamut::protocol::SubPacket& packet : sends)
        {
            if (packet.header.sourceId != trigger.actorId ||
                !bahamut::test::map_lua_runtime::HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetEventStatus) ||
                bahamut::test::map_lua_runtime::ReadUInt8At(packet.payload, kStatusTypeOffset) !=
                    bahamut::protocol::map::kSetEventStatusPush ||
                !bahamut::test::map_lua_runtime::PayloadContainsString(packet, "pushDefault"))
            {
                continue;
            }

            ++pushStatuses;
            lastPushState = bahamut::test::map_lua_runtime::ReadUInt8At(packet.payload, kStatusEnabledOffset) == 1;
        }

        CHECK(trigger.actorClassId == 1090008U);
        CHECK(pushStatuses > 0U);
        CHECK(lastPushState == std::optional<bool>(true));
    }
}

// The Lua walkthrough's trigger bypasses the client push flag, so the
// streamed status is what proves the post asks at Prog 10 and 20 only.
TEST_CASE("An Officer and a Wise Man arms its production field trigger at Prog 10 and 20 only", "[map][lua][quest][quest-spawn-routing]")
{
    constexpr std::size_t kStatusEnabledOffset = 0x00;
    constexpr std::size_t kStatusTypeOffset    = 0x04;

    struct PushCase
    {
        std::int32_t  prog;
        std::uint32_t phase;
        bool          armed;
    };

    // Prog 10 asks into the duty and Prog 20 back into the clearing.
    constexpr std::array<PushCase, 4> kCases{ {
        { 10, 0U, true },
        { 20, 1U, true },
        { 30, 2U, false },
        { 40, 3U, false },
    } };

    for (const PushCase& pushCase : kCases)
    {
        INFO("Com0l5_Battle_Entry at Prog " << pushCase.prog);
        ProductionRouteSpec triggerSpec;
        triggerSpec.label                                      = "Com0l5_Battle_Entry";
        triggerSpec.zoneId                                     = 130U;
        triggerSpec.uniqueId                                   = "Com0l5_Battle_Entry";
        const bahamut::map::ScriptActorSpawnDefinition trigger = FindProductionActor(triggerSpec);
        CHECK(trigger.actorClassId == 1090008U);

        bahamut::test::PlayerSpec player;
        player.sessionId = 0x100;
        player.zoneId    = 130U;
        player.name      = "QuestRoute_Com0l5Push";
        player.quests.push_back({ 111405, pushCase.phase, 0, {} });

        bahamut::settings::Init(std::filesystem::current_path());
        bahamut::test::TestApplication application{ bahamut::test::ProductionMapStaticData() };
        bahamut::map::CharacterCore    character = bahamut::test::MakeTestCharacter(player);
        character.position                       = trigger.position;
        character.vars.push_back({ "Quest[111405]Prog", pushCase.prog, 0U });
        application.RegisterCharacter(std::move(character));

        auto& runtime = application.Runtime();
        REQUIRE(runtime.ProcessSessionBegin({ player.sessionId, true }).Succeeded());

        std::vector<bahamut::protocol::SubPacket> sends;
        const auto                                collect = [&sends](bahamut::map::MapRuntimeResult result)
        {
            INFO(bahamut::map::ToString(result.error));
            REQUIRE(result.error == bahamut::map::MapRuntimeError::None);
            for (auto* packets : { &result.zoneInClientSends, &result.clientSends })
            {
                for (bahamut::protocol::SubPacket& packet : *packets)
                {
                    sends.push_back(std::move(packet));
                }
            }
        };

        const std::array<std::uint8_t, 8> language{ 0, 0, 0, 0, 1, 0, 0, 0 };
        const auto                        login = bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Login),
            player.sessionId,
            language);
        REQUIRE(login.has_value());
        collect(bahamut::test::map_lua_runtime::ProcessClientSubPacket(runtime, *login));

        bahamut::protocol::ByteWriter zoneInPayload(8);
        REQUIRE((zoneInPayload.WriteUInt32(1) && zoneInPayload.WriteUInt32(0xFFFFFFFFU)));
        const auto zoneInComplete = bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::ZoneInComplete),
            player.sessionId,
            zoneInPayload.Bytes());
        REQUIRE(zoneInComplete.has_value());
        collect(bahamut::test::map_lua_runtime::ProcessClientSubPacket(runtime, *zoneInComplete));
        collect(runtime.ProcessDrainPendingSends(player.sessionId));

        std::size_t         pushStatuses = 0;
        std::optional<bool> lastPushState;
        for (const bahamut::protocol::SubPacket& packet : sends)
        {
            if (packet.header.sourceId != trigger.actorId ||
                !bahamut::test::map_lua_runtime::HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetEventStatus) ||
                bahamut::test::map_lua_runtime::ReadUInt8At(packet.payload, kStatusTypeOffset) !=
                    bahamut::protocol::map::kSetEventStatusPush ||
                !bahamut::test::map_lua_runtime::PayloadContainsString(packet, "pushDefault"))
            {
                continue;
            }

            ++pushStatuses;
            lastPushState = bahamut::test::map_lua_runtime::ReadUInt8At(packet.payload, kStatusEnabledOffset) == 1;
        }

        if (pushCase.armed)
        {
            CHECK(pushStatuses > 0U);
            CHECK(lastPushState == std::optional<bool>(true));
        }
        else
        {
            // The class ships the push disarmed, so a disarmed step never leaves it enabled.
            CHECK(lastPushState != std::optional<bool>(true));
        }
    }
}

namespace
{

constexpr std::uint32_t kOfficerQuestId    = 111405U;
constexpr std::uint32_t kOfficerZoneId     = 130U;
constexpr std::uint32_t kOfficerLeader     = 0x100U;
constexpr std::uint32_t kOfficerPartner    = 0x200U;
constexpr std::uint64_t kOfficerPartyGroup = 0x5EA160000ULL;
constexpr const char*   kOfficerProgVar    = "Quest[111405]Prog";
constexpr const char*   kOfficerWonVar     = "Quest[111405]Milestone:battle:won";
constexpr const char*   kOfficerContent    = "SimpleContentCom0l501";
constexpr const char*   kOfficerDirector   = "Quest/SimpleQuestBattle/QuestDirectorCom0l501";
constexpr const char*   kOfficerEntry      = "Com0l5_Battle_Entry";
// Production raider members 110..113 in the first instance slot.
constexpr std::array<std::uint32_t, 4> kOfficerRaiderMembers{ 110U, 111U, 112U, 113U };
// The win waits 7 content ticks after the tick that sees the last raider defeated.
constexpr int kOfficerWinDelayTicks = 7;

// A delegated client event rides 0x0130 as a string Lua parameter: tag, name bytes, then NUL.
[[nodiscard]] bool HasOfficerDelegatedEvent(
    const std::vector<bahamut::test::ClientSendView>& sends,
    std::string_view                                  functionName)
{
    std::vector<std::uint8_t> needle{ bahamut::protocol::game::support::LUA_PARAM_STRING };
    needle.insert(needle.end(), functionName.begin(), functionName.end());
    needle.push_back(0x00);
    return std::any_of(
        sends.begin(),
        sends.end(),
        [&needle](const bahamut::test::ClientSendView& send)
        {
            return send.opcode == 0x0130 &&
                   std::search(send.payload.begin(), send.payload.end(), needle.begin(), needle.end()) !=
                       send.payload.end();
        });
}

[[nodiscard]] bool InitOfficerSettings()
{
    bahamut::settings::Init(std::filesystem::current_path());
    return true;
}

// The production push, duty director and content script of An Officer and a Wise Man's field duty.
class OfficerField
{
public:
    explicit OfficerField(bool withPartner)
    {
        const bahamut::map::CharacterPosition post{ 669.000, 49.584, -606.000, 0.000 };
        sessions_.push_back(kOfficerLeader);
        if (withPartner)
        {
            sessions_.push_back(kOfficerPartner);
        }

        for (const std::uint32_t sessionId : sessions_)
        {
            bahamut::test::PlayerSpec spec;
            spec.sessionId      = sessionId;
            spec.zoneId         = kOfficerZoneId;
            spec.name           = sessionId == kOfficerLeader ? "Officer Leader" : "Officer Partner";
            spec.position       = post;
            spec.mainSkillLevel = 25;
            spec.gmLevel        = 3;
            spec.quests.push_back({ kOfficerQuestId, 0U });
            if (sessionId == kOfficerPartner)
            {
                spec.position.x += 1.0;
            }
            entryPositions_[sessionId] = spec.position;

            bahamut::map::CharacterCore character = bahamut::test::MakeTestCharacter(spec);
            character.vars.push_back({ kOfficerProgVar, 10, 0U });
            app_.RegisterCharacter(std::move(character));
        }

        for (const std::uint32_t sessionId : sessions_)
        {
            players_.push_back(std::make_unique<bahamut::test::TestPlayer>(app_, sessionId));
            REQUIRE(players_.back()->Login().succeeded);
            REQUIRE(players_.back()->CompleteZoneIn().succeeded);
        }

        if (withPartner)
        {
            bahamut::ipc::PartySync sync;
            sync.sessionId      = kOfficerLeader;
            sync.partyGroupId   = kOfficerPartyGroup;
            sync.ownerActorId   = kOfficerLeader;
            sync.memberActorIds = sessions_;
            const auto result   = Runtime().Social().ProcessPartySync(sync);
            INFO(bahamut::map::ToString(result.error));
            REQUIRE(result.Succeeded());
        }

        entry_ = bahamut::test::ProductionScriptActorId(kOfficerZoneId, kOfficerEntry);
        REQUIRE(entry_ != 0U);
    }

    [[nodiscard]] bahamut::map::MapRuntime& Runtime()
    {
        return app_.Runtime();
    }

    [[nodiscard]] bahamut::test::TestApplication& App()
    {
        return app_;
    }

    [[nodiscard]] bahamut::test::TestPlayer& Player(std::uint32_t sessionId)
    {
        for (auto& player : players_)
        {
            if (player->SessionId() == sessionId)
            {
                return *player;
            }
        }
        FAIL("no officer session " << sessionId);
        return *players_.front();
    }

    [[nodiscard]] bahamut::map::MapSession& Session(std::uint32_t sessionId)
    {
        bahamut::map::MapSession* session = Runtime().Sessions().GetSession(sessionId);
        REQUIRE(session != nullptr);
        REQUIRE(session->character.has_value());
        return *session;
    }

    [[nodiscard]] bahamut::test::EventCallResult Push()
    {
        Player(kOfficerLeader).SeedStreamedActor(entry_);
        return Player(kOfficerLeader).StartEvent(entry_, "pushDefault", 2);
    }

    // Answers Yes to the duty ask, then plays every entrant's arrival.
    void Enter()
    {
        const auto ask = Push();
        INFO(ask.errorName);
        REQUIRE(ask.succeeded);
        REQUIRE(HasOfficerDelegatedEvent(ask.clientSends, "contentsJoinAskInBasaClass"));
        const auto answer = Player(kOfficerLeader).UpdateEvent(0, std::nullopt, { 0x00, 0x00, 0x00, 0x00, 0x01 });
        INFO(answer.errorName);
        REQUIRE(answer.succeeded);
        for (const std::uint32_t sessionId : sessions_)
        {
            INFO("entrant " << sessionId);
            REQUIRE(Player(sessionId).CurrentPrivateAreaName() == kOfficerContent);
            static_cast<void>(Player(sessionId).DrainPendingSessionSends());
            REQUIRE(Player(sessionId).CompleteZoneIn().succeeded);
        }

        const std::uint32_t director = Player(kOfficerLeader).FindDirector(kOfficerDirector);
        REQUIRE(director != 0U);
        const auto notice = Player(kOfficerLeader).StartEvent(director, "noticeEvent", 5);
        INFO(notice.errorName);
        REQUIRE(notice.succeeded);
        REQUIRE(HasOfficerDelegatedEvent(notice.clientSends, "questBaseRewardSeting"));
        REQUIRE(Player(kOfficerLeader).UpdateEvent(director, 5).succeeded);
    }

    void Tick()
    {
        nowMillis_ += 1000;
        Runtime().TickContentUpdate(nowMillis_);
        for (const std::uint32_t sessionId : sessions_)
        {
            static_cast<void>(Player(sessionId).DrainPendingSessionSends());
        }
    }

    [[nodiscard]] static std::vector<std::uint32_t> RaiderIds()
    {
        std::vector<std::uint32_t> ids;
        for (const std::uint32_t member : kOfficerRaiderMembers)
        {
            ids.push_back(bahamut::map::MakeContentBattleNpcActorId(kOfficerZoneId, 0U, member));
        }
        return ids;
    }

    void KillRaiders()
    {
        for (const std::uint32_t raider : RaiderIds())
        {
            INFO("raider " << raider);
            app_.DamageMob(raider, kOfficerLeader, 999999U);
            CHECK(app_.GetMobAIState(raider) == std::optional<bahamut::map::MobAIState>(bahamut::map::MobAIState::Dead));
        }
    }

    // Public in the open field at the session's own entry spot.
    void RequirePublicAtEntry(std::uint32_t sessionId)
    {
        INFO("session " << sessionId);
        const bahamut::map::MapSession& session = Session(sessionId);
        CHECK(session.character->currentZoneId == kOfficerZoneId);
        CHECK_FALSE(session.character->currentPrivateArea.has_value());
        CHECK(session.character->currentContentInstanceId == 0U);
        // Positions persist as floats.
        CHECK(std::abs(session.character->position.x - entryPositions_[sessionId].x) < 0.01);
        CHECK(std::abs(session.character->position.z - entryPositions_[sessionId].z) < 0.01);
    }

private:
    [[maybe_unused]] bool                                    settings_ = InitOfficerSettings();
    bahamut::test::TestApplication                           app_{ bahamut::test::ProductionMapStaticData() };
    std::vector<std::uint32_t>                               sessions_;
    std::map<std::uint32_t, bahamut::map::CharacterPosition> entryPositions_;
    std::vector<std::unique_ptr<bahamut::test::TestPlayer>>  players_;
    std::uint32_t                                            entry_ = 0U;
    // The runtime's content clock reads wall time.
    std::uint64_t nowMillis_ = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
};

} // namespace

// Fails if the spawn handle's NO_LINK never reaches the published raider, or the pool keeps level 25.
TEST_CASE("An Officer and a Wise Man publishes four unlinked level 23 raiders and credits only the leader", "[map][lua][quest][content][database][party][quest-spawn-routing]")
{
    OfficerField field(true);
    field.Enter();
    field.Tick();

    for (const std::uint32_t raider : OfficerField::RaiderIds())
    {
        INFO("raider " << raider);
        const bahamut::map::MobState* mob = field.Runtime().Mobs().Get(raider);
        REQUIRE(mob != nullptr);
        CHECK(mob->level == 23U);
        CHECK(mob->noLink);
    }
    CHECK(field.Runtime().Mobs().Get(bahamut::map::MakeContentBattleNpcActorId(kOfficerZoneId, 0U, 114U)) == nullptr);

    field.KillRaiders();
    field.Tick();
    for (int tick = 1; tick < kOfficerWinDelayTicks; ++tick)
    {
        INFO("hold tick " << tick);
        field.Tick();
        REQUIRE(field.Player(kOfficerLeader).CurrentPrivateAreaName() == kOfficerContent);
        REQUIRE(field.Player(kOfficerLeader).GetCharVar(kOfficerProgVar) == 10);
    }
    field.Tick();

    CHECK(field.Player(kOfficerLeader).GetCharVar(kOfficerProgVar) == 20);
    CHECK(field.Player(kOfficerLeader).QuestPhase(kOfficerQuestId) == 1U);
    CHECK(field.Player(kOfficerLeader).CurrentZoneId() == kOfficerZoneId);
    CHECK(field.Player(kOfficerLeader).CurrentPrivateAreaName() == "PrivateAreaMasterPast");
    CHECK(field.Player(kOfficerLeader).CurrentPrivateAreaType() == 1U);

    // Gap: retail carries the partner into the clearing; bahamut returns it to its entry spot at Prog 10.
    CHECK(field.Player(kOfficerPartner).GetCharVar(kOfficerProgVar) == 10);
    CHECK(field.Player(kOfficerPartner).GetCharVar(kOfficerWonVar) == 0);
    CHECK(field.Player(kOfficerPartner).QuestPhase(kOfficerQuestId) == 0U);
    field.RequirePublicAtEntry(kOfficerPartner);
    CHECK_FALSE(field.Session(kOfficerPartner).contentParticipation.has_value());
}

// A login drops the content area, and onAbort runs only on a content failure, so the held win is lost.
TEST_CASE("An Officer and a Wise Man loses a win held at logout and asks again at the post", "[map][lua][quest][content][database][quest-spawn-routing]")
{
    OfficerField field(false);
    field.Enter();
    field.Tick();
    field.KillRaiders();
    field.Tick();
    REQUIRE(field.Player(kOfficerLeader).CurrentPrivateAreaName() == kOfficerContent);

    REQUIRE(field.Player(kOfficerLeader).Login().succeeded);
    REQUIRE(field.Player(kOfficerLeader).CompleteZoneIn().succeeded);
    for (int tick = 0; tick <= kOfficerWinDelayTicks; ++tick)
    {
        field.Tick();
    }

    const bahamut::map::MapSession& relogged = field.Session(kOfficerLeader);
    CHECK(relogged.contentAreas.empty());
    CHECK_FALSE(relogged.character->contentReturn.has_value());
    field.RequirePublicAtEntry(kOfficerLeader);
    CHECK(field.Player(kOfficerLeader).FindDirector(kOfficerDirector) == 0U);
    CHECK(field.Player(kOfficerLeader).GetCharVar(kOfficerProgVar) == 10);
    CHECK(field.Player(kOfficerLeader).GetCharVar(kOfficerWonVar) == 0);
    CHECK(field.Player(kOfficerLeader).QuestPhase(kOfficerQuestId) == 0U);

    const auto ask = field.Push();
    INFO(ask.errorName);
    REQUIRE(ask.succeeded);
    CHECK(HasOfficerDelegatedEvent(ask.clientSends, "contentsJoinAskInBasaClass"));
}

namespace
{

namespace aetheryteFixtures = bahamut::test::map_lua_runtime;

constexpr std::uint32_t kAetheryteSessionId = 0x100U;

struct StarterAetheryteTarget
{
    std::uint32_t    zoneId = 0;
    std::string_view uniqueId;
    std::uint32_t    actorClassId = 0;
};

struct StarterAetheryteSpec
{
    std::string_view       label;
    std::uint8_t           initialTown    = 0;
    std::uint32_t          openingQuestId = 0;
    std::uint32_t          questId        = 0;
    std::uint32_t          pendingPhase   = 0;
    std::uint32_t          advancedPhase  = 0;
    StarterAetheryteTarget intended;
    StarterAetheryteTarget wrongCity;
    StarterAetheryteTarget wrongCamp;
    std::string_view       delegatedEvent;
    bool                   unreadNotice = false;
};

using AetheryteQuestVars      = std::map<std::string, std::pair<std::int32_t, std::uint32_t>>;
using AetheryteLinkshellFlags = std::map<std::uint16_t, std::pair<bool, bool>>;

struct StarterAetheryteSnapshot
{
    std::optional<bahamut::map::CharacterScenarioQuest>           row;
    AetheryteQuestVars                                            questVars;
    AetheryteLinkshellFlags                                       linkshellFlags;
    std::map<bahamut::map::QuestEnpcKey, bahamut::map::QuestEnpc> enpcs;
    std::vector<std::uint32_t>                                    completedQuests;
};

bahamut::map::MapSession& AetheryteSession(bahamut::test::TestApplication& app)
{
    auto* session = app.Runtime().Sessions().GetSession(kAetheryteSessionId);
    REQUIRE(session != nullptr);
    REQUIRE(session->character.has_value());
    return *session;
}

StarterAetheryteSnapshot SnapshotAetheryteQuest(
    const bahamut::map::CharacterCore& character,
    std::uint32_t                      questId)
{
    StarterAetheryteSnapshot snapshot;
    const auto               row = std::find_if(character.scenarioQuests.begin(), character.scenarioQuests.end(), [questId](const auto& quest)
                                                {
                                      return quest.questId == questId;
                                                });
    if (row != character.scenarioQuests.end())
    {
        snapshot.row = *row;
    }
    const auto prefix = bahamut::map::BuildQuestVarPrefix(questId);
    for (const auto& var : character.vars)
    {
        if (var.name.starts_with(prefix))
        {
            REQUIRE(snapshot.questVars.emplace(var.name, std::pair{ var.value, var.expiry }).second);
        }
    }
    for (const auto& npcLinkshell : character.npcLinkshells)
    {
        REQUIRE(snapshot.linkshellFlags.emplace(npcLinkshell.npcLinkshellId,
                                                std::pair{ npcLinkshell.isCalling, npcLinkshell.isExtra })
                    .second);
    }
    snapshot.completedQuests = character.completedQuests;
    std::sort(snapshot.completedQuests.begin(), snapshot.completedQuests.end());
    return snapshot;
}

StarterAetheryteSnapshot SnapshotAetheryteQuest(
    bahamut::test::TestApplication& app,
    std::uint32_t                   questId)
{
    const auto& session  = AetheryteSession(app);
    auto        snapshot = SnapshotAetheryteQuest(*session.character, questId);
    const auto  quest    = session.activeQuests.find(questId);
    REQUIRE((quest != session.activeQuests.end()) == snapshot.row.has_value());
    if (quest != session.activeQuests.end())
    {
        snapshot.enpcs = quest->second.state.Current();
    }
    return snapshot;
}

void CheckAetheryteQuestSnapshot(
    const StarterAetheryteSnapshot& actual,
    const StarterAetheryteSnapshot& expected,
    bool                            compareEnpcs)
{
    REQUIRE(actual.row.has_value() == expected.row.has_value());
    if (expected.row.has_value())
    {
        CHECK(actual.row->slot == expected.row->slot);
        CHECK(actual.row->questId == expected.row->questId);
        CHECK(actual.row->questData == expected.row->questData);
        CHECK(actual.row->questFlags == expected.row->questFlags);
        CHECK(actual.row->currentPhase == expected.row->currentPhase);
        CHECK(actual.row->counters == expected.row->counters);
        CHECK(actual.row->npcLsFrom == expected.row->npcLsFrom);
        CHECK(actual.row->npcLsMsgStep == expected.row->npcLsMsgStep);
    }
    CHECK(actual.questVars == expected.questVars);
    CHECK(actual.linkshellFlags == expected.linkshellFlags);
    CHECK(actual.completedQuests == expected.completedQuests);
    if (compareEnpcs)
    {
        REQUIRE(actual.enpcs.size() == expected.enpcs.size());
        for (const auto& [key, enpc] : expected.enpcs)
        {
            const auto found = actual.enpcs.find(key);
            REQUIRE(found != actual.enpcs.end());
            CHECK_FALSE(found->second.IsChanged(enpc));
        }
    }
}

std::string AetheryteFunctionName(const bahamut::test::ClientSendView& packet)
{
    REQUIRE(packet.payload.size() >= 0x49U);
    const auto first = packet.payload.begin() + 0x29U;
    const auto last  = std::find(first, first + 0x20U, std::uint8_t{ 0 });
    return std::string(first, last);
}

std::size_t AetheryteFunctionCount(
    const bahamut::test::EventCallResult& result,
    std::string_view                      functionName)
{
    return static_cast<std::size_t>(std::count_if(result.clientSends.begin(), result.clientSends.end(), [functionName](const auto& packet)
                                                  {
                                                      return packet.opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::RunEventFunction) &&
                                                             AetheryteFunctionName(packet) == functionName;
                                                  }));
}

void CheckAetheryteScene(
    const bahamut::test::EventCallResult& result,
    const StarterAetheryteSpec&           spec)
{
    INFO(result.errorName);
    REQUIRE(result.succeeded);
    REQUIRE(AetheryteFunctionCount(result, "delegateEvent") == 1U);
    CHECK(AetheryteFunctionCount(result, "eventAetheryteParentSelect") == 0U);
    const auto packet = std::find_if(result.clientSends.begin(), result.clientSends.end(), [](const auto& entry)
                                     {
                                         return entry.opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::RunEventFunction) &&
                                                AetheryteFunctionName(entry) == "delegateEvent";
                                     });
    REQUIRE(packet != result.clientSends.end());
    const auto decoded = bahamut::map::DecodeLuaParams(std::span<const std::uint8_t>(packet->payload).subspan(0x49U));
    REQUIRE(decoded.Succeeded());
    REQUIRE(decoded.arguments.size() == 3U);
    CHECK(decoded.arguments[0].type == bahamut::map::MapLuaRuntimeActionArgumentType::ActorId);
    CHECK(decoded.arguments[0].actorId == kAetheryteSessionId);
    CHECK(decoded.arguments[1].type == bahamut::map::MapLuaRuntimeActionArgumentType::ActorId);
    CHECK(decoded.arguments[1].actorId == bahamut::map::QuestActorIdFromId(spec.questId));
    CHECK(decoded.arguments[2].type == bahamut::map::MapLuaRuntimeActionArgumentType::String);
    CHECK(decoded.arguments[2].stringValue == spec.delegatedEvent);
}

void CheckAetheryteMenu(const bahamut::test::EventCallResult& result)
{
    INFO(result.errorName);
    REQUIRE(result.succeeded);
    CHECK(AetheryteFunctionCount(result, "delegateEvent") == 0U);
    REQUIRE(AetheryteFunctionCount(result, "eventAetheryteParentSelect") == 1U);
}

void CheckAetheryteClosed(
    bahamut::test::TestApplication&       app,
    const bahamut::test::EventCallResult& result)
{
    INFO(result.errorName);
    REQUIRE(result.succeeded);
    CHECK(std::any_of(result.clientSends.begin(), result.clientSends.end(), [](const auto& packet)
                      {
                          return packet.opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::EndEvent);
                      }));
    CHECK(AetheryteSession(app).currentEventOwner == 0U);
    CHECK_FALSE(AetheryteSession(app).eventCoroutineWait.has_value());
}

void LoginAetherytePlayer(
    bahamut::test::TestApplication&                 app,
    bahamut::test::TestPlayer&                      player,
    const bahamut::map::ScriptActorSpawnDefinition& actor)
{
    const auto login = player.Login();
    INFO(login.errorName);
    REQUIRE(login.succeeded);
    REQUIRE(AetheryteSession(app).loginReady);
    bahamut::protocol::ByteWriter payload(8U);
    REQUIRE((payload.WriteUInt32(1U) && payload.WriteUInt32(0xFFFFFFFFU)));
    const auto packet = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::ZoneInComplete),
        kAetheryteSessionId,
        payload.Bytes());
    REQUIRE(packet.has_value());
    REQUIRE(aetheryteFixtures::ProcessClientSubPacket(app.Runtime(), *packet).Succeeded());
    auto& session = AetheryteSession(app);
    REQUIRE(session.zoneInComplete);
    REQUIRE(session.zoneId == actor.zoneId);
    REQUIRE(session.character->EffectiveZoneId() == actor.zoneId);
    REQUIRE(std::find(session.streamedActorIds.begin(), session.streamedActorIds.end(), actor.actorId) !=
            session.streamedActorIds.end());
    REQUIRE(session.currentEventOwner == 0U);
    REQUIRE_FALSE(session.eventCoroutineWait.has_value());
}

void CheckSavedAetheryteQuest(
    bahamut::test::TestApplication& app,
    std::uint32_t                   questId,
    std::uint32_t                   actorClassId,
    const StarterAetheryteSnapshot& expected)
{
    const auto loaded = bahamut::map::LoadCharacterCore(AetheryteSession(app).character->id);
    REQUIRE(loaded.Succeeded());
    REQUIRE(loaded.character.has_value());
    CheckAetheryteQuestSnapshot(SnapshotAetheryteQuest(*loaded.character, questId), expected, false);
    CHECK(std::count(loaded.character->unlockedAetherytes.begin(),
                     loaded.character->unlockedAetherytes.end(),
                     actorClassId) == 1);
}

void ExerciseStarterAetheryte(const StarterAetheryteSpec& spec)
{
    struct TouchRow
    {
        std::string_view       label;
        StarterAetheryteTarget target;
        bool                   advances        = false;
        bool                   alreadyUnlocked = false;
        bool                   completedQuest  = false;
    };

    const std::array<TouchRow, 5> rows = { {
        { "wrong city unlocked retouch", spec.wrongCity, false, true, false },
        { "wrong camp", spec.wrongCamp, false, false, false },
        { "intended new attunement", spec.intended, true, false, false },
        { "intended unlocked retouch", spec.intended, true, true, false },
        { "fully completed quest", spec.intended, false, false, true },
    } };
    for (const auto& touch : rows)
    {
        DYNAMIC_SECTION(std::string(spec.label) + ": " + std::string(touch.label))
        {
            ProductionRouteSpec lookup;
            lookup.zoneId    = touch.target.zoneId;
            lookup.uniqueId  = touch.target.uniqueId;
            const auto actor = FindProductionActor(lookup);
            REQUIRE(actor.actorClassId == touch.target.actorClassId);
            REQUIRE(actor.zoneId == touch.target.zoneId);
            REQUIRE(actor.privateAreaName.empty());
            REQUIRE(actor.privateAreaLevel == 0U);
            REQUIRE(actor.className == "AetheryteParent");
            REQUIRE(actor.classPath.ends_with("object/aetheryte/AetheryteParent"));
            REQUIRE(actor.actorId == bahamut::test::ProductionScriptActorId(actor.zoneId, actor.uniqueId));

            bahamut::settings::Init(std::filesystem::current_path());
            bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
            bahamut::test::PlayerSpec      seed;
            seed.sessionId       = kAetheryteSessionId;
            seed.zoneId          = actor.zoneId;
            seed.position        = actor.position;
            seed.name            = std::string(spec.label);
            seed.initialTown     = spec.initialTown;
            seed.mainSkill       = 22U;
            seed.mainSkillLevel  = 50U;
            seed.completedQuests = { spec.openingQuestId };
            if (touch.completedQuest)
            {
                seed.completedQuests.push_back(spec.questId);
            }
            auto character     = bahamut::test::MakeTestCharacter(seed);
            character.playTime = 3600U;
            if (!touch.completedQuest)
            {
                // The saved phase and script Prog are independent fields.
                bahamut::map::CharacterScenarioQuest quest;
                quest.slot         = 0U;
                quest.questId      = spec.questId;
                quest.questData    = "{}";
                quest.questFlags   = 5U;
                quest.currentPhase = spec.pendingPhase;
                quest.counters     = { 1U, 1U, 1U, 1U };
                quest.npcLsFrom    = spec.unreadNotice ? 1U : 0U;
                quest.npcLsMsgStep = 0U;
                character.scenarioQuests.push_back(quest);
                bahamut::map::UpsertCharacterVar(character, bahamut::map::BuildQuestProgVarName(spec.questId), static_cast<std::int32_t>(spec.pendingPhase));
                for (std::uint8_t index = 0U; index < quest.counters.size(); ++index)
                {
                    bahamut::map::UpsertCharacterVar(character,
                                                     bahamut::map::BuildQuestCounterVarName(spec.questId, index),
                                                     quest.counters[index]);
                }
                if (spec.unreadNotice)
                {
                    bahamut::map::CharacterNpcLinkshell npcLinkshell;
                    npcLinkshell.npcLinkshellId = 0U;
                    npcLinkshell.isCalling      = true;
                    npcLinkshell.isExtra        = true;
                    character.npcLinkshells.push_back(npcLinkshell);
                }
            }
            if (touch.alreadyUnlocked)
            {
                character.unlockedAetherytes.push_back(actor.actorClassId);
            }
            app.RegisterCharacter(std::move(character));
            bahamut::test::TestPlayer player(app, kAetheryteSessionId);
            LoginAetherytePlayer(app, player, actor);
            const auto before = SnapshotAetheryteQuest(app, spec.questId);
            const auto marker = bahamut::map::BuildQuestTransitionMarkerName(spec.questId, "camp:attuned");
            REQUIRE(marker.has_value());
            REQUIRE(player.GetCharVar(*marker) == 0);
            REQUIRE(std::count(AetheryteSession(app).character->unlockedAetherytes.begin(),
                               AetheryteSession(app).character->unlockedAetherytes.end(),
                               actor.actorClassId) ==
                    (touch.alreadyUnlocked ? 1 : 0));
            if (touch.alreadyUnlocked)
            {
                CheckSavedAetheryteQuest(app, spec.questId, actor.actorClassId, before);
            }
            if (touch.completedQuest)
            {
                REQUIRE_FALSE(before.row.has_value());
                REQUIRE(before.questVars.empty());
                REQUIRE_FALSE(player.HasQuest(spec.questId));
            }
            else
            {
                REQUIRE(before.row.has_value());
                REQUIRE(before.row->currentPhase == spec.pendingPhase);
                REQUIRE(before.row->questFlags == 5U);
                REQUIRE((before.row->counters == std::array<std::uint16_t, 4>{ 1U, 1U, 1U, 1U }));
                REQUIRE(player.GetCharVar(bahamut::map::BuildQuestProgVarName(spec.questId)) ==
                        static_cast<std::int32_t>(spec.pendingPhase));
                if (spec.unreadNotice)
                {
                    REQUIRE(before.row->npcLsFrom == 1U);
                    REQUIRE(before.row->npcLsMsgStep == 0U);
                    REQUIRE((before.linkshellFlags.at(0U) == std::pair{ true, true }));
                }
            }

            const auto start = player.StartEvent(actor.actorId, "talkDefault", 1U);
            INFO(start.errorName);
            REQUIRE(start.succeeded);
            REQUIRE(std::count(AetheryteSession(app).character->unlockedAetherytes.begin(),
                               AetheryteSession(app).character->unlockedAetherytes.end(),
                               actor.actorClassId) == 1);
            REQUIRE(AetheryteSession(app).currentEventOwner == actor.actorId);
            REQUIRE(AetheryteSession(app).eventCoroutineWait.has_value());
            CheckAetheryteQuestSnapshot(SnapshotAetheryteQuest(app, spec.questId), before, true);
            if (touch.advances)
            {
                CheckAetheryteScene(start, spec);
                const auto menu = player.UpdateEvent();
                CheckAetheryteMenu(menu);
                REQUIRE(AetheryteSession(app).currentEventOwner == actor.actorId);
                REQUIRE(AetheryteSession(app).eventCoroutineWait.has_value());
                CHECK(player.QuestPhase(spec.questId) == spec.pendingPhase);
                CHECK(player.GetCharVar(bahamut::map::BuildQuestProgVarName(spec.questId)) ==
                      static_cast<std::int32_t>(spec.pendingPhase));
                CHECK(player.GetCharVar(*marker) == 0);
                auto expectedMenu = before;
                if (spec.unreadNotice)
                {
                    expectedMenu.row->npcLsFrom     = 0U;
                    expectedMenu.row->npcLsMsgStep  = 0U;
                    expectedMenu.linkshellFlags[0U] = { false, true };
                }
                CheckAetheryteQuestSnapshot(SnapshotAetheryteQuest(app, spec.questId), expectedMenu, true);
                CheckAetheryteClosed(app, player.UpdateEvent());
                CHECK(player.QuestPhase(spec.questId) == spec.advancedPhase);
                CHECK(player.GetCharVar(bahamut::map::BuildQuestProgVarName(spec.questId)) ==
                      static_cast<std::int32_t>(spec.advancedPhase));
                CHECK(player.GetCharVar(*marker) == 1);
                const auto after                                                              = SnapshotAetheryteQuest(app, spec.questId);
                auto       expectedAfter                                                      = expectedMenu;
                expectedAfter.row->currentPhase                                               = spec.advancedPhase;
                expectedAfter.questVars.at(bahamut::map::BuildQuestProgVarName(spec.questId)) = { static_cast<std::int32_t>(spec.advancedPhase), 0U };
                expectedAfter.questVars[*marker]                                              = { 1, 0U };
                CheckAetheryteQuestSnapshot(after, expectedAfter, false);
                CheckSavedAetheryteQuest(app, spec.questId, actor.actorClassId, after);
                CheckAetheryteMenu(player.StartEvent(actor.actorId, "talkDefault", 1U));
                CheckAetheryteClosed(app, player.UpdateEvent());
                CheckAetheryteQuestSnapshot(SnapshotAetheryteQuest(app, spec.questId), after, true);
                CheckSavedAetheryteQuest(app, spec.questId, actor.actorClassId, after);
                REQUIRE(app.Runtime().ProcessSessionEnd({ kAetheryteSessionId }).Succeeded());
                LoginAetherytePlayer(app, player, actor);
                CheckAetheryteQuestSnapshot(SnapshotAetheryteQuest(app, spec.questId), after, true);
                CheckAetheryteMenu(player.StartEvent(actor.actorId, "talkDefault", 1U));
                CheckAetheryteClosed(app, player.UpdateEvent());
                CheckAetheryteQuestSnapshot(SnapshotAetheryteQuest(app, spec.questId), after, true);
                CheckSavedAetheryteQuest(app, spec.questId, actor.actorClassId, after);
            }
            else
            {
                CheckAetheryteMenu(start);
                CheckAetheryteClosed(app, player.UpdateEvent());
                CheckAetheryteQuestSnapshot(SnapshotAetheryteQuest(app, spec.questId), before, true);
                CHECK(player.GetCharVar(*marker) == 0);
                CheckSavedAetheryteQuest(app, spec.questId, actor.actorClassId, before);
                if (touch.completedQuest)
                {
                    REQUIRE(app.Runtime().ProcessSessionEnd({ kAetheryteSessionId }).Succeeded());
                    LoginAetherytePlayer(app, player, actor);
                    CheckAetheryteQuestSnapshot(SnapshotAetheryteQuest(app, spec.questId), before, true);
                    CheckAetheryteMenu(player.StartEvent(actor.actorId, "talkDefault", 1U));
                    CheckAetheryteClosed(app, player.UpdateEvent());
                    CheckAetheryteQuestSnapshot(SnapshotAetheryteQuest(app, spec.questId), before, true);
                    CheckSavedAetheryteQuest(app, spec.questId, actor.actorClassId, before);
                }
            }
        }
    }
}

} // namespace

TEST_CASE("Souls Gone Wild admits only its production camp aetheryte", "[map][lua][quest][aetheryte][database][quest-spawn-routing]")
{
    StarterAetheryteSpec spec;
    spec.label          = "Gridania";
    spec.initialTown    = 2U;
    spec.openingQuestId = 110005U;
    spec.questId        = 110006U;
    spec.pendingPhase   = 5U;
    spec.advancedPhase  = 10U;
    spec.intended       = { 150U, "Camp_Bentbranch_Aetheryte", 1280062U };
    spec.wrongCity      = { 206U, "Gridania_Aetheryte", 1280061U };
    spec.wrongCamp      = { 151U, "Camp_Nineivies_Aetheryte", 1280063U };
    spec.delegatedEvent = "processEvent013_2";
    ExerciseStarterAetheryte(spec);
}

TEST_CASE("Court in the Sands admits only its production camp aetheryte", "[map][lua][quest][aetheryte][database][quest-spawn-routing]")
{
    StarterAetheryteSpec spec;
    spec.label          = "Uldah";
    spec.initialTown    = 3U;
    spec.openingQuestId = 110009U;
    spec.questId        = 110010U;
    spec.pendingPhase   = 5U;
    spec.advancedPhase  = 10U;
    spec.intended       = { 170U, "Camp_Blackbrush_Aetheryte", 1280032U };
    spec.wrongCity      = { 175U, "Uldah_Aetheryte", 1280031U };
    spec.wrongCamp      = { 171U, "Camp_Drybone_Aetheryte", 1280033U };
    spec.delegatedEvent = "processEvent013";
    spec.unreadNotice   = true;
    ExerciseStarterAetheryte(spec);
}

TEST_CASE("Treasures of the Main admits only its production camp aetheryte", "[map][lua][quest][aetheryte][database][quest-spawn-routing]")
{
    StarterAetheryteSpec spec;
    spec.label          = "Limsa";
    spec.initialTown    = 1U;
    spec.openingQuestId = 110001U;
    spec.questId        = 110002U;
    spec.pendingPhase   = 3U;
    spec.advancedPhase  = 5U;
    spec.intended       = { 128U, "Camp_Beardedrock_Aetheryte", 1280002U };
    spec.wrongCity      = { 230U, "Limsa_Aetheryte", 1280001U };
    spec.wrongCamp      = { 129U, "Camp_Skullvalley_Aetheryte", 1280003U };
    spec.delegatedEvent = "processEvent025";
    ExerciseStarterAetheryte(spec);
}

namespace
{

// Grand Company tutorial quests share one shape: the officer offers and pays
// in one talk, and a refused seal admission leaves the quest for a retry.
struct GcTutorialQuestSpec
{
    std::string_view label;
    std::uint32_t    questId             = 0;
    std::uint32_t    prerequisiteQuestId = 0;
    std::uint32_t    zoneId              = 0;
    std::string_view uniqueId;
    std::uint32_t    actorClassId = 0;
    std::uint32_t    grandCompany = 0;
    std::uint32_t    sealItemId   = 0;
    std::string_view startEvent;
    std::string_view endEvent;
};

void ExerciseGcTutorialQuest(const GcTutorialQuestSpec& quest)
{
    using namespace bahamut::test::map_lua_runtime;
    const std::uint32_t       questId = quest.questId;
    const auto                officer = FindProductionActor({ quest.label, quest.zoneId, quest.uniqueId, quest.actorClassId });
    bahamut::test::PlayerSpec spec;
    spec.zoneId          = officer.zoneId;
    spec.position        = officer.position;
    spec.mainSkill       = 3U;
    spec.mainSkillLevel  = 22U;
    spec.gmLevel         = 3U;
    spec.completedQuests = { quest.prerequisiteQuestId };
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    app.RegisterPlayer(spec);
    bahamut::test::TestPlayer player(app, spec.sessionId);
    REQUIRE(player.Login().succeeded);

    // 9800 plus the 250 reward exceeds the 10000 recruit cap, so admission refuses.
    bool              refuseFirst = false;
    const std::string sealCommand = " " + std::to_string(quest.sealItemId) + " ";
    SECTION("induction makes the reward admissible and completes in the resumed Start hook")
    {
    }
    SECTION("a near-full wallet refuses and a later talk retries after freeing space")
    {
        refuseFirst = true;
        REQUIRE(player.SendChat("!addcurrency" + sealCommand + "9800").succeeded);
    }

    const auto character = [&]() -> const bahamut::map::CharacterCore&
    {
        const auto* session = app.Runtime().Sessions().GetSession(spec.sessionId);
        REQUIRE(session != nullptr);
        REQUIRE(session->character.has_value());
        return *session->character;
    };
    const auto seals = [&]()
    {
        std::uint32_t amount = 0U;
        for (const auto& package : character().itemPackages)
        {
            if (package.packageId == 0x0063U)
            {
                for (const auto& item : package.items)
                {
                    if (item.itemId == quest.sealItemId)
                    {
                        amount += item.quantity;
                    }
                }
            }
        }
        return amount;
    };
    const auto recruitRank = [&]() -> std::uint8_t
    {
        const auto& core = character();
        return quest.grandCompany == 1U ? core.gcRankLimsa : quest.grandCompany == 2U ? core.gcRankGridania
                                                                                      : core.gcRankUldah;
    };
    const auto talk = [&]()
    {
        const auto packet = BuildEventStartPacket(spec.sessionId, officer.actorId, officer.actorId, 0U, 0U, 1U, "talkDefault", { 0x0F });
        REQUIRE(packet.has_value());
        auto result = ProcessClientSubPacket(app.Runtime(), *packet);
        INFO(bahamut::map::ToString(result.error));
        REQUIRE(result.Succeeded());
        return result;
    };
    const auto reply = [&](const std::vector<std::uint8_t>& answer)
    {
        const auto packet = BuildEventUpdatePacket(spec.sessionId, officer.actorId, 0U, 0U, 0U, 1U, answer);
        REQUIRE(packet.has_value());
        auto result = ProcessClientSubPacket(app.Runtime(), *packet);
        INFO(bahamut::map::ToString(result.error));
        REQUIRE(result.Succeeded());
        return result;
    };
    const auto initialSeals  = seals();
    auto       expectedSeals = initialSeals;
    REQUIRE(recruitRank() == 0U);
    const auto initialExp = character().classExperience.gla;
    const auto marker     = bahamut::map::BuildQuestTransitionMarkerName(questId, "completion:event");
    REQUIRE(marker.has_value());
    REQUIRE(player.GetCharVar(*marker) == 0);
    REQUIRE(ContainsRunEventFunction(talk(), quest.startEvent));
    REQUIRE_FALSE(player.HasQuest(questId));
    auto completion = reply({ 0x00, 0, 0, 0, 1, 0x0F });
    // Acceptance inducts a recruit: the company rank is 127 and no allegiance is set.
    CHECK(recruitRank() == 127U);
    CHECK(character().gcCurrent == 0U);

    if (refuseFirst)
    {
        CHECK_FALSE(ContainsRunEventFunction(completion, quest.endEvent));
        REQUIRE(player.HasQuest(questId));
        CHECK(player.QuestPhase(questId) == 0U);
        CHECK(player.QuestEnpcFlag(questId, quest.actorClassId) == 2);
        CHECK(player.GetCharVar(*marker) == 0);
        CHECK(seals() == initialSeals);
        CHECK(character().classExperience.gla == initialExp);
        CHECK(std::count(character().completedQuests.begin(), character().completedQuests.end(), questId) == 0);
        REQUIRE(player.SendChat("!delcurrency" + sealCommand + "300").succeeded);
        expectedSeals -= 300U;
        completion = talk();
        CHECK_FALSE(ContainsRunEventFunction(completion, quest.startEvent));
    }

    REQUIRE(ContainsRunEventFunction(completion, quest.endEvent));
    CHECK(player.GetCharVar(*marker) == 0);
    CHECK(seals() == expectedSeals);
    CHECK(character().gcCurrent == 0U);
    // The transition records only after the closing event resumes; the native
    // side rejects any other cause, so the checks below prove it on both paths.
    REQUIRE(reply({ 0x0F }).Succeeded());
    // Completion resets the milestone CharVar after the transition has paid.
    CHECK(player.GetCharVar(*marker) == 0);
    CHECK_FALSE(player.HasQuest(questId));
    CHECK(std::count(character().completedQuests.begin(), character().completedQuests.end(), questId) == 1);
    CHECK(seals() == expectedSeals + 250U);
    CHECK(character().classExperience.gla == initialExp + 1100U);
    const auto menu = talk();
    CHECK(ContainsRunEventFunction(menu, "eventTalkExclusive"));
    CHECK_FALSE(ContainsRunEventFunction(menu, quest.startEvent));
    CHECK_FALSE(ContainsRunEventFunction(menu, quest.endEvent));
    CHECK(seals() == expectedSeals + 250U);
    CHECK(character().classExperience.gla == initialExp + 1100U);
    const auto saved = bahamut::map::LoadCharacterCore(spec.sessionId);
    REQUIRE(saved.Succeeded());
    CHECK(std::count(saved.character->completedQuests.begin(), saved.character->completedQuests.end(), questId) == 1);
    CHECK(saved.character->classExperience.gla == initialExp + 1100U);
}

} // namespace

TEST_CASE("Kindling a Flame completes once through production Aubrey", "[map][lua][quest][grandcompany][database][quest-spawn-routing]")
{
    ExerciseGcTutorialQuest({ "Kindling", 111802U, 111801U, 233U, "Flame_Aubrey", 1500198U, 3U, 1000203U, "processEventAUBREYStart", "processEventAUBREYFinal" });
}

TEST_CASE("Why Did It Have to Be Snakes completes once through production Fulke", "[map][lua][quest][grandcompany][database][quest-spawn-routing]")
{
    ExerciseGcTutorialQuest({ "Snakes", 111602U, 111601U, 234U, "Serpent_Fulke", 1500200U, 2U, 1000202U, "processEventFulkeStart", "processEventFulkeEnd" });
}

TEST_CASE("Testing the Waters completes once through production Guincum", "[map][lua][quest][grandcompany][database][quest-spawn-routing]")
{
    ExerciseGcTutorialQuest({ "Testing", 111402U, 111401U, 232U, "Storm_Guincum", 1500199U, 1U, 1000201U, "processEventGUINCUMStart", "processEventGUINCUMEnd" });
}

TEST_CASE("Seals for the Whorl settles in one talk through production Grizzly Gnat", "[map][lua][quest][grandcompany][database][quest-spawn-routing]")
{
    using namespace bahamut::test::map_lua_runtime;
    constexpr std::uint32_t   questId    = 111403U;
    const auto                gnat       = FindProductionActor({ "Whorl", 232U, "Storm_Grizzlygnat", 1500202U });
    const std::string_view    startEvent = "processEventFHILAHCTStart";
    bahamut::test::PlayerSpec spec;
    spec.zoneId          = gnat.zoneId;
    spec.position        = gnat.position;
    spec.mainSkill       = 3U;
    spec.mainSkillLevel  = 22U;
    spec.gmLevel         = 3U;
    spec.completedQuests = { 111402U };
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    app.RegisterPlayer(spec);
    bahamut::test::TestPlayer player(app, spec.sessionId);
    const auto                login = player.Login();
    REQUIRE(login.succeeded);

    // The company shop template shows the offer icon on spawn, which streams
    // in after the client's ZoneInComplete.
    const auto zoneIn = player.CompleteZoneIn();
    REQUIRE(zoneIn.succeeded);
    std::optional<std::uint8_t> spawnIcon;
    for (const auto* sends : { &login.zoneInClientSends, &zoneIn.clientSends, &zoneIn.zoneInClientSends })
    {
        for (const auto& send : *sends)
        {
            if (send.opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SetActorQuestGraphic) &&
                send.sourceId == gnat.actorId && !send.payload.empty())
            {
                spawnIcon = send.payload[0];
            }
        }
    }
    REQUIRE(spawnIcon.has_value());
    CHECK(*spawnIcon == 0x2U);

    const auto character = [&]() -> const bahamut::map::CharacterCore&
    {
        const auto* session = app.Runtime().Sessions().GetSession(spec.sessionId);
        REQUIRE(session != nullptr);
        REQUIRE(session->character.has_value());
        return *session->character;
    };
    // The quest pays no seals, so every Grand Company seal stack stays empty.
    const auto sealCount = [&](const bahamut::map::CharacterCore& core)
    {
        std::uint32_t amount = 0U;
        for (const auto& package : core.itemPackages)
        {
            if (package.packageId == bahamut::map::kCharacterItemPackageCurrencyCrystals)
            {
                for (const auto& item : package.items)
                {
                    amount += item.itemId >= 1000201U && item.itemId <= 1000203U ? item.quantity : 0U;
                }
            }
        }
        return amount;
    };
    const auto completedCount = [&](const bahamut::map::CharacterCore& core)
    {
        return std::count(core.completedQuests.begin(), core.completedQuests.end(), questId);
    };
    const auto talk = [&]()
    {
        const auto packet = BuildEventStartPacket(spec.sessionId, gnat.actorId, gnat.actorId, 0U, 0U, 1U, "talkDefault", { 0x0F });
        REQUIRE(packet.has_value());
        auto result = ProcessClientSubPacket(app.Runtime(), *packet);
        INFO(bahamut::map::ToString(result.error));
        REQUIRE(result.Succeeded());
        return result;
    };
    const auto reply = [&](const std::vector<std::uint8_t>& answer)
    {
        const auto packet = BuildEventUpdatePacket(spec.sessionId, gnat.actorId, 0U, 0U, 0U, 1U, answer);
        REQUIRE(packet.has_value());
        auto result = ProcessClientSubPacket(app.Runtime(), *packet);
        INFO(bahamut::map::ToString(result.error));
        REQUIRE(result.Succeeded());
        return result;
    };
    const auto initialExp = character().classExperience.gla;
    const auto marker     = bahamut::map::BuildQuestTransitionMarkerName(questId, "completion:event");
    REQUIRE(marker.has_value());
    REQUIRE(ContainsRunEventFunction(talk(), startEvent));
    REQUIRE_FALSE(player.HasQuest(questId));

    SECTION("answer 1 accepts and settles in the same talk")
    {
        const auto completion = reply({ 0x00, 0, 0, 0, 1, 0x0F });
        // The quest has no closing event, and acceptance inducts no recruit.
        CHECK_FALSE(ContainsRunEventFunction(completion, "processEventFHILAHCTEnd"));
        CHECK_FALSE(player.HasQuest(questId));
        CHECK(player.GetCharVar(*marker) == 0);
        CHECK(completedCount(character()) == 1);
        CHECK(character().classExperience.gla == initialExp + 1100U);
        CHECK(sealCount(character()) == 0U);
        CHECK(character().gcCurrent == 0U);
        CHECK(character().gcRankLimsa == 0U);
        const auto saved = bahamut::map::LoadCharacterCore(spec.sessionId);
        REQUIRE(saved.Succeeded());
        CHECK(completedCount(*saved.character) == 1);
        CHECK(saved.character->classExperience.gla == initialExp + 1100U);
        CHECK(sealCount(*saved.character) == 0U);
        CHECK(saved.character->gcRankLimsa == 0U);

        // The shop template answers again once the quest no longer owns the talk.
        const auto menu = talk();
        CHECK(ContainsRunEventFunction(menu, "eventTalkStepCantUse"));
        CHECK_FALSE(ContainsRunEventFunction(menu, startEvent));
        CHECK(character().classExperience.gla == initialExp + 1100U);
    }
    SECTION("any other answer leaves no quest and pays nothing")
    {
        (void)reply({ 0x00, 0, 0, 0, 2, 0x0F });
        CHECK_FALSE(player.HasQuest(questId));
        CHECK(completedCount(character()) == 0);
        CHECK(character().classExperience.gla == initialExp);
        CHECK(ContainsRunEventFunction(talk(), startEvent));
    }
}

namespace
{

// Faults one statement, or the COMMIT of the transaction that inserted a
// completed quest, and passes everything else to the installed backend.
class QuestSettlementFaultDatabase final : public bahamut::db::Database
{
public:
    enum class CommitFault
    {
        None,
        Refuse,
        LostAck
    };

    QuestSettlementFaultDatabase()
    : production_(bahamut::db::GetDatabase())
    {
    }

    void FailOnce(std::string_view sql)
    {
        failSql_ = std::string(sql);
    }

    void FaultSettlementCommit(CommitFault fault)
    {
        commitFault_ = fault;
    }

    std::unique_ptr<bahamut::db::ResultSet> Execute(const std::string& sql, const std::vector<bahamut::db::BoundValue>& params) override
    {
        if (!failSql_.empty() && sql == failSql_)
        {
            failSql_.clear();
            bahamut::db::detail::SetLastErrorNumber(1);
            return nullptr;
        }
        if (sql == bahamut::map::kInsertCompletedQuestStrictSql)
        {
            completionSeen_ = true;
        }
        if (sql == "ROLLBACK")
        {
            completionSeen_ = false;
        }
        if (sql != "COMMIT")
        {
            return production_.Execute(sql, params);
        }
        const bool        settlement = std::exchange(completionSeen_, false);
        const CommitFault fault      = settlement ? std::exchange(commitFault_, CommitFault::None) : CommitFault::None;
        if (fault == CommitFault::Refuse)
        {
            bahamut::db::detail::SetLastErrorNumber(1);
            return nullptr;
        }
        auto actual = production_.Execute(sql, params);
        if (fault == CommitFault::LostAck && actual)
        {
            bahamut::db::detail::SetLastErrorNumber(2013);
            return nullptr;
        }
        return actual;
    }

    std::string GetVersion() override
    {
        return production_.GetVersion();
    }

    std::string GetDriverVersion() override
    {
        return production_.GetDriverVersion();
    }

private:
    bahamut::db::Database& production_;
    std::string            failSql_;
    bool                   completionSeen_ = false;
    CommitFault            commitFault_    = CommitFault::None;
};

} // namespace

TEST_CASE("Kindling a Flame settles natively once through faults and retries", "[map][lua][quest][grandcompany][database][quest-spawn-routing]")
{
    using namespace bahamut::test::map_lua_runtime;
    constexpr std::uint32_t   questId = 111802U;
    constexpr std::uint32_t   sealId  = 1000203U;
    const auto                officer = FindProductionActor({ "Kindling", 233U, "Flame_Aubrey", 1500198U });
    bahamut::test::PlayerSpec spec;
    spec.zoneId          = officer.zoneId;
    spec.position        = officer.position;
    spec.mainSkill       = 3U;
    spec.mainSkillLevel  = 22U;
    spec.gmLevel         = 4U; // !setplayerlevel needs level 4.
    spec.completedQuests = { 111801U };
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    app.RegisterPlayer(spec);
    bahamut::test::TestPlayer player(app, spec.sessionId);
    REQUIRE(player.Login().succeeded);
    QuestSettlementFaultDatabase                faults;
    bahamut::db::testing::ScopedDatabaseInstall install(&faults);
    const std::string                           sealCommand = " " + std::to_string(sealId) + " ";

    const auto session = [&]() -> bahamut::map::MapSession&
    {
        auto* live = app.Runtime().Sessions().GetSession(spec.sessionId);
        REQUIRE(live != nullptr);
        REQUIRE(live->character.has_value());
        return *live;
    };
    const auto character = [&]() -> const bahamut::map::CharacterCore&
    {
        return *session().character;
    };
    const auto currency = [&](const bahamut::map::CharacterCore& core, std::uint32_t itemId)
    {
        std::uint32_t amount = 0U;
        for (const auto& package : core.itemPackages)
        {
            if (package.packageId == bahamut::map::kCharacterItemPackageCurrencyCrystals)
            {
                for (const auto& item : package.items)
                {
                    amount += item.itemId == itemId ? item.quantity : 0U;
                }
            }
        }
        return amount;
    };
    const auto completedCount = [&](const bahamut::map::CharacterCore& core)
    {
        return std::count(core.completedQuests.begin(), core.completedQuests.end(), questId);
    };
    const auto saved = [&]()
    {
        auto loaded = bahamut::map::LoadCharacterCore(spec.sessionId);
        REQUIRE(loaded.Succeeded());
        return *loaded.character;
    };
    const auto savedActive = [&]()
    {
        const auto core = saved();
        return std::any_of(core.scenarioQuests.begin(), core.scenarioQuests.end(), [&](const bahamut::map::CharacterScenarioQuest& quest)
                           {
                               return (quest.questId & bahamut::map::kCharacterScenarioQuestIdMask) == questId;
                           });
    };
    // Refused steps may fail the packet, so these return the result unchecked.
    const auto talk = [&]()
    {
        const auto packet = BuildEventStartPacket(spec.sessionId, officer.actorId, officer.actorId, 0U, 0U, 1U, "talkDefault", { 0x0F });
        REQUIRE(packet.has_value());
        return ProcessClientSubPacket(app.Runtime(), *packet);
    };
    const auto reply = [&](const std::vector<std::uint8_t>& answer)
    {
        const auto packet = BuildEventUpdatePacket(spec.sessionId, officer.actorId, 0U, 0U, 0U, 1U, answer);
        REQUIRE(packet.has_value());
        return ProcessClientSubPacket(app.Runtime(), *packet);
    };
    const std::vector<std::uint8_t> accept = { 0x00, 0, 0, 0, 1, 0x0F };
    const std::vector<std::uint8_t> close  = { 0x0F };

    const auto initialSeals = currency(character(), sealId);
    const auto initialExp   = character().classExperience.gla;
    const auto checkUnpaid  = [&]()
    {
        CHECK(player.HasQuest(questId));
        CHECK(savedActive());
        CHECK(completedCount(character()) == 0);
        CHECK(completedCount(saved()) == 0);
        CHECK(character().classExperience.gla == initialExp);
        CHECK(saved().classExperience.gla == initialExp);
    };
    const auto checkPaidOnce = [&](std::uint32_t sealBase)
    {
        CHECK_FALSE(player.HasQuest(questId));
        CHECK_FALSE(savedActive());
        CHECK(completedCount(character()) == 1);
        CHECK(completedCount(saved()) == 1);
        CHECK(currency(character(), sealId) == sealBase + 250U);
        CHECK(currency(saved(), sealId) == sealBase + 250U);
        CHECK(character().classExperience.gla == initialExp + 1100U);
        CHECK(saved().classExperience.gla == initialExp + 1100U);
        CHECK_FALSE(session().questOutcomeReload.has_value());
    };
    // Accepts and reaches the Final event whose close settles the quest.
    const auto acceptToFinal = [&]()
    {
        REQUIRE(ContainsRunEventFunction(talk(), "processEventAUBREYStart"));
        const auto offered = reply(accept);
        INFO(bahamut::map::ToString(offered.error));
        REQUIRE(offered.Succeeded());
        REQUIRE(player.HasQuest(questId));
        REQUIRE(ContainsRunEventFunction(offered, "processEventAUBREYFinal"));
    };
    // A wallet without room refuses before Final and keeps the accepted quest.
    const auto acceptRefused = [&]()
    {
        REQUIRE(ContainsRunEventFunction(talk(), "processEventAUBREYStart"));
        const auto offered = reply(accept);
        INFO(bahamut::map::ToString(offered.error));
        REQUIRE(offered.Succeeded());
        REQUIRE(player.HasQuest(questId));
        CHECK_FALSE(ContainsRunEventFunction(offered, "processEventAUBREYFinal"));
    };
    const auto retryToPaid = [&](std::uint32_t sealBase)
    {
        REQUIRE(ContainsRunEventFunction(talk(), "processEventAUBREYFinal"));
        const auto closed = reply(close);
        INFO(bahamut::map::ToString(closed.error));
        CHECK(closed.Succeeded());
        checkPaidOnce(sealBase);
    };

    SECTION("a fault at any settlement write leaves the quest active and unpaid")
    {
        for (const std::string_view sql : { bahamut::map::kSaveCharacterClassExperienceSql, bahamut::map::kInsertServerItemSql, bahamut::map::kInsertCompletedQuestStrictSql, bahamut::map::kDeleteCharacterVarsByPrefixSql })
        {
            CAPTURE(sql);
            if (!player.HasQuest(questId))
            {
                acceptToFinal();
            }
            else
            {
                REQUIRE(ContainsRunEventFunction(talk(), "processEventAUBREYFinal"));
            }
            faults.FailOnce(sql);
            (void)reply(close);
            checkUnpaid();
            CHECK(currency(character(), sealId) == initialSeals);
            CHECK_FALSE(session().questOutcomeReload.has_value());
        }
        retryToPaid(initialSeals);
    }
    SECTION("a refused save holds the session until the retry proves it rolled back")
    {
        acceptToFinal();
        faults.FaultSettlementCommit(QuestSettlementFaultDatabase::CommitFault::Refuse);
        CHECK_FALSE(reply(close).Succeeded());
        CHECK(session().questOutcomeReload.has_value());
        checkUnpaid();
        retryToPaid(initialSeals);
    }
    SECTION("a lost acknowledgement resolves on the next conflicting action and publishes once")
    {
        acceptToFinal();
        faults.FaultSettlementCommit(QuestSettlementFaultDatabase::CommitFault::LostAck);
        CHECK_FALSE(reply(close).Succeeded());
        REQUIRE(session().questOutcomeReload.has_value());
        CHECK(completedCount(saved()) == 1);
        CHECK(completedCount(character()) == 0);
        const auto gil = currency(character(), 1000001U);

        // An unreadable fence keeps the hold and refuses the inventory change.
        faults.FailOnce(bahamut::map::kLockCharacterRowSql);
        (void)player.SendChat("!addcurrency 1000001 1");
        CHECK(session().questOutcomeReload.has_value());
        CHECK(currency(character(), 1000001U) == gil);

        (void)player.SendChat("!addcurrency 1000001 1");
        checkPaidOnce(initialSeals);
        CHECK(currency(character(), 1000001U) == gil + 1U);
        const auto menu = talk();
        CHECK_FALSE(ContainsRunEventFunction(menu, "processEventAUBREYFinal"));
        CHECK(currency(character(), sealId) == initialSeals + 250U);
    }
    SECTION("seals added between Final and the close refuse without paying")
    {
        acceptToFinal();
        REQUIRE(player.SendChat("!addcurrency" + sealCommand + "9800").succeeded);
        (void)reply(close);
        checkUnpaid();
        CHECK(currency(character(), sealId) == initialSeals + 9800U);
        REQUIRE(player.SendChat("!delcurrency" + sealCommand + "300").succeeded);
        retryToPaid(initialSeals + 9500U);
    }
    SECTION("a duplicate close pays once")
    {
        acceptToFinal();
        CHECK(reply(close).Succeeded());
        checkPaidOnce(initialSeals);
        (void)reply(close);
        checkPaidOnce(initialSeals);
    }
    SECTION("an abandoned quest can be accepted again and pays once")
    {
        REQUIRE(player.SendChat("!addcurrency" + sealCommand + "9800").succeeded);
        acceptRefused();
        checkUnpaid();
        REQUIRE(player.SendChat("!quest remove 111802").succeeded);
        CHECK_FALSE(player.HasQuest(questId));
        CHECK_FALSE(savedActive());
        REQUIRE(player.SendChat("!delcurrency" + sealCommand + "300").succeeded);
        acceptToFinal();
        CHECK(character().gcRankUldah == 127U);
        CHECK(reply(close).Succeeded());
        checkPaidOnce(initialSeals + 9500U);
    }
    SECTION("an earlier per-call milestone completes without paying again")
    {
        REQUIRE(player.SendChat("!addcurrency" + sealCommand + "9800").succeeded);
        acceptRefused();
        checkUnpaid();
        const auto marker = bahamut::map::BuildQuestTransitionMarkerName(questId, "completion:event");
        REQUIRE(marker.has_value());
        REQUIRE(bahamut::map::SetCharacterVar(spec.sessionId, *marker, 1, 0).Succeeded());
        player.SeedCharVar(*marker, 1);
        REQUIRE(player.SendChat("!delcurrency" + sealCommand + "300").succeeded);
        REQUIRE(ContainsRunEventFunction(talk(), "processEventAUBREYFinal"));
        CHECK(reply(close).Succeeded());
        CHECK_FALSE(player.HasQuest(questId));
        CHECK(completedCount(saved()) == 1);
        CHECK(currency(saved(), sealId) == initialSeals + 9500U);
        CHECK(saved().classExperience.gla == initialExp);
        CHECK(character().classExperience.gla == initialExp);
    }
    SECTION("a run replaced while Final is open is not settled")
    {
        acceptToFinal();
        (void)player.SendChat("!quest remove 111802");
        (void)player.SendChat("!quest add 111802");
        REQUIRE(player.HasQuest(questId));
        (void)reply(close);
        checkUnpaid();
        CHECK(currency(character(), sealId) == initialSeals);
        CHECK(currency(saved(), sealId) == initialSeals);
    }
    SECTION("a held settlement refuses a level change until it resolves")
    {
        acceptToFinal();
        faults.FaultSettlementCommit(QuestSettlementFaultDatabase::CommitFault::LostAck);
        CHECK_FALSE(reply(close).Succeeded());
        REQUIRE(session().questOutcomeReload.has_value());
        const auto level = character().classLevels.gla;

        faults.FailOnce(bahamut::map::kLockCharacterRowSql);
        (void)player.SendChat("!setplayerlevel 30");
        CHECK(session().questOutcomeReload.has_value());
        CHECK(character().classLevels.gla == level);
        CHECK(saved().classExperience.gla == initialExp + 1100U);

        (void)player.SendChat("!addcurrency 1000001 1");
        checkPaidOnce(initialSeals);
    }
    SECTION("a failed recruit induction leaves neither the quest nor the rank")
    {
        REQUIRE(ContainsRunEventFunction(talk(), "processEventAUBREYStart"));
        faults.FailOnce(bahamut::map::kSaveGrandCompanySql);
        (void)reply(accept);
        CHECK_FALSE(player.HasQuest(questId));
        CHECK_FALSE(savedActive());
        CHECK(character().gcRankUldah == 0U);
        CHECK(saved().gcRankUldah == 0U);
        CHECK(completedCount(saved()) == 0);
    }
}

namespace
{

// The first Grand Company quests end alike: the officer takes the key item
// issued at Seq 20 and pays EXP in one native settlement at Seq 30.
struct GcFirstQuestSpec
{
    std::string_view label;
    std::uint32_t    questId = 0;
    std::uint32_t    zoneId  = 0;
    std::string_view uniqueId;
    std::uint32_t    actorClassId = 0;
    std::uint32_t    keyItemId    = 0;
    std::uint32_t    exp          = 0;
    std::string_view clearEvent;
};

constexpr std::array<GcFirstQuestSpec, 3> kGcFirstQuests{ {
    { "Breaking", 111601U, 234U, "Serpent_Fulke", 1500200U, 11000251U, 1541U, "processEventClear" },
    { "Integrity", 111401U, 232U, "Storm_Guincum", 1500199U, 11000254U, 1760U, "processEvent_050" },
    { "Career", 111801U, 233U, "Flame_Aubrey", 1500198U, 11000252U, 1760U, "processEvent_050" },
} };

void ExerciseGcFirstQuest(const GcFirstQuestSpec& quest, const bool exerciseFaults)
{
    using namespace bahamut::test::map_lua_runtime;
    const std::uint32_t       questId   = quest.questId;
    const std::uint32_t       keyItemId = quest.keyItemId;
    const auto                officer   = FindProductionActor({ quest.label, quest.zoneId, quest.uniqueId, quest.actorClassId });
    bahamut::test::PlayerSpec spec;
    spec.zoneId         = officer.zoneId;
    spec.position       = officer.position;
    spec.mainSkill      = 3U;
    spec.mainSkillLevel = 22U;
    spec.gmLevel        = 3U;
    spec.quests         = { { questId, 3U } };
    // Seq 30 at journal phase 3, holding the issued key item.
    auto seeded = bahamut::test::MakeTestCharacter(spec);
    seeded.vars.push_back({ bahamut::map::BuildQuestProgVarName(questId), 30, 0U });
    for (auto& package : seeded.itemPackages)
    {
        if (package.packageId == bahamut::map::kCharacterItemPackageKeyItems)
        {
            package.items.push_back({ 0U, keyItemId, 1U, 1U, std::nullopt, std::nullopt });
        }
    }
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    app.RegisterCharacter(std::move(seeded));
    bahamut::test::TestPlayer player(app, spec.sessionId);
    REQUIRE(player.Login().succeeded);
    QuestSettlementFaultDatabase                faults;
    bahamut::db::testing::ScopedDatabaseInstall install(&faults);

    const auto session = [&]() -> bahamut::map::MapSession&
    {
        auto* live = app.Runtime().Sessions().GetSession(spec.sessionId);
        REQUIRE(live != nullptr);
        REQUIRE(live->character.has_value());
        return *live;
    };
    const auto character = [&]() -> const bahamut::map::CharacterCore&
    {
        return *session().character;
    };
    const auto held = [](const bahamut::map::CharacterCore& core, std::uint16_t packageId, std::uint32_t itemId)
    {
        std::uint32_t amount = 0U;
        for (const auto& package : core.itemPackages)
        {
            if (package.packageId == packageId)
            {
                for (const auto& item : package.items)
                {
                    amount += item.itemId == itemId ? item.quantity : 0U;
                }
            }
        }
        return amount;
    };
    const auto keyItems = [&](const bahamut::map::CharacterCore& core)
    {
        return held(core, bahamut::map::kCharacterItemPackageKeyItems, keyItemId);
    };
    const auto saved = [&]()
    {
        auto loaded = bahamut::map::LoadCharacterCore(spec.sessionId);
        REQUIRE(loaded.Succeeded());
        return *loaded.character;
    };
    const auto completedCount = [&](const bahamut::map::CharacterCore& core)
    {
        return std::count(core.completedQuests.begin(), core.completedQuests.end(), questId);
    };
    // Refused steps may fail the packet, so these return the result unchecked.
    const auto talk = [&]()
    {
        const auto packet = BuildEventStartPacket(spec.sessionId, officer.actorId, officer.actorId, 0U, 0U, 1U, "talkDefault", { 0x0F });
        REQUIRE(packet.has_value());
        return ProcessClientSubPacket(app.Runtime(), *packet);
    };
    const auto close = [&]()
    {
        const auto packet = BuildEventUpdatePacket(spec.sessionId, officer.actorId, 0U, 0U, 0U, 1U, { 0x0F });
        REQUIRE(packet.has_value());
        return ProcessClientSubPacket(app.Runtime(), *packet);
    };
    const auto openClear = [&]()
    {
        REQUIRE(ContainsRunEventFunction(talk(), quest.clearEvent));
    };

    const auto initialExp = character().classExperience.gla;
    REQUIRE(keyItems(character()) == 1U);
    bahamut::map::CharacterInventoryItem keyItem;
    for (const auto& package : character().itemPackages)
    {
        for (const auto& item : package.items)
        {
            if (package.packageId == bahamut::map::kCharacterItemPackageKeyItems && item.itemId == keyItemId)
            {
                keyItem = item;
            }
        }
    }
    REQUIRE(keyItem.serverItemId != 0U);

    const auto checkUnsettled = [&](std::uint32_t storedKeyItems)
    {
        CHECK(player.HasQuest(questId));
        CHECK(player.GetCharVar(bahamut::map::BuildQuestProgVarName(questId)) == 30);
        CHECK(completedCount(character()) == 0);
        CHECK(character().classExperience.gla == initialExp);
        const auto stored = saved();
        CHECK(completedCount(stored) == 0);
        CHECK(stored.classExperience.gla == initialExp);
        CHECK(keyItems(stored) == storedKeyItems);
        CHECK_FALSE(session().questOutcomeReload.has_value());
    };
    const auto checkSettledOnce = [&]()
    {
        CHECK_FALSE(player.HasQuest(questId));
        CHECK(completedCount(character()) == 1);
        CHECK(keyItems(character()) == 0U);
        CHECK(character().classExperience.gla == initialExp + quest.exp);
        const auto stored = saved();
        CHECK(completedCount(stored) == 1);
        CHECK(keyItems(stored) == 0U);
        CHECK(stored.classExperience.gla == initialExp + quest.exp);
        CHECK_FALSE(session().questOutcomeReload.has_value());
    };
    // After settling, the officer no longer opens the clear scene and nothing pays again.
    const auto checkNoRepeat = [&]()
    {
        CHECK_FALSE(ContainsRunEventFunction(talk(), quest.clearEvent));
        (void)close();
        checkSettledOnce();
    };
    const auto relinkKeyItem = [&]()
    {
        REQUIRE(bahamut::db::PreparedStmt(
                    std::string(bahamut::map::kInsertCharacterInventoryItemSql),
                    spec.sessionId,
                    bahamut::map::kCharacterItemPackageKeyItems,
                    keyItem.serverItemId,
                    0U) != nullptr);
        for (auto& package : session().character->itemPackages)
        {
            if (package.packageId == bahamut::map::kCharacterItemPackageKeyItems)
            {
                package.items.push_back(keyItem);
            }
        }
    };

    SECTION("the close takes the key item, pays the EXP and completes in one outcome")
    {
        openClear();
        const auto closed = close();
        INFO(bahamut::map::ToString(closed.error));
        REQUIRE(closed.Succeeded());
        checkSettledOnce();
        checkNoRepeat();
    }
    if (!exerciseFaults)
    {
        return;
    }
    SECTION("a key item gone before the close refuses, and a later talk retries")
    {
        openClear();
        // Another path drops the key item while the clear scene is open.
        REQUIRE(bahamut::db::PreparedStmt("DELETE FROM chara_inventory WHERE item_instance_id = ?", keyItem.serverItemId) != nullptr);
        for (auto& package : session().character->itemPackages)
        {
            std::erase_if(package.items, [&](const bahamut::map::CharacterInventoryItem& item)
                          {
                              return item.serverItemId == keyItem.serverItemId;
                          });
        }
        (void)close();
        checkUnsettled(0U);
        CHECK(keyItems(character()) == 0U);
        CHECK_FALSE(ContainsRunEventFunction(talk(), quest.clearEvent));
        (void)close();
        checkUnsettled(0U);

        relinkKeyItem();
        openClear();
        REQUIRE(close().Succeeded());
        checkSettledOnce();
    }
    SECTION("a stored key item that changed after preparation rolls back, and a later talk retries")
    {
        openClear();
        REQUIRE(bahamut::db::PreparedStmt("UPDATE item_instances SET quantity = ? WHERE id = ?", 2U, keyItem.serverItemId) != nullptr);
        (void)close();
        checkUnsettled(2U);
        CHECK(keyItems(character()) == 1U);

        REQUIRE(bahamut::db::PreparedStmt("UPDATE item_instances SET quantity = ? WHERE id = ?", 1U, keyItem.serverItemId) != nullptr);
        openClear();
        REQUIRE(close().Succeeded());
        checkSettledOnce();
    }
    SECTION("a lost acknowledgement recovers the removal with the payment and pays once")
    {
        openClear();
        faults.FaultSettlementCommit(QuestSettlementFaultDatabase::CommitFault::LostAck);
        CHECK_FALSE(close().Succeeded());
        REQUIRE(session().questOutcomeReload.has_value());
        CHECK(keyItems(character()) == 1U);
        CHECK(completedCount(character()) == 0);
        const auto stored = saved();
        CHECK(completedCount(stored) == 1);
        CHECK(keyItems(stored) == 0U);
        CHECK(stored.classExperience.gla == initialExp + quest.exp);

        const auto gil = held(character(), bahamut::map::kCharacterItemPackageCurrencyCrystals, 1000001U);
        (void)player.SendChat("!addcurrency 1000001 1");
        checkSettledOnce();
        CHECK(held(character(), bahamut::map::kCharacterItemPackageCurrencyCrystals, 1000001U) == gil + 1U);
        checkNoRepeat();
    }
}

} // namespace

TEST_CASE("first Grand Company quest callers retain their settlement parameters", "[map][lua][quest][grandcompany][data][quest-spawn-routing]")
{
    bahamut::lua::LuaHost host(bahamut::test::map_lua_runtime::ProjectScriptsRoot());
    REQUIRE(host.StartupLoadFailures().empty());
    sol::state_view state(host.RawState());
    for (const auto& quest : kGcFirstQuests)
    {
        CAPTURE(quest.questId);
        const auto officer = FindProductionActor({ quest.label, quest.zoneId, quest.uniqueId, quest.actorClassId });
        CHECK(officer.zoneId == quest.zoneId);
        CHECK(officer.actorClassId == quest.actorClassId);
        state["gcFirstQuestExpected"] = state.create_table_with(
            "questId", quest.questId, "zoneId", quest.zoneId, "uniqueId", std::string(quest.uniqueId), "actorClassId", quest.actorClassId, "keyItemId", quest.keyItemId, "exp", quest.exp, "clearEvent", std::string(quest.clearEvent));
        const auto checked = state.safe_script(R"lua(
local expected = gcFirstQuestExpected
local quest = assert(Quest.getByQuestId(expected.questId))
assert(quest.settlement == 'native')
assert(quest.phases[3].enpcs[1].enpc == expected.actorClassId)
local section = quest.sections[4]
assert(section.check(nil, 30))
local callback = assert(section[expected.zoneId][expected.uniqueId].onTrigger)
local captured
local active = {}
function active:settle(spec)
    assert(captured == nil)
    captured = spec
    return 'applied'
end
local keyItemReads, delegates, ends = 0, 0, 0
local player = {}
function player:getQuest(id)
    assert(id == expected.questId)
    return active
end
function player:getCharVar(name)
    if name == 'Quest[' .. expected.questId .. ']Prog' then
        return 30
    end
    assert(name == 'Quest[' .. expected.questId .. ']Milestone:completion:event')
    return 0
end
local keyItems = {}
function keyItems:hasItem(itemId)
    assert(itemId == expected.keyItemId)
    keyItemReads = keyItemReads + 1
    return true
end
function player:getItemPackage(packageId)
    assert(packageId == 100)
    return keyItems
end
function player:endEvent()
    ends = ends + 1
end
callClientFunction = function(recipient, name, argumentPlayer, owner, eventName, ...)
    assert(recipient == player and argumentPlayer == player and owner == active)
    assert(name == 'delegateEvent' and eventName == expected.clearEvent)
    assert(select('#', ...) == 0)
    delegates = delegates + 1
end
callback(player, {}, active)
assert(keyItemReads == 1 and delegates == 1 and ends == 1)
assert(captured.milestone == 'completion:event' and captured.complete == true)
assert(captured.prog.from == 30 and captured.prog.to == 40)
assert(captured.journal.phase == 4 and captured.cause == 'coroutineComplete')
assert(captured.rewards.exp == expected.exp)
assert(#captured.rewards.consume == 1)
local consume = captured.rewards.consume[1]
assert(consume.itemId == expected.keyItemId and consume.quantity == 1 and consume.package == 100)
)lua",
                                               sol::script_pass_on_error);
        if (!checked.valid())
        {
            const sol::error error = checked;
            FAIL(error.what());
        }
    }
}

TEST_CASE("Breaking the Seals takes the Oath with its settlement once", "[map][lua][quest][grandcompany][database][quest-spawn-routing]")
{
    ExerciseGcFirstQuest(kGcFirstQuests[0], true);
}

TEST_CASE("The Price of Integrity takes the Signed Agreement with its settlement once", "[map][lua][quest][grandcompany][database][quest-spawn-routing]")
{
    ExerciseGcFirstQuest(kGcFirstQuests[1], true);
}

TEST_CASE("Career Opportunities takes the Letter with its settlement once", "[map][lua][quest][grandcompany][database][quest-spawn-routing]")
{
    // Integrity exercises the shared processEvent_050 settlement faults.
    ExerciseGcFirstQuest(kGcFirstQuests[2], false);
}

TEST_CASE("Seals for the Whorl offers Start again after a failed settlement and pays once", "[map][lua][quest][grandcompany][database][quest-spawn-routing]")
{
    using namespace bahamut::test::map_lua_runtime;
    constexpr std::uint32_t   questId = 111403U;
    const auto                gnat    = FindProductionActor({ "Whorl", 232U, "Storm_Grizzlygnat", 1500202U });
    bahamut::test::PlayerSpec spec;
    spec.zoneId          = gnat.zoneId;
    spec.position        = gnat.position;
    spec.mainSkill       = 3U;
    spec.mainSkillLevel  = 22U;
    spec.gmLevel         = 3U;
    spec.completedQuests = { 111402U };
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    app.RegisterPlayer(spec);
    bahamut::test::TestPlayer player(app, spec.sessionId);
    REQUIRE(player.Login().succeeded);
    QuestSettlementFaultDatabase                faults;
    bahamut::db::testing::ScopedDatabaseInstall install(&faults);

    const auto session = [&]() -> bahamut::map::MapSession&
    {
        auto* live = app.Runtime().Sessions().GetSession(spec.sessionId);
        REQUIRE(live != nullptr);
        REQUIRE(live->character.has_value());
        return *live;
    };
    const auto saved = [&]()
    {
        auto loaded = bahamut::map::LoadCharacterCore(spec.sessionId);
        REQUIRE(loaded.Succeeded());
        return *loaded.character;
    };
    const auto completedCount = [&](const bahamut::map::CharacterCore& core)
    {
        return std::count(core.completedQuests.begin(), core.completedQuests.end(), questId);
    };
    const auto savedActive = [&]()
    {
        const auto core = saved();
        return std::any_of(core.scenarioQuests.begin(), core.scenarioQuests.end(), [&](const bahamut::map::CharacterScenarioQuest& quest)
                           {
                               return (quest.questId & bahamut::map::kCharacterScenarioQuestIdMask) == questId;
                           });
    };
    // A failed step may fail the packet, so these return the result unchecked.
    const auto talk = [&]()
    {
        const auto packet = BuildEventStartPacket(spec.sessionId, gnat.actorId, gnat.actorId, 0U, 0U, 1U, "talkDefault", { 0x0F });
        REQUIRE(packet.has_value());
        return ProcessClientSubPacket(app.Runtime(), *packet);
    };
    const auto reply = [&](const std::vector<std::uint8_t>& answer)
    {
        const auto packet = BuildEventUpdatePacket(spec.sessionId, gnat.actorId, 0U, 0U, 0U, 1U, answer);
        REQUIRE(packet.has_value());
        return ProcessClientSubPacket(app.Runtime(), *packet);
    };
    const std::vector<std::uint8_t> accept = { 0x00, 0, 0, 0, 1, 0x0F };

    const auto initialExp    = session().character->classExperience.gla;
    const auto checkPaidOnce = [&]()
    {
        CHECK_FALSE(player.HasQuest(questId));
        CHECK_FALSE(savedActive());
        CHECK(completedCount(*session().character) == 1);
        CHECK(completedCount(saved()) == 1);
        CHECK(session().character->classExperience.gla == initialExp + 1100U);
        CHECK(saved().classExperience.gla == initialExp + 1100U);
        CHECK_FALSE(session().questOutcomeReload.has_value());
    };

    SECTION("a fault at a settlement write keeps the accepted quest unpaid")
    {
        for (const std::string_view sql : { bahamut::map::kSaveCharacterClassExperienceSql, bahamut::map::kInsertCompletedQuestStrictSql, bahamut::map::kDeleteCharacterVarsByPrefixSql })
        {
            CAPTURE(sql);
            REQUIRE(ContainsRunEventFunction(talk(), "processEventFHILAHCTStart"));
            faults.FailOnce(sql);
            (void)reply(accept);
            CHECK(player.HasQuest(questId));
            CHECK(savedActive());
            CHECK(completedCount(*session().character) == 0);
            CHECK(completedCount(saved()) == 0);
            CHECK(session().character->classExperience.gla == initialExp);
            CHECK(saved().classExperience.gla == initialExp);
            CHECK_FALSE(session().questOutcomeReload.has_value());
        }
        // The accepted quest offers Start again, and its answer settles once.
        REQUIRE(ContainsRunEventFunction(talk(), "processEventFHILAHCTStart"));
        CHECK(reply(accept).Succeeded());
        checkPaidOnce();
    }
    SECTION("a refused save holds the session until the retry proves it rolled back")
    {
        REQUIRE(ContainsRunEventFunction(talk(), "processEventFHILAHCTStart"));
        faults.FaultSettlementCommit(QuestSettlementFaultDatabase::CommitFault::Refuse);
        CHECK_FALSE(reply(accept).Succeeded());
        CHECK(session().questOutcomeReload.has_value());
        CHECK(session().character->classExperience.gla == initialExp);
        CHECK(saved().classExperience.gla == initialExp);
        REQUIRE(ContainsRunEventFunction(talk(), "processEventFHILAHCTStart"));
        CHECK(reply(accept).Succeeded());
        checkPaidOnce();
    }
    SECTION("a duplicate answer after settlement pays once")
    {
        REQUIRE(ContainsRunEventFunction(talk(), "processEventFHILAHCTStart"));
        CHECK(reply(accept).Succeeded());
        checkPaidOnce();
        (void)reply(accept);
        checkPaidOnce();
    }
}

namespace
{

// One job unlock turn-in: the quest giver, the classes it gates on and the rewards it pays once.
struct JobTurnIn
{
    std::uint32_t    questId;
    std::uint32_t    soulId;
    std::uint32_t    command;
    bahamut::ClassId mainSkill;
    bahamut::ClassId subSkill;
    std::uint32_t bahamut::map::CharacterClassExperience::* experience;
    const char*                                             secondScene;
    std::uint16_t                                           jobId;
};

void RequireJobTurnInSettlesOnce(const JobTurnIn& job, const bahamut::map::ScriptActorSpawnDefinition& giver)
{
    using namespace bahamut::test::map_lua_runtime;
    constexpr std::uint32_t hymnId  = 3020410U;
    const std::uint32_t     questId = job.questId;
    const std::uint32_t     soulId  = job.soulId;

    bahamut::test::PlayerSpec spec;
    spec.zoneId         = giver.zoneId;
    spec.position       = giver.position;
    spec.mainSkill      = static_cast<std::uint8_t>(job.mainSkill);
    spec.mainSkillLevel = 30U;
    spec.gmLevel        = 3U;
    spec.quests         = { { questId, 2U } };
    auto seeded         = bahamut::test::MakeTestCharacter(spec);
    seeded.vars.push_back({ bahamut::map::BuildQuestProgVarName(questId), 20, 0U });
    REQUIRE(seeded.classLevels.SetLevelForClassId(job.subSkill, 15U));
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    app.RegisterCharacter(std::move(seeded));
    bahamut::test::TestPlayer player(app, spec.sessionId);
    REQUIRE(player.Login().succeeded);
    QuestSettlementFaultDatabase                faults;
    bahamut::db::testing::ScopedDatabaseInstall install(&faults);

    const auto character = [&]() -> const bahamut::map::CharacterCore&
    {
        auto* live = app.Runtime().Sessions().GetSession(spec.sessionId);
        REQUIRE(live != nullptr);
        REQUIRE(live->character.has_value());
        return *live->character;
    };
    const auto saved = [&]()
    {
        auto loaded = bahamut::map::LoadCharacterCore(spec.sessionId);
        REQUIRE(loaded.Succeeded());
        return *loaded.character;
    };
    const auto held = [](const bahamut::map::CharacterCore& core, std::uint16_t packageId, std::uint32_t itemId)
    {
        std::uint32_t amount = 0U;
        for (const auto& package : core.itemPackages)
        {
            if (package.packageId == packageId)
            {
                for (const auto& item : package.items)
                {
                    amount += item.itemId == itemId ? item.quantity : 0U;
                }
            }
        }
        return amount;
    };
    const auto learned = [&](const bahamut::map::CharacterCore& core)
    {
        return std::count(core.acquiredCommands.begin(), core.acquiredCommands.end(), job.command);
    };
    const auto completedCount = [&](const bahamut::map::CharacterCore& core)
    {
        return std::count(core.completedQuests.begin(), core.completedQuests.end(), questId);
    };
    const auto talk = [&]()
    {
        const auto packet = BuildEventStartPacket(spec.sessionId, giver.actorId, giver.actorId, 0U, 0U, 1U, "talkDefault", { 0x0F });
        REQUIRE(packet.has_value());
        return ProcessClientSubPacket(app.Runtime(), *packet);
    };
    const auto reply = [&]()
    {
        const auto packet = BuildEventUpdatePacket(spec.sessionId, giver.actorId, 0U, 0U, 0U, 1U, { 0x0F });
        REQUIRE(packet.has_value());
        return ProcessClientSubPacket(app.Runtime(), *packet);
    };
    // Plays the three turn-in scenes; the close of the last one grants and settles.
    const auto turnIn = [&]()
    {
        REQUIRE(ContainsRunEventFunction(talk(), "processEventClear"));
        REQUIRE(ContainsRunEventFunction(reply(), job.secondScene));
        REQUIRE(ContainsRunEventFunction(reply(), "sqrwa"));
        return reply();
    };

    const auto initialExp    = character().classExperience.*job.experience;
    const auto checkPaidOnce = [&]()
    {
        CHECK_FALSE(player.HasQuest(questId));
        for (const auto& core : { character(), saved() })
        {
            CHECK(completedCount(core) == 1);
            CHECK(core.classExperience.*job.experience == initialExp + 2661U);
            CHECK(held(core, bahamut::map::kCharacterItemPackageKeyItems, soulId) == 1U);
            CHECK(held(core, bahamut::map::kCharacterItemPackageNormal, hymnId) == 1U);
            CHECK(learned(core) == 1);
        }
    };

    SECTION("one turn-in pays once and the soul opens the job")
    {
        const auto paid = turnIn();
        CHECK(paid.Succeeded());
        checkPaidOnce();

        // xivl-captures:war_quest_update3.pcapng: 25249 carries id, quantity and the item by value.
        std::vector<std::uint8_t> announced;
        bahamut::protocol::game::support::AppendLuaInt32(announced, static_cast<std::int32_t>(soulId));
        bahamut::protocol::game::support::AppendLuaInt32(announced, 1);
        bahamut::protocol::game::support::AppendLuaItem(announced, soulId, 1, 1);
        bahamut::protocol::game::support::AppendLuaEnd(announced);
        const auto announcements = std::count_if(
            paid.clientSends.begin(), paid.clientSends.end(), [&announced](const bahamut::protocol::SubPacket& packet)
            {
                using namespace bahamut::protocol::map;
                const auto& payload = packet.payload;
                return payload.size() >= kGameMessageWithoutActorLuaParamsOffset + announced.size() &&
                       ReadUInt32At(payload, kGameMessageWithoutActorTextOwnerOffset) == bahamut::map::kWorldMasterActorId &&
                       ReadUInt16At(payload, kGameMessageWithoutActorTextIdOffset) == 25249U &&
                       payload[kGameMessageWithoutActorLogOffset] == kMessageTypeSystem &&
                       std::equal(announced.begin(), announced.end(), payload.begin() + kGameMessageWithoutActorLuaParamsOffset);
            });
        CHECK(announcements == 1);

        CHECK_FALSE(ContainsRunEventFunction(talk(), "processEventClear"));
        (void)reply();
        checkPaidOnce();

        constexpr std::uint32_t changeJobCommandActorId = 0xA0F02EF1U;
        REQUIRE(player.StartEvent(spec.sessionId, "commandContent", 0, changeJobCommandActorId, { 0x00, 0, 0, 0, 1, 0x0F }).succeeded);
        CHECK(bahamut::ClassIdValue(character().currentJob) == job.jobId);
    }
    SECTION("a failed action save settles nothing, and a later talk pays once")
    {
        faults.FailOnce(bahamut::map::kSaveCharacterCommandSql);
        (void)turnIn();
        CHECK(player.HasQuest(questId));
        CHECK(player.GetCharVar(bahamut::map::BuildQuestProgVarName(questId)) == 20);
        CHECK(completedCount(saved()) == 0);
        CHECK(saved().classExperience.*job.experience == initialExp);
        CHECK(held(saved(), bahamut::map::kCharacterItemPackageNormal, hymnId) == 0U);
        CHECK(learned(saved()) == 0);
        CHECK(held(saved(), bahamut::map::kCharacterItemPackageKeyItems, soulId) == 1U);

        CHECK(turnIn().Succeeded());
        checkPaidOnce();
    }
}

} // namespace

TEST_CASE("Pride and Duty grants the soul and Vengeance once and then settles", "[map][lua][quest][job][database][quest-spawn-routing]")
{
    const JobTurnIn warrior{
        111201U,
        2000203U,
        27186U,
        bahamut::ClassId::Mrd,
        bahamut::ClassId::Gla,
        &bahamut::map::CharacterClassExperience::mrd,
        "processEventJob",
        17U,
    };
    RequireJobTurnInSettlesOnce(warrior, FindProductionActor({ "Gorge", 172U, "Curious_Gorge", 1060028U }));
}

TEST_CASE("Eye of the Dragon grants the soul and Jump once and then settles", "[map][lua][quest][job][database][quest-spawn-routing]")
{
    const JobTurnIn dragoon{
        111321U,
        2000204U,
        27266U,
        bahamut::ClassId::Lnc,
        bahamut::ClassId::Pug,
        &bahamut::map::CharacterClassExperience::lnc,
        "processEventKokuti",
        19U,
    };
    RequireJobTurnInSettlesOnce(dragoon, FindProductionActor({ "Alberic", 143U, "Alberic", 1002001U }));
}

TEST_CASE("Paladin's Pledge pays once and takes the crystal with the settlement", "[map][lua][quest][job][database][quest-spawn-routing]")
{
    using namespace bahamut::test::map_lua_runtime;
    constexpr std::uint32_t questId = 111281U;
    constexpr std::uint32_t soulId  = 2000201U;
    constexpr std::uint32_t crystal = 11000558U;
    constexpr std::uint32_t hymnId  = 3020410U;
    constexpr std::uint32_t command = 27146U;
    const auto              jenlyns = FindProductionActor({ "Jenlyns", 209U, "Jenlyns", 1060042U });

    bahamut::test::PlayerSpec spec;
    spec.zoneId         = jenlyns.zoneId;
    spec.position       = jenlyns.position;
    spec.mainSkill      = static_cast<std::uint8_t>(bahamut::ClassId::Gla);
    spec.mainSkillLevel = 30U;
    spec.gmLevel        = 3U;
    spec.quests         = { { questId, 2U } };
    auto seeded         = bahamut::test::MakeTestCharacter(spec);
    seeded.vars.push_back({ bahamut::map::BuildQuestProgVarName(questId), 20, 0U });
    REQUIRE(seeded.classLevels.SetLevelForClassId(bahamut::ClassId::Cnj, 15U));
    // The crystal is a quest item no GM command reaches.
    const bool heldCrystal = GENERATE(true, false);
    CAPTURE(heldCrystal);
    for (auto& package : seeded.itemPackages)
    {
        if (heldCrystal && package.packageId == bahamut::map::kCharacterItemPackageKeyItems)
        {
            package.items.push_back({ 0U, crystal, 1U, 1U, std::nullopt, std::nullopt });
        }
    }
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    app.RegisterCharacter(std::move(seeded));
    bahamut::test::TestPlayer player(app, spec.sessionId);
    REQUIRE(player.Login().succeeded);
    QuestSettlementFaultDatabase                faults;
    bahamut::db::testing::ScopedDatabaseInstall install(&faults);

    const auto character = [&]() -> const bahamut::map::CharacterCore&
    {
        auto* live = app.Runtime().Sessions().GetSession(spec.sessionId);
        REQUIRE(live != nullptr);
        REQUIRE(live->character.has_value());
        return *live->character;
    };
    const auto saved = [&]()
    {
        auto loaded = bahamut::map::LoadCharacterCore(spec.sessionId);
        REQUIRE(loaded.Succeeded());
        return *loaded.character;
    };
    const auto held = [](const bahamut::map::CharacterCore& core, std::uint16_t packageId, std::uint32_t itemId)
    {
        std::uint32_t amount = 0U;
        for (const auto& package : core.itemPackages)
        {
            if (package.packageId == packageId)
            {
                for (const auto& item : package.items)
                {
                    amount += item.itemId == itemId ? item.quantity : 0U;
                }
            }
        }
        return amount;
    };
    const auto learned = [&](const bahamut::map::CharacterCore& core)
    {
        return std::count(core.acquiredCommands.begin(), core.acquiredCommands.end(), command);
    };
    const auto completedCount = [&](const bahamut::map::CharacterCore& core)
    {
        return std::count(core.completedQuests.begin(), core.completedQuests.end(), questId);
    };
    const auto talk = [&]()
    {
        const auto packet = BuildEventStartPacket(spec.sessionId, jenlyns.actorId, jenlyns.actorId, 0U, 0U, 1U, "talkDefault", { 0x0F });
        REQUIRE(packet.has_value());
        return ProcessClientSubPacket(app.Runtime(), *packet);
    };
    const auto reply = [&]()
    {
        const auto packet = BuildEventUpdatePacket(spec.sessionId, jenlyns.actorId, 0U, 0U, 0U, 1U, { 0x0F });
        REQUIRE(packet.has_value());
        return ProcessClientSubPacket(app.Runtime(), *packet);
    };
    // Plays the three turn-in scenes; the close of the last one grants and settles.
    const auto turnIn = [&]()
    {
        REQUIRE(ContainsRunEventFunction(talk(), "processEvent020"));
        REQUIRE(ContainsRunEventFunction(reply(), "processEventKokuti"));
        REQUIRE(ContainsRunEventFunction(reply(), "sqrwa"));
        return reply();
    };

    const auto initialExp    = character().classExperience.gla;
    const auto checkPaidOnce = [&]()
    {
        CHECK_FALSE(player.HasQuest(questId));
        for (const auto& core : { character(), saved() })
        {
            CHECK(completedCount(core) == 1);
            CHECK(core.classExperience.gla == initialExp + 2661U);
            CHECK(held(core, bahamut::map::kCharacterItemPackageKeyItems, soulId) == 1U);
            CHECK(held(core, bahamut::map::kCharacterItemPackageKeyItems, crystal) == 0U);
            CHECK(held(core, bahamut::map::kCharacterItemPackageNormal, hymnId) == 1U);
            CHECK(learned(core) == 1);
        }
    };
    REQUIRE(held(saved(), bahamut::map::kCharacterItemPackageKeyItems, crystal) == (heldCrystal ? 1U : 0U));

    SECTION("one turn-in pays once and the soul opens the job")
    {
        CHECK(turnIn().Succeeded());
        checkPaidOnce();

        CHECK_FALSE(ContainsRunEventFunction(talk(), "processEvent020"));
        (void)reply();
        checkPaidOnce();

        constexpr std::uint32_t changeJobCommandActorId = 0xA0F02EF1U;
        REQUIRE(player.StartEvent(spec.sessionId, "commandContent", 0, changeJobCommandActorId, { 0x00, 0, 0, 0, 1, 0x0F }).succeeded);
        CHECK(bahamut::ClassIdValue(character().currentJob) == 16U);
    }
    SECTION("a fault at any settlement write keeps the crystal and pays nothing")
    {
        for (const std::string_view sql : { bahamut::map::kSaveCharacterClassExperienceSql, bahamut::map::kInsertServerItemSql, bahamut::map::kInsertCompletedQuestStrictSql, bahamut::map::kDeleteCharacterVarsByPrefixSql })
        {
            CAPTURE(sql);
            faults.FailOnce(sql);
            (void)turnIn();
            CHECK(player.HasQuest(questId));
            CHECK(player.GetCharVar(bahamut::map::BuildQuestProgVarName(questId)) == 20);
            CHECK(completedCount(saved()) == 0);
            CHECK(saved().classExperience.gla == initialExp);
            CHECK(held(saved(), bahamut::map::kCharacterItemPackageKeyItems, crystal) == 1U);
            CHECK(held(saved(), bahamut::map::kCharacterItemPackageNormal, hymnId) == 0U);
        }

        CHECK(turnIn().Succeeded());
        checkPaidOnce();
    }
}

TEST_CASE("A Song of Bards and Bowmen grants the soul and Ballad once and then settles", "[map][lua][quest][job][database][quest-spawn-routing]")
{
    using namespace bahamut::test::map_lua_runtime;
    constexpr std::uint32_t questId = 111301U;
    constexpr std::uint32_t soulId  = 2000205U;
    constexpr std::uint32_t hymnId  = 3020410U;
    constexpr std::uint32_t command = 27237U;
    const auto              giver   = FindProductionActor({ "Jehantel", 154U, "Jehantel", 1060039U });

    bahamut::test::PlayerSpec spec;
    spec.zoneId         = giver.zoneId;
    spec.position       = giver.position;
    spec.mainSkill      = static_cast<std::uint8_t>(bahamut::ClassId::Arc);
    spec.mainSkillLevel = 30U;
    spec.gmLevel        = 3U;
    spec.quests         = { { questId, 3U } };
    auto seeded         = bahamut::test::MakeTestCharacter(spec);
    seeded.vars.push_back({ bahamut::map::BuildQuestProgVarName(questId), 30, 0U });
    REQUIRE(seeded.classLevels.SetLevelForClassId(bahamut::ClassId::Cnj, 15U));
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    app.RegisterCharacter(std::move(seeded));
    bahamut::test::TestPlayer player(app, spec.sessionId);
    REQUIRE(player.Login().succeeded);
    QuestSettlementFaultDatabase                faults;
    bahamut::db::testing::ScopedDatabaseInstall install(&faults);

    const auto character = [&]() -> const bahamut::map::CharacterCore&
    {
        auto* live = app.Runtime().Sessions().GetSession(spec.sessionId);
        REQUIRE(live != nullptr);
        REQUIRE(live->character.has_value());
        return *live->character;
    };
    const auto saved = [&]()
    {
        auto loaded = bahamut::map::LoadCharacterCore(spec.sessionId);
        REQUIRE(loaded.Succeeded());
        return *loaded.character;
    };
    const auto held = [](const bahamut::map::CharacterCore& core, std::uint16_t packageId, std::uint32_t itemId)
    {
        std::uint32_t amount = 0U;
        for (const auto& package : core.itemPackages)
        {
            if (package.packageId == packageId)
            {
                for (const auto& item : package.items)
                {
                    amount += item.itemId == itemId ? item.quantity : 0U;
                }
            }
        }
        return amount;
    };
    const auto learned = [&](const bahamut::map::CharacterCore& core)
    {
        return std::count(core.acquiredCommands.begin(), core.acquiredCommands.end(), command);
    };
    const auto completedCount = [&](const bahamut::map::CharacterCore& core)
    {
        return std::count(core.completedQuests.begin(), core.completedQuests.end(), questId);
    };
    const auto talk = [&]()
    {
        const auto packet = BuildEventStartPacket(spec.sessionId, giver.actorId, giver.actorId, 0U, 0U, 1U, "talkDefault", { 0x0F });
        REQUIRE(packet.has_value());
        return ProcessClientSubPacket(app.Runtime(), *packet);
    };
    const auto reply = [&]()
    {
        const auto packet = BuildEventUpdatePacket(spec.sessionId, giver.actorId, 0U, 0U, 0U, 1U, { 0x0F });
        REQUIRE(packet.has_value());
        return ProcessClientSubPacket(app.Runtime(), *packet);
    };
    // Plays the three turn-in scenes; the close of the last one grants and settles.
    const auto turnIn = [&]()
    {
        REQUIRE(ContainsRunEventFunction(talk(), "processEvent015"));
        REQUIRE(ContainsRunEventFunction(reply(), "processEventJob"));
        REQUIRE(ContainsRunEventFunction(reply(), "sqrwa"));
        return reply();
    };

    const auto initialExp    = character().classExperience.arc;
    const auto checkPaidOnce = [&]()
    {
        CHECK_FALSE(player.HasQuest(questId));
        for (const auto& core : { character(), saved() })
        {
            CHECK(completedCount(core) == 1);
            CHECK(core.classExperience.arc == initialExp + 2661U);
            CHECK(held(core, bahamut::map::kCharacterItemPackageKeyItems, soulId) == 1U);
            CHECK(held(core, bahamut::map::kCharacterItemPackageNormal, hymnId) == 1U);
            CHECK(learned(core) == 1);
        }
    };

    SECTION("one turn-in pays once and the soul opens the job")
    {
        const auto paid = turnIn();
        CHECK(paid.Succeeded());
        checkPaidOnce();

        // The Warrior capture shows 25249 carries id, quantity and the item by value.
        std::vector<std::uint8_t> announced;
        bahamut::protocol::game::support::AppendLuaInt32(announced, static_cast<std::int32_t>(soulId));
        bahamut::protocol::game::support::AppendLuaInt32(announced, 1);
        bahamut::protocol::game::support::AppendLuaItem(announced, soulId, 1, 1);
        bahamut::protocol::game::support::AppendLuaEnd(announced);
        const auto announcements = std::count_if(
            paid.clientSends.begin(), paid.clientSends.end(), [&announced](const bahamut::protocol::SubPacket& packet)
            {
                using namespace bahamut::protocol::map;
                const auto& payload = packet.payload;
                return payload.size() >= kGameMessageWithoutActorLuaParamsOffset + announced.size() &&
                       ReadUInt32At(payload, kGameMessageWithoutActorTextOwnerOffset) == bahamut::map::kWorldMasterActorId &&
                       ReadUInt16At(payload, kGameMessageWithoutActorTextIdOffset) == 25249U &&
                       payload[kGameMessageWithoutActorLogOffset] == kMessageTypeSystem &&
                       std::equal(announced.begin(), announced.end(), payload.begin() + kGameMessageWithoutActorLuaParamsOffset);
            });
        CHECK(announcements == 1);

        CHECK_FALSE(ContainsRunEventFunction(talk(), "processEvent015"));
        (void)reply();
        checkPaidOnce();

        constexpr std::uint32_t changeJobCommandActorId = 0xA0F02EF1U;
        REQUIRE(player.StartEvent(spec.sessionId, "commandContent", 0, changeJobCommandActorId, { 0x00, 0, 0, 0, 1, 0x0F }).succeeded);
        CHECK(bahamut::ClassIdValue(character().currentJob) == 18U);
    }
    SECTION("a failed Ballad save settles nothing, and a later talk pays once")
    {
        faults.FailOnce(bahamut::map::kSaveCharacterCommandSql);
        (void)turnIn();
        CHECK(player.HasQuest(questId));
        CHECK(player.GetCharVar(bahamut::map::BuildQuestProgVarName(questId)) == 30);
        CHECK(completedCount(saved()) == 0);
        CHECK(saved().classExperience.arc == initialExp);
        CHECK(held(saved(), bahamut::map::kCharacterItemPackageNormal, hymnId) == 0U);
        CHECK(learned(saved()) == 0);
        CHECK(held(saved(), bahamut::map::kCharacterItemPackageKeyItems, soulId) == 0U);

        CHECK(turnIn().Succeeded());
        checkPaidOnce();
    }
}
