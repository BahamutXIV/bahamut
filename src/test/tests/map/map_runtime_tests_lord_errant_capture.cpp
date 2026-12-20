#include <catch2/catch_test_macros.hpp>

#include "harness/require.h"
#include "harness/temp_directory.h"
#include "map_lua_runtime_tests_common.h"

#include "fixtures/log_capture.h"
#include "harness/test_application.h"
#include "log/log.h"
#include "log/logging_settings.h"
#include "mob/mob_state.h"
#include "settings.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

// Drives Lord Errant (110017) at Prog 10 through the production engine: the
// Paglth'an approach push, the duty ask answered with 1, the pE10 capture
// scene, then the resume that must advance to Prog 15 and warp the player into
// SimpleContentMan30802. The second variant keeps a hostile swinging at the
// player for the whole scene park, so the resume runs after a dispatch that
// installed the globals without a handle resolver.

namespace
{

using bahamut::test::map_lua_runtime::BuildEventStartPacket;
using bahamut::test::map_lua_runtime::BuildEventUpdatePacket;
using bahamut::test::map_lua_runtime::ContainsRunEventFunction;
using bahamut::test::map_lua_runtime::LuaNumberTail;
using bahamut::test::map_lua_runtime::ProcessClientSubPacket;

constexpr std::uint32_t    kLordErrantQuestId     = 110017;
constexpr std::uint32_t    kSouthernThanalanZone  = 174;
constexpr std::uint8_t     kPushEventType         = 2;
constexpr std::string_view kApproachTriggerUnique = "Man308_Paglthan_Approach_Trigger";
constexpr std::string_view kCellAreaName          = "SimpleContentMan30802";

struct CaptureRun
{
    bool                       harnessReady   = false;
    bool                       startParked    = false;
    bool                       askParked      = false;
    bool                       askRanCutscene = false;
    bool                       finalSucceeded = false;
    bool                       finalParked    = true;
    bool                       warpLogged     = false;
    bool                       failureLogged  = false;
    bool                       hostileSwung   = true;
    std::size_t                zoneInPlans    = 0;
    std::size_t                contentAreas   = 0;
    std::int32_t               prog           = -1;
    std::optional<std::string> privateArea;
    std::vector<std::string>   traceLines;
};

std::int32_t ReadProg(const bahamut::map::MapSession& session)
{
    for (const bahamut::map::CharacterVar& var : session.character->vars)
    {
        if (var.name == "Quest[110017]Prog")
        {
            return var.value;
        }
    }
    return 0;
}

// The event trace, the transition and the content lines, so a failure report
// carries the server's own narration.
std::vector<std::string> SelectTraceLines(const std::string& text)
{
    static constexpr std::string_view kNeedles[] = {
        "trace-events",
        "content area",
        "lua:",
        "failed to apply",
        "stream processing failed",
    };

    std::vector<std::string> lines;
    std::istringstream       stream(text);
    std::string              line;
    while (std::getline(stream, line))
    {
        if (std::any_of(std::begin(kNeedles), std::end(kNeedles), [&line](std::string_view needle)
                        {
                            return line.find(needle) != std::string::npos;
                        }))
        {
            lines.push_back(line);
        }
    }
    return lines;
}

CaptureRun RunPaglthanCapture(bool engageMob, const std::filesystem::path& logDir)
{
    CaptureRun run;

    const bahamut::common::LogSettings priorLogSettings = bahamut::common::ActiveLogSettings();
    bahamut::common::LogSettings       logSettings;
    logSettings.debugEvents = true;
    bahamut::common::SetActiveLogSettings(logSettings);

    struct RestoreLogging
    {
        bahamut::common::LogSettings prior;

        ~RestoreLogging()
        {
            bahamut::common::ShutdownLog();
            bahamut::common::SetActiveLogSettings(prior);
        }
    } restoreLogging{ priorLogSettings };

    bahamut::common::InitializeLog(
        "lorderrantcapture",
        (logDir / (engageMob ? "lord_errant_capture_engaged.log" : "lord_errant_capture_plain.log")).string());
    bahamut::common::SetPattern(bahamut::common::ActiveLogSettings().pattern);
    std::optional<bahamut::test::LogCapture> capture;
    capture.emplace();

    const auto finish = [&run, &capture]()
    {
        bahamut::common::ShutdownLog();
        run.traceLines = SelectTraceLines(capture->Text());
        capture.reset();
        bahamut::common::SetActiveLogSettings(bahamut::common::LogSettings{});
        for (const std::string& line : run.traceLines)
        {
            if (line.find("content area: warp") != std::string::npos)
            {
                run.warpLogged = true;
            }
            if (line.find("failed to apply") != std::string::npos ||
                line.find("stream processing failed") != std::string::npos ||
                line.find("rejected by its runtime action maker") != std::string::npos)
            {
                run.failureLogged = true;
            }
        }
    };

    const std::vector<bahamut::map::ScriptActorSpawnDefinition> actors =
        bahamut::test::ProductionActorSpawnDefinitions(kSouthernThanalanZone);
    const auto trigger = std::find_if(
        actors.begin(),
        actors.end(),
        [](const bahamut::map::ScriptActorSpawnDefinition& actor)
        {
            return actor.uniqueId == kApproachTriggerUnique && actor.privateAreaName.empty();
        });
    if (trigger == actors.end())
    {
        finish();
        return run;
    }

    bahamut::test::PlayerSpec player;
    player.sessionId   = 0x100;
    player.zoneId      = kSouthernThanalanZone;
    player.name        = engageMob ? "LordErrantEngaged" : "LordErrantPlain";
    player.initialTown = 2;
    // Prog 10 renders journal phase 5 (journalByProg in 09_Lord_Errant.lua).
    player.quests.push_back({ kLordErrantQuestId, 5, 0, {} });

    bahamut::settings::Init(std::filesystem::current_path());
    bahamut::test::TestApplication application{ bahamut::test::ProductionMapStaticData() };
    bahamut::map::CharacterCore    character = bahamut::test::MakeTestCharacter(player);
    character.position                       = trigger->position;
    character.vars.push_back({ "Quest[110017]Prog", 10, 0U });
    application.RegisterCharacter(std::move(character));

    bahamut::map::MapRuntime& runtime = application.Runtime();
    if (!runtime.ProcessSessionBegin({ player.sessionId, true }).Succeeded())
    {
        finish();
        return run;
    }

    const std::array<std::uint8_t, 8> language{ 0, 0, 0, 0, 1, 0, 0, 0 };
    const auto                        login = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Login),
        player.sessionId,
        language);
    if (!login.has_value() || !ProcessClientSubPacket(runtime, *login).Succeeded())
    {
        finish();
        return run;
    }

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(player.sessionId);
    if (session == nullptr || !session->character.has_value())
    {
        finish();
        return run;
    }
    const std::uint32_t characterId = session->character->id;

    const auto eventStart = BuildEventStartPacket(
        player.sessionId,
        trigger->actorId,
        trigger->actorId,
        0x410,
        0x510,
        kPushEventType,
        "pushDefault",
        { 0x0F });
    const auto askReply = BuildEventUpdatePacket(
        player.sessionId, trigger->actorId, 0x411, 0x511, 0x611, kPushEventType, LuaNumberTail({ 1 }));
    // The client ends a scene with a nil result (two param bytes live).
    const auto sceneReply = BuildEventUpdatePacket(
        player.sessionId, trigger->actorId, 0x412, 0x512, 0x612, kPushEventType, { 0x05, 0x0F });
    if (!eventStart.has_value() || !askReply.has_value() || !sceneReply.has_value())
    {
        finish();
        return run;
    }
    run.harnessReady = true;

    const bahamut::map::MapRuntimeResult startResult = ProcessClientSubPacket(runtime, *eventStart);
    run.startParked                                  = startResult.Succeeded() && startResult.luaRuntimeStatus.Succeeded() &&
                                                       session->eventCoroutineWait.has_value();
    if (!run.startParked)
    {
        finish();
        return run;
    }

    const bahamut::map::MapRuntimeResult askResult = ProcessClientSubPacket(runtime, *askReply);
    run.askParked                                  = askResult.Succeeded() && askResult.luaRuntimeStatus.Succeeded() &&
                                                     session->eventCoroutineWait.has_value();
    run.askRanCutscene                             = ContainsRunEventFunction(askResult, "pE10");
    if (!run.askParked)
    {
        finish();
        return run;
    }

    if (engageMob)
    {
        // Swings every few seconds across a 78 s scene park.
        const std::uint32_t    mobId = bahamut::map::MakeNpcActorId(kSouthernThanalanZone, 3252);
        bahamut::test::MobSpec mob;
        mob.actorId      = mobId;
        mob.classId      = 2201407;
        mob.zoneId       = kSouthernThanalanZone;
        mob.homePosition = session->character->position;
        mob.hp           = 1000;
        mob.hpMax        = 1000;
        application.RegisterMob(mob);
        // Mobs drop a KO'd target, so the player outlasts the scene's swings.
        session->character->parameters.hp = session->character->parameters.hpMax = 9999U;

        bahamut::map::MobState& state = runtime.Mobs().GetOrCreate(mobId);
        state.position                = session->character->position;
        state.enmity.AddEnmity(characterId, 30.0);
        static_cast<void>(runtime.TickMobAt(mobId, 1000));
        static_cast<void>(runtime.TickMobAt(mobId, 2000));
        std::size_t swings = 0;
        for (std::uint64_t now = 5100; now <= 80100; now += 3100)
        {
            state.enmity.AddEnmity(characterId, 30.0);
            if (!runtime.TickMobAt(mobId, now).clientSends.empty())
            {
                ++swings;
            }
        }
        run.hostileSwung = swings > 0 && state.currentAIState == bahamut::map::MobAIState::Engaged;
    }

    const bahamut::map::MapRuntimeResult finalResult = ProcessClientSubPacket(runtime, *sceneReply);
    run.finalSucceeded                               = finalResult.Succeeded() && finalResult.luaRuntimeStatus.Succeeded();
    run.zoneInPlans                                  = finalResult.zoneInPlans.size();

    session = runtime.Sessions().GetSession(player.sessionId);
    if (session != nullptr && session->character.has_value())
    {
        run.finalParked  = session->eventCoroutineWait.has_value();
        run.contentAreas = session->contentAreas.size();
        run.prog         = ReadProg(*session);
        run.privateArea  = session->character->currentPrivateArea;
    }

    finish();
    return run;
}

void CheckRun(std::string_view label, const CaptureRun& run)
{
    std::ostringstream trace;
    for (const std::string& line : run.traceLines)
    {
        trace << "lord-errant-capture[" << label << "] " << line << '\n';
    }
    INFO(trace.str());
    const std::string prefix = "Lord Errant capture (" + std::string(label) + "): ";
    BAHAMUT_REQUIRE(run.harnessReady, prefix + "production spawn row and packets should build");
    BAHAMUT_REQUIRE(run.startParked, prefix + "pushDefault should park on the duty ask");
    BAHAMUT_REQUIRE((run.askParked && run.askRanCutscene), prefix + "answer 1 should run pE10 and park");
    BAHAMUT_REQUIRE(run.hostileSwung, prefix + "the hostile should swing at the parked player");
    BAHAMUT_REQUIRE(run.finalSucceeded, prefix + "scene resume should process without error");
    BAHAMUT_REQUIRE(!run.finalParked, prefix + "scene resume should leave no parked coroutine");
    BAHAMUT_REQUIRE(run.prog == 15, prefix + "scene resume should advance Prog 10->15");
    BAHAMUT_REQUIRE(run.contentAreas == 1, prefix + "scene resume should create one content area");
    BAHAMUT_REQUIRE(!run.failureLogged, prefix + "no Lua action should fail or be rejected");
    BAHAMUT_REQUIRE((run.zoneInPlans >= 1 && run.privateArea.has_value() && *run.privateArea == kCellAreaName), prefix + "scene resume should plan the content zone-in into the cell");
    BAHAMUT_REQUIRE(run.warpLogged, prefix + "changeZoneContent should log the content area warp");
}

} // namespace

TEST_CASE("Lord Errant capture launches cell content", "[map][map-runtime-lord-errant-capture]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("map_runtime_tests_lord_errant_capture", "TestLordErrantCaptureLaunchesCellContent");
    CheckRun("plain", RunPaglthanCapture(false, tempDirectory.Path()));
}

TEST_CASE("Lord Errant capture launches cell content under attack", "[map][map-runtime-lord-errant-capture]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("map_runtime_tests_lord_errant_capture", "TestLordErrantCaptureLaunchesCellContentUnderAttack");
    CheckRun("engaged", RunPaglthanCapture(true, tempDirectory.Path()));
}
