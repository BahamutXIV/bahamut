#include "harness/require.h"
#include "harness/starter_actions.h"
#include "harness/temp_directory.h"
#include "harness/test_application.h"
#include "map_lua_runtime_tests_common.h"
#include "map_static_data.h"

#include "actor/system_actor_spawn.h"
#include "common/db/keyed_fake_database.h"
#include "lua/lua_binding_arguments.h"
#include "lua/lua_item_package_bindings.h"
#include "lua/lua_player_bindings.h"
#include "lua/lua_status_bindings.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <chrono>
#include <cmath>
#include <ctime>
#include <limits>
#include <sol/sol.hpp>

using namespace bahamut::test::map_lua_runtime;

// Helpers below are used by this domain only, so they carry internal
// linkage; anything a second domain needs lives in
// map_lua_runtime_tests_common.h instead of being copied here.

static std::filesystem::path HandleFreshnessScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_handle_freshness";
}

static std::filesystem::path HandleReplacementScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_handle_replacement";
}

TEST_CASE("Map Lua resolver keeps a kick event across a director rezone", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession session = MakeSession();

    // The create-time rezone renames the director and forwards the recorded
    // id through the session alias map; handles captured before a coroutine
    // yield still carry the recorded id.
    bahamut::map::MapDirectorState director;
    director.directorId = 0;
    director.actorId    = 0x64000002;
    director.zoneId     = 128;
    director.scriptPath = "Quest/QuestDirectorMan0l101";
    director.isOwned    = true;
    director.isStarted  = true;
    session.directors.push_back(director);
    // Same-zone creates never rezone, so no alias exists; the handle's only
    // defect is its stale generated-domain identity.

    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaDispatchContext               context{
        session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt
    };
    // kickEvent reaches the resolver as a descriptor method in production, so
    // the test must install the descriptor or it exercises the wrong path.
    context.playerDescriptorBuilder = []()
    {
        bahamut::lua::LuaCallbackArgument descriptor;
        descriptor.tableFunctions.push_back(
            bahamut::lua::LuaCallbackTableFunction::RecordCall("kickEvent"));
        return descriptor;
    };
    bahamut::map::MapLuaHandleResolver resolver(std::move(context));
    const bahamut::lua::LuaEntityKey   player{ session.character->id };

    // The live handle carries the identity stamped while the director was
    // still resolver-generated; after the create applies, the same id hashes
    // off registrationGeneration, so the captured identity can never match.
    const std::array<bahamut::lua::LuaHandleValue, 3> arguments = {
        bahamut::lua::LuaHandleValue::Reference(
            bahamut::lua::LuaHandleKey::Entity({ 0x64000002 }),
            {},
            0x1234567890ABCDEFULL),
        bahamut::lua::LuaHandleValue("noticeEvent"),
        bahamut::lua::LuaHandleValue(true),
    };
    static_cast<void>(resolver.CallEntityMethod(player, "kickEvent", arguments));

    const std::vector<bahamut::lua::LuaCallbackTableRecordedCall> calls =
        resolver.RecordedCalls();
    const auto kick = std::find_if(
        calls.begin(), calls.end(), [](const bahamut::lua::LuaCallbackTableRecordedCall& call)
        {
            return call.name == "kickEvent";
        });
    BAHAMUT_REQUIRE(kick != calls.end(), "kickEvent through a stale director handle must not be dropped");
    BAHAMUT_REQUIRE((kick != calls.end() && !kick->arguments.empty() && kick->arguments[0].type == bahamut::lua::LuaCallbackArgumentType::Number && kick->arguments[0].numberValue == static_cast<double>(0x64000002)), "kickEvent must carry the director id as a plain number");
}

TEST_CASE("Map Lua resolver serves a fresh player accessor after mutation", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession session    = MakeSession();
    session.character->parameters.mp    = 40;
    session.character->parameters.mpMax = 100;
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaDispatchContext               context{
        session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt
    };
    bahamut::map::MapLuaHandleResolver resolver(std::move(context));
    const bahamut::lua::LuaEntityKey   player{ session.character->id };
    const auto                         before         = resolver.CallEntityMethod(player, "getPlaytime", {});
    const auto                         beforeHp       = resolver.CallEntityMethod(player, "getHP", {});
    const auto                         beforePosition = resolver.CallEntityMethod(player, "getPos", {});
    const auto                         beforeZone     = resolver.CallEntityMethod(player, "getZoneId", {});
    session.character->playTime                       = 1234;
    session.character->parameters.hp                  = 321;
    session.character->destinationZoneId              = 23002;
    session.character->position.x                     = 1.250F;
    session.character->position.y                     = 2.500F;
    session.character->position.z                     = 3.750F;
    const auto                          after         = resolver.CallEntityMethod(player, "getPlaytime", {});
    const auto                          afterHp       = resolver.CallEntityMethod(player, "getHP", {});
    const auto                          afterPosition = resolver.CallEntityMethod(player, "getPos", {});
    const auto                          afterZone     = resolver.CallEntityMethod(player, "getZoneId", {});
    const auto                          playerHandle  = resolver.ResolveEntity(player);
    const bahamut::lua::LuaHandleTable* playerTable =
        playerHandle.has_value() ? playerHandle->AsTable() : nullptr;
    const std::array<std::string_view, 14> canonicalMethods = {
        "hasTrait", "getMod", "addMod", "subtractMod", "getLevel", "getClass", "getMP", "setMP", "addMP", "addHP", "addTP", "getHPP", "delHP", "hasItemEquippedInSlot"
    };
    const std::array<std::string_view, 15> oldAliases = {
        "HasTrait", "GetMod", "AddMod", "SubtractMod", "Add", "GetLevel", "GetClass", "GetMP", "SetMP", "AddMP", "AddHP", "AddTP", "GetHPP", "DelHP", "HasItemEquippedInSlot"
    };
    const auto hasMethod = [playerTable](std::string_view name)
    {
        if (playerTable == nullptr)
        {
            return false;
        }
        const auto found = playerTable->fields.find(std::string(name));
        return found != playerTable->fields.end() &&
               std::get_if<bahamut::lua::LuaHandleMethod>(&found->second.value) != nullptr;
    };
    const bool hasCanonicalMethods = std::all_of(
        canonicalMethods.begin(), canonicalMethods.end(), hasMethod);
    const bool hasNoOldAliases = std::none_of(
        oldAliases.begin(), oldAliases.end(), [playerTable](std::string_view name)
        {
            return playerTable != nullptr && playerTable->fields.count(std::string(name)) != 0;
        });
    const auto mpBefore = resolver.CallEntityMethod(player, "getMP", {});
    static_cast<void>(resolver.CallEntityMethod(
        player,
        "setMP",
        std::array<bahamut::lua::LuaHandleValue, 1>{ bahamut::lua::LuaHandleValue(25.0) }));
    static_cast<void>(resolver.CallEntityMethod(
        player,
        "addMP",
        std::array<bahamut::lua::LuaHandleValue, 1>{ bahamut::lua::LuaHandleValue(5.0) }));
    const auto  mpPending      = resolver.CallEntityMethod(player, "getMP", {});
    const auto  pendingPlayer  = resolver.ResolveEntity(player);
    const auto* pendingTable   = pendingPlayer.has_value() ? pendingPlayer->AsTable() : nullptr;
    const auto  mpCalls        = resolver.RecordedCalls();
    const auto  hasSetMpIntent = [&mpCalls](double amount)
    {
        return std::any_of(
            mpCalls.begin(), mpCalls.end(), [amount](const auto& call)
            {
                return call.name == "setMP" && call.arguments.size() == 1 &&
                       call.arguments[0].type ==
                           bahamut::lua::LuaCallbackArgumentType::Number &&
                       call.arguments[0].numberValue == amount;
            });
    };
    const auto positionNumber = [](const std::optional<bahamut::lua::LuaHandleValue>& value,
                                   std::int64_t                                       index) -> std::optional<double>
    {
        const bahamut::lua::LuaHandleTable* table = value.has_value() ? value->AsTable() : nullptr;
        if (table == nullptr)
        {
            return std::nullopt;
        }
        const auto found = table->indexedFields.find(index);
        if (found == table->indexedFields.end())
        {
            return std::nullopt;
        }
        const double* number = std::get_if<double>(&found->second.value);
        return number == nullptr ? std::nullopt : std::optional<double>(*number);
    };
    const std::optional<double> beforeX = positionNumber(beforePosition, 0);
    const std::optional<double> afterX  = positionNumber(afterPosition, 0);
    const std::optional<double> afterY  = positionNumber(afterPosition, 1);
    const std::optional<double> afterZ  = positionNumber(afterPosition, 2);
    BAHAMUT_REQUIRE((before.has_value() && beforeHp.has_value() && beforePosition.has_value() && beforeZone.has_value() && after.has_value() && afterHp.has_value() && afterPosition.has_value() && afterZone.has_value() && beforeX.has_value() && afterX.has_value() && afterY.has_value() && afterZ.has_value()), "player accessors should expose typed values before and after operation");
    BAHAMUT_REQUIRE((hasCanonicalMethods && hasNoOldAliases), "player handle should expose the lowerCamelCase action methods only");
    BAHAMUT_REQUIRE((mpBefore.has_value() && std::get<double>(mpBefore->value) == 40.0 && hasSetMpIntent(25.0) && hasSetMpIntent(30.0) && mpPending.has_value() && std::get<double>(mpPending->value) == 30.0 && pendingTable != nullptr && std::get<double>(pendingTable->fields.at("mp").value) == 30.0 && session.character->parameters.mp == 40U), "MP intents and reads should follow preparation order without mutating live MP");
    BAHAMUT_REQUIRE((std::get<double>(after->value) == 1234.0 && std::get<double>(afterHp->value) == 321.0 && std::get<double>(afterZone->value) == 23002.0), "player scalar accessors must re-resolve after same-dispatch operation");
    BAHAMUT_REQUIRE((*beforeX != *afterX && *afterX == 1.25 && *afterY == 2.5 && *afterZ == 3.75), "player position accessor must re-resolve after same-dispatch operation");
}

TEST_CASE("Map Lua resolver server time reads the host clock", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession                          session = MakeSession();
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaDispatchContext               context{
        session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt
    };
    bahamut::map::MapLuaHandleResolver resolver(std::move(context));
    const double                       before  = static_cast<double>(std::time(nullptr));
    const auto                         value   = resolver.CallEntityMethod({ session.character->id }, "getServerTime", {});
    const double                       after   = static_cast<double>(std::time(nullptr));
    const double*                      seconds = value.has_value() ? std::get_if<double>(&value->value) : nullptr;
    BAHAMUT_REQUIRE(seconds != nullptr, "getServerTime should answer a number");
    BAHAMUT_REQUIRE((seconds != nullptr && *seconds >= before && *seconds <= after), "getServerTime should read the host's UTC second");
}

TEST_CASE("Map Lua resolver reads guildleve allowances without saving", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession                          session = MakeSession();
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaDispatchContext               context{
        session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt
    };
    bahamut::map::MapLuaHandleResolver          resolver(std::move(context));
    bahamut::db::testing::KeyedFakeDatabase     database;
    bahamut::db::testing::ScopedDatabaseInstall install(&database);
    database.onSelect("SELECT allowance, last_boundary_utc FROM chara_guildleve_allowance WHERE character_id = ?", { "allowance", "last_boundary_utc" });
    const auto    value     = resolver.CallEntityMethod({ session.character->id }, "getGuildleveAllowance", {});
    const double* allowance = value.has_value() ? std::get_if<double>(&value->value) : nullptr;
    BAHAMUT_REQUIRE((allowance != nullptr && *allowance == 8.0), "an unsaved character has the initial allowance");
    BAHAMUT_REQUIRE(database.calls.size() == 1, "the read saves nothing");
}

TEST_CASE("Map Lua resolver quest transition applies its overlay and reports already applied on repeat", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession             session = MakeSession();
    bahamut::map::CharacterScenarioQuest quest;
    quest.slot    = 2;
    quest.questId = 110005;
    session.character->scenarioQuests.push_back(quest);

    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaDispatchContext               context{
        session,
        session.zoneId,
        1,
        0,
        std::span<const bahamut::map::MapLuaStaticActorEntry>(actors),
        std::span<const bahamut::map::MapLuaStaticActorEntry>(actors),
        {},
        {},
        std::nullopt
    };
    bahamut::map::MapLuaHandleResolver resolver(std::move(context));
    const bahamut::lua::LuaQuestKey    key{ session.character->id, quest.questId };
    const bahamut::lua::LuaHandleValue specification = bahamut::lua::LuaHandleValue::Table(
        { { "milestone", bahamut::lua::LuaHandleValue("test:milestone") },
          { "cause", bahamut::lua::LuaHandleValue("immediate") },
          { "prog", bahamut::lua::LuaHandleValue::Table({ { "from", bahamut::lua::LuaHandleValue(0.0) }, { "to", bahamut::lua::LuaHandleValue(1.0) } }) },
          { "journal", bahamut::lua::LuaHandleValue::Table({ { "counters", bahamut::lua::LuaHandleValue::Table({}, { { 0, bahamut::lua::LuaHandleValue(3.0) }, { 2, bahamut::lua::LuaHandleValue(9.0) } }) } }) } });
    const std::array<bahamut::lua::LuaHandleValue, 1> arguments    = { specification };
    const auto                                        applied      = resolver.CallQuestMethod(key, "transition", arguments);
    const auto                                        resultString = [](const std::optional<bahamut::lua::LuaHandleValue>& value)
        -> std::optional<std::string>
    {
        if (!value.has_value())
        {
            return std::nullopt;
        }
        const std::string* result = std::get_if<std::string>(&value->value);
        return result == nullptr ? std::nullopt : std::optional<std::string>(*result);
    };
    // Counters resolve through the same named CharVar as Prog, so the
    // journal.counters overlay is verified with a real getCounter read.
    const auto counter0 = resolver.CallQuestMethod(
        key, "getCounter", std::array<bahamut::lua::LuaHandleValue, 1>{ bahamut::lua::LuaHandleValue(0.0) });
    const auto counter2 = resolver.CallQuestMethod(
        key, "getCounter", std::array<bahamut::lua::LuaHandleValue, 1>{ bahamut::lua::LuaHandleValue(2.0) });
    const auto prog = resolver.CallEntityMethod(
        bahamut::lua::LuaEntityKey{ session.character->id },
        "getCharVar",
        std::array<bahamut::lua::LuaHandleValue, 1>{ bahamut::lua::LuaHandleValue("Quest[110005]Prog") });
    const auto repeated = resolver.CallQuestMethod(key, "transition", arguments);

    bahamut::map::MapSession             persistedSession = MakeSession();
    bahamut::map::CharacterScenarioQuest persistedQuest;
    persistedQuest.slot    = 2;
    persistedQuest.questId = 110005;
    persistedSession.character->scenarioQuests.push_back(persistedQuest);
    persistedSession.character->vars.push_back(
        { "Quest[110005]Milestone:test:milestone", 1, 0 });
    bahamut::map::MapLuaDispatchContext persistedContext{
        persistedSession,
        persistedSession.zoneId,
        1,
        0,
        std::span<const bahamut::map::MapLuaStaticActorEntry>(actors),
        std::span<const bahamut::map::MapLuaStaticActorEntry>(actors),
        {},
        {},
        std::nullopt
    };
    bahamut::map::MapLuaHandleResolver persistedResolver(std::move(persistedContext));
    const auto                         persistedResult = persistedResolver.CallQuestMethod(key, "transition", arguments);

    const std::size_t                  recordedBeforeMalformed = resolver.RecordedCalls().size();
    const bahamut::lua::LuaHandleValue malformedJournal        = bahamut::lua::LuaHandleValue::Table(
        { { "milestone", bahamut::lua::LuaHandleValue("test:malformed") },
          { "cause", bahamut::lua::LuaHandleValue("immediate") },
          { "prog", bahamut::lua::LuaHandleValue::Table({ { "from", bahamut::lua::LuaHandleValue(1.0) }, { "to", bahamut::lua::LuaHandleValue(2.0) } }) },
          { "journal", bahamut::lua::LuaHandleValue(7.0) } });
    const auto malformedResult = resolver.CallQuestMethod(
        key,
        "transition",
        std::array<bahamut::lua::LuaHandleValue, 1>{ malformedJournal });

    // Named-flag writes replace the whole-word journal flags field; a
    // transition spec that still carries one must fail validation instead of
    // reaching the row.
    const std::size_t                  recordedBeforeFlagsField = resolver.RecordedCalls().size();
    const bahamut::lua::LuaHandleValue flagsFieldJournal        = bahamut::lua::LuaHandleValue::Table(
        { { "milestone", bahamut::lua::LuaHandleValue("test:flags-field") },
          { "cause", bahamut::lua::LuaHandleValue("immediate") },
          { "prog", bahamut::lua::LuaHandleValue::Table({ { "from", bahamut::lua::LuaHandleValue(1.0) }, { "to", bahamut::lua::LuaHandleValue(2.0) } }) },
          { "journal", bahamut::lua::LuaHandleValue::Table({ { "flags", bahamut::lua::LuaHandleValue(5.0) } }) } });
    const auto flagsFieldResult = resolver.CallQuestMethod(
        key,
        "transition",
        std::array<bahamut::lua::LuaHandleValue, 1>{ flagsFieldJournal });

    const std::optional<std::string> appliedResult         = resultString(applied);
    const std::optional<std::string> repeatedResult        = resultString(repeated);
    const std::optional<std::string> persistedResultString = resultString(persistedResult);
    BAHAMUT_REQUIRE((appliedResult.has_value() && *appliedResult == "applied"), "quest transition should return the typed applied result");
    BAHAMUT_REQUIRE((counter0.has_value() && std::get<double>(counter0->value) == 3.0), "quest transition should land journal.counters[0] on the CharVar");
    BAHAMUT_REQUIRE((counter2.has_value() && std::get<double>(counter2->value) == 9.0), "quest transition should land journal.counters[2] on the CharVar");
    BAHAMUT_REQUIRE((prog.has_value() && std::get<double>(prog->value) == 1.0), "quest transition should overlay Prog for same-hook reads");
    BAHAMUT_REQUIRE((repeatedResult.has_value() && *repeatedResult == "alreadyApplied"), "quest transition should return alreadyApplied from its pending marker");
    BAHAMUT_REQUIRE((persistedResultString.has_value() && *persistedResultString == "alreadyApplied"), "quest transition should return alreadyApplied from its saved marker");
    BAHAMUT_REQUIRE(!malformedResult.has_value(), "quest transition should reject a non-table journal");
    BAHAMUT_REQUIRE(resolver.RecordedCalls().size() == recordedBeforeMalformed, "malformed journal should record no transition intent");
    BAHAMUT_REQUIRE(!flagsFieldResult.has_value(), "quest transition should reject a journal.flags field");
    BAHAMUT_REQUIRE(resolver.RecordedCalls().size() == recordedBeforeFlagsField, "a rejected journal.flags field should record no transition intent");
}

TEST_CASE("Map Lua resolver exposes the Lua instance handle and signal", "[map][map-lua-runtime-resolver]")
{
    bahamut::tests::harness::ProcessTempDirectory scriptsDirectory("map_lua_runtime_tests", "TestMapLuaResolverExposesLuaInstanceHandleAndSignal");
    const auto&                                   scriptsRoot = scriptsDirectory.Path();
    std::error_code                               errorCode;
    std::filesystem::create_directories(scriptsRoot / "globals", errorCode);
    BAHAMUT_REQUIRE(!errorCode, "LuaInstance resolver fixture should create its script directory");

    {
        std::ofstream playerScript(scriptsRoot / "globals" / "player.lua");
        playerScript << R"LUA(
function onLogin(player)
    local instance = getLuaInstance()
    _G.RESOLVER_LUA_INSTANCE_ID = instance:getID()
    instance:onSignal("resolverLuaInstance")
end
)LUA";
        BAHAMUT_REQUIRE(playerScript.good(), "LuaInstance resolver fixture should write its script");
    }

    bahamut::lua::LuaHost           host(scriptsRoot);
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession                session = MakeSession();
    const bahamut::map::MapLuaRuntimeStatus status  = runtime.CallPlayerHook(
        bahamut::map::MapLuaHookKind::OnLogin,
        session,
        23001,
        "sea0Field01");
    const std::optional<double> instanceId = host.GetGlobalNumber("RESOLVER_LUA_INSTANCE_ID");
    const bool                  hasSignal  = std::any_of(
        status.runtimeActions.begin(),
        status.runtimeActions.end(),
        [](const bahamut::map::MapLuaRuntimeAction& action)
        {
            return action.kind == bahamut::map::MapLuaRuntimeActionKind::SendSignal &&
                   action.signalName == "resolverLuaInstance";
        });
    BAHAMUT_REQUIRE((status.Succeeded() && status.executed), "resolver LuaInstance fixture should complete");
    BAHAMUT_REQUIRE((instanceId.has_value() && *instanceId == 0x5ff80003), "resolver getLuaInstance should return the typed LuaInstance handle");
    BAHAMUT_REQUIRE(hasSignal, "resolver LuaInstance onSignal should preserve the recorded signal action");
    BAHAMUT_REQUIRE(!errorCode, "LuaInstance resolver fixture should clean up its script directory");
}

TEST_CASE("Map Lua resolver exposes the content roster player surface", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession          session = MakeSession();
    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId = 77;
    bahamut::map::MapContentActorState contentActor;
    contentActor.actorId      = 0xA0F00031;
    contentActor.actorClassId = 1000458;
    contentActor.isBattleNpc  = true;
    contentActor.uniqueId     = "TestContentActor";
    contentArea.spawnedActors.push_back(contentActor);
    session.contentAreas.push_back(contentArea);
    session.character->actorState =
        bahamut::protocol::map::kSetActorStateActive;
    session.isAutoAttackEnabled = true;
    session.attackTarget        = bahamut::map::MakeNpcActorId(23001, 1);
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaDispatchContext               context{
        session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt
    };
    bahamut::map::MapLuaHandleResolver  resolver(std::move(context));
    const bahamut::lua::LuaEntityKey    player{ session.character->id };
    const auto                          resolved = resolver.ResolveEntity(player);
    const bahamut::lua::LuaHandleTable* root =
        resolved.has_value() ? resolved->AsTable() : nullptr;
    const auto contentActorHandle = resolver.ResolveEntity(
        bahamut::lua::LuaEntityKey{ contentActor.actorId });
    const bahamut::lua::LuaHandleTable* contentActorTable =
        contentActorHandle.has_value() ? contentActorHandle->AsTable() : nullptr;
    const bahamut::lua::LuaHandleTable* enmityContainer =
        contentActorTable != nullptr && contentActorTable->fields.count("enmityContainer") != 0
            ? contentActorTable->fields.at("enmityContainer").AsTable()
            : nullptr;
    const auto hasEnmityMethod = [enmityContainer](std::string_view name)
    {
        return enmityContainer != nullptr && enmityContainer->fields.count(std::string(name)) != 0 &&
               std::get_if<bahamut::lua::LuaHandleMethod>(
                   &enmityContainer->fields.at(std::string(name)).value) != nullptr;
    };
    const bahamut::lua::LuaHandleValue* rosterValue =
        root != nullptr && root->fields.count("contentRoster") != 0
            ? &root->fields.at("contentRoster")
            : nullptr;
    const bahamut::lua::LuaHandleTable* roster =
        rosterValue != nullptr ? rosterValue->AsTable() : nullptr;
    const auto hasRosterMethod = [roster](std::string_view name)
    {
        return roster != nullptr && roster->fields.count(std::string(name)) != 0 &&
               std::get_if<bahamut::lua::LuaHandleMethod>(
                   &roster->fields.at(std::string(name)).value) != nullptr;
    };
    const auto hasRosterField = [roster](std::string_view name)
    {
        return roster != nullptr && roster->fields.count(std::string(name)) != 0;
    };

    const std::array<bahamut::lua::LuaHandleValue, 1> hpArgs = {
        bahamut::lua::LuaHandleValue(99.0)
    };
    const std::array<bahamut::lua::LuaHandleValue, 2> modArgs = {
        bahamut::lua::LuaHandleValue(61.0), bahamut::lua::LuaHandleValue(8.0)
    };
    const std::array<bahamut::lua::LuaHandleValue, 5> moveArgs = {
        bahamut::lua::LuaHandleValue(1.0), bahamut::lua::LuaHandleValue(2.0), bahamut::lua::LuaHandleValue(3.0), bahamut::lua::LuaHandleValue(0.0), bahamut::lua::LuaHandleValue(2.0)
    };
    const std::array<bahamut::lua::LuaHandleValue, 1> targetArgs = {
        bahamut::lua::LuaHandleValue(static_cast<double>(session.attackTarget))
    };
    const std::array<bahamut::lua::LuaHandleValue, 3> expArgs = {
        bahamut::lua::LuaHandleValue(1000.0), bahamut::lua::LuaHandleValue(5.0), bahamut::lua::LuaHandleValue(0.0)
    };
    const auto rosterMethod = [](std::string_view name)
    {
        return std::string("contentRoster") + '\x1f' + std::string(name);
    };
    static_cast<void>(resolver.CallEntityMethod(player, rosterMethod("setHP"), hpArgs));
    static_cast<void>(resolver.CallEntityMethod(player, rosterMethod("setMod"), modArgs));
    static_cast<void>(resolver.CallEntityMethod(player, rosterMethod("moveTo"), moveArgs));
    static_cast<void>(resolver.CallEntityMethod(player, rosterMethod("engage"), targetArgs));
    static_cast<void>(resolver.CallEntityMethod(player, rosterMethod("addExp"), expArgs));
    static_cast<void>(resolver.CallEntityMethod(
        player,
        rosterMethod(std::string("enmityContainer") + '\x1f' + "addBaseEnmity"),
        targetArgs));
    const std::string updateEnmityMethod =
        std::string("enmityContainer") + '\x1f' + "updateEnmity";
    const std::string hasEnmityMethodPath =
        std::string("enmityContainer") + '\x1f' + "hasEnmityForTarget";
    const std::array<bahamut::lua::LuaHandleValue, 2> enmityArgs = {
        bahamut::lua::LuaHandleValue::Reference(
            bahamut::lua::LuaHandleKey::Entity({ session.character->id })),
        bahamut::lua::LuaHandleValue(7.0)
    };
    const std::array<bahamut::lua::LuaHandleValue, 1> enmityTargetArgs = {
        bahamut::lua::LuaHandleValue::Reference(
            bahamut::lua::LuaHandleKey::Entity({ session.character->id }))
    };
    static_cast<void>(resolver.CallEntityMethod(
        { contentActor.actorId }, updateEnmityMethod, enmityArgs));
    const auto hasEnmity = resolver.CallEntityMethod(
        { contentActor.actorId }, hasEnmityMethodPath, enmityTargetArgs);

    const std::vector<bahamut::lua::LuaCallbackTableRecordedCall> calls =
        resolver.RecordedCalls();
    const auto hasOwnerPrefixedCall = [&calls](std::string_view name, std::size_t count, const bahamut::lua::LuaCallbackArgument& owner)
    {
        return std::any_of(
            calls.begin(), calls.end(), [name, count, &owner](const bahamut::lua::LuaCallbackTableRecordedCall& call)
            {
                return call.name == name && call.arguments.size() == count &&
                       call.arguments.front().type == owner.type &&
                       call.arguments.front().numberValue == owner.numberValue &&
                       call.arguments.front().actorId == owner.actorId;
            });
    };
    const auto playerOwner  = bahamut::lua::LuaCallbackArgument::Number(static_cast<double>(player.actorId));
    const auto contentOwner = bahamut::lua::LuaCallbackArgument::ActorId(contentActor.actorId);
    const auto nested       = roster != nullptr && roster->fields.count("enmityContainer") != 0
                                  ? roster->fields.at("enmityContainer").AsTable()
                                  : nullptr;

    BAHAMUT_REQUIRE((roster != nullptr && hasRosterField("positionX") && hasRosterField("positionY") && hasRosterField("positionZ") && hasRosterField("rotation") && hasRosterField("target") && hasRosterMethod("setHP") && hasRosterMethod("setMod") && hasRosterMethod("moveTo") && hasRosterMethod("engage") && hasRosterMethod("addExp") && nested != nullptr && nested->fields.count("addBaseEnmity") != 0), "content roster player handles should expose the legacy fields and methods");
    BAHAMUT_REQUIRE((hasEnmityMethod("updateEnmity") && hasEnmityMethod("hasEnmityForTarget") && enmityContainer->fields.count("UpdateEnmity") == 0 && enmityContainer->fields.count("HasEnmityForTarget") == 0 && hasEnmity.has_value() && !std::get<bool>(hasEnmity->value)), "content actor enmity methods should use lowerCamelCase and preserve enmity queries");
    BAHAMUT_REQUIRE((hasOwnerPrefixedCall("setHP", 2, playerOwner) && hasOwnerPrefixedCall("setMod", 3, playerOwner) && hasOwnerPrefixedCall("moveTo", 6, playerOwner) && hasOwnerPrefixedCall("engage", 2, playerOwner) && hasOwnerPrefixedCall("addExp", 4, playerOwner) && hasOwnerPrefixedCall("addBaseEnmity", 2, playerOwner) && hasOwnerPrefixedCall("addBaseEnmity", 3, contentOwner)), "content roster player mutators should record owner-prefixed calls");
}

// Party gates (instance_raid getEntrants) read each member's own level and class.
TEST_CASE("Map Lua resolver exposes the world player level and discipline", "[map][map-lua-runtime-resolver]")
{
    using namespace bahamut::map;
    auto                                                      seed = MakeSession();
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(*seed.character);
    auto                                                      zones = MakeZoneRegistry();
    bahamut::lua::LuaHost                                     host(ProjectScriptsRoot());
    LuaHostMapRuntime                                         lua(host);
    SeededMapRuntime                                          runtime(zones, lua);
    REQUIRE(runtime.ProcessSessionBegin({ seed.sessionId, true }).Succeeded());
    auto* member = runtime.Sessions().GetSession(seed.sessionId);
    REQUIRE(member != nullptr);
    auto observer = MakeSession();
    observer.character->id += 1U;
    observer.character->parameters.mainSkill      = bahamut::ClassId::Crp;
    observer.character->parameters.mainSkillLevel = 1U;
    bahamut::lua::LuaCallbackActorLookupEntry worldPlayer;
    worldPlayer.actorId = seed.character->id;
    const std::array      worldPlayers{ worldPlayer };
    MapLuaDispatchContext context{ observer };
    context.playersInWorld = worldPlayers;
    context.sessions       = &runtime.Sessions();
    const bahamut::lua::LuaEntityKey target{ seed.character->id };
    const bahamut::lua::LuaEntityKey self{ observer.character->id };

    struct Expected
    {
        std::uint8_t classId;
        std::uint8_t level;
        bool         war;
        bool         magic;
    };

    // Each Disciple of War and Magic class, plus a crafter that is neither.
    constexpr std::array<Expected, 8> kExpected = { { { 2U, 12U, true, false },
                                                      { 3U, 47U, true, false },
                                                      { 4U, 30U, true, false },
                                                      { 7U, 50U, true, false },
                                                      { 8U, 5U, true, false },
                                                      { 22U, 33U, false, true },
                                                      { 23U, 50U, false, true },
                                                      { 29U, 20U, false, false } } };
    for (const Expected& row : kExpected)
    {
        CAPTURE(static_cast<int>(row.classId));
        member->character->parameters.mainSkill      = bahamut::ClassIdFromValue(row.classId);
        member->character->parameters.mainSkillLevel = row.level;
        MapLuaHandleResolver resolver(context);
        const auto           level = resolver.CallEntityMethod(target, "getLevel", {});
        const auto           war   = resolver.CallEntityMethod(target, "isDiscipleOfWar", {});
        const auto           magic = resolver.CallEntityMethod(target, "isDiscipleOfMagic", {});
        REQUIRE(level);
        REQUIRE(war);
        REQUIRE(magic);
        CHECK(std::get<double>(level->value) == static_cast<double>(row.level));
        CHECK(std::get<bool>(war->value) == row.war);
        CHECK(std::get<bool>(magic->value) == row.magic);
        // The caller's own handle still reads the caller.
        const auto own = resolver.CallEntityMethod(self, "getLevel", {});
        REQUIRE(own);
        CHECK(std::get<double>(own->value) == 1.0);
    }
    const auto projected = MapLuaHandleResolver(context).ResolveEntity(target);
    REQUIRE(projected);
    REQUIRE(projected->AsTable());
    const auto& fields = projected->AsTable()->fields;
    for (const char* name : { "getLevel", "isDiscipleOfWar", "isDiscipleOfMagic" })
    {
        CAPTURE(name);
        REQUIRE(fields.count(name) != 0U);
        CHECK(std::get_if<bahamut::lua::LuaHandleMethod>(&fields.at(name).value) != nullptr);
    }
}

TEST_CASE("Map Lua resolver exposes the positioned script actor MoveTo surface", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession             session = MakeSession();
    bahamut::map::MapLuaStaticActorEntry actor;
    actor.actorId                                            = bahamut::map::MakeNpcActorId(session.zoneId, 7);
    actor.actorName                                          = "PositionedActor";
    actor.actorClassId                                       = 1000458;
    actor.className                                          = "PopulaceStandard";
    actor.hasPosition                                        = true;
    actor.position                                           = bahamut::map::CharacterPosition{ 12.500, -3.250, 48.750, 0.500 };
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors = { actor };
    bahamut::map::MapLuaDispatchContext               context{
        session,
        session.zoneId,
        1,
        0,
        std::span<const bahamut::map::MapLuaStaticActorEntry>(actors),
        std::span<const bahamut::map::MapLuaStaticActorEntry>(actors),
        {},
        {},
        std::nullopt
    };
    bahamut::map::MapLuaHandleResolver  resolver(std::move(context));
    const bahamut::lua::LuaEntityKey    key{ actor.actorId };
    const auto                          resolved = resolver.ResolveEntity(key);
    const bahamut::lua::LuaHandleTable* table =
        resolved.has_value() ? resolved->AsTable() : nullptr;
    const auto hasMethod = [table](std::string_view name)
    {
        return table != nullptr && table->fields.count(std::string(name)) != 0 &&
               std::get_if<bahamut::lua::LuaHandleMethod>(
                   &table->fields.at(std::string(name)).value) != nullptr;
    };
    const auto                                        position      = resolver.CallEntityMethod(key, "getPos", {});
    const std::array<bahamut::lua::LuaHandleValue, 4> moveArguments = {
        bahamut::lua::LuaHandleValue(12.5),
        bahamut::lua::LuaHandleValue(-3.25),
        bahamut::lua::LuaHandleValue(48.75),
        bahamut::lua::LuaHandleValue(1.25)
    };
    static_cast<void>(resolver.CallEntityMethod(key, "moveTo", moveArguments));
    const auto calls = resolver.RecordedCalls();
    const auto move  = std::find_if(
        calls.begin(), calls.end(), [](const bahamut::lua::LuaCallbackTableRecordedCall& call)
        {
            return call.name == "moveTo";
        });
    BAHAMUT_REQUIRE((resolved.has_value() && hasMethod("getPos") && hasMethod("moveTo")), "positioned script actor handles should expose live position and movement");
    BAHAMUT_REQUIRE((position.has_value() && position->AsTable() != nullptr), "positioned script actor getPos should resolve its authored coordinates");
    BAHAMUT_REQUIRE((move != calls.end() && move->arguments.size() == 5 && move->arguments[0].type == bahamut::lua::LuaCallbackArgumentType::ActorId && move->arguments[0].actorId == actor.actorId && move->arguments[1].type == bahamut::lua::LuaCallbackArgumentType::Number && move->arguments[1].numberValue == 12.5 && move->arguments[2].type == bahamut::lua::LuaCallbackArgumentType::Number && move->arguments[2].numberValue == -3.25 && move->arguments[3].type == bahamut::lua::LuaCallbackArgumentType::Number && move->arguments[3].numberValue == 48.75 && move->arguments[4].type == bahamut::lua::LuaCallbackArgumentType::Number && move->arguments[4].numberValue == 1.25), "positioned script actor moveTo should record the existing actor movement intent");
}

TEST_CASE("Map Lua resolver status mutators overlay same-dispatch reads", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession   session = MakeSession();
    bahamut::map::StatusEffect effect;
    effect.id            = bahamut::map::ToEffectId(23129);
    effect.durationMs    = 1000;
    effect.magnitude     = 2;
    effect.tier          = 1;
    effect.extra         = 3;
    effect.sourceActorId = 1234;
    session.statusEffects.Add(effect);
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaDispatchContext               context{
        session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt
    };
    bahamut::map::MapLuaHandleResolver resolver(std::move(context));
    const bahamut::lua::LuaStatusKey   key{ session.character->id, 223129 };
    const auto                         set = [&](std::string_view name, double value)
    {
        return resolver.CallStatusMethod(
            key,
            name,
            std::array<bahamut::lua::LuaHandleValue, 1>{
                bahamut::lua::LuaHandleValue(value) });
    };
    static_cast<void>(set("setDuration", 42));
    static_cast<void>(set("setMagnitude", 99));
    static_cast<void>(set("setTier", 4));
    static_cast<void>(set("setExtra", 7));
    const auto                          duration     = resolver.CallStatusMethod(key, "getDuration", {});
    const auto                          magnitude    = resolver.CallStatusMethod(key, "getMagnitude", {});
    const auto                          tier         = resolver.CallStatusMethod(key, "getTier", {});
    const auto                          extra        = resolver.CallStatusMethod(key, "getExtra", {});
    const auto                          source       = resolver.CallStatusMethod(key, "getSource", {});
    const auto                          statusHandle = resolver.ResolveStatus(key);
    const bahamut::lua::LuaHandleTable* statusTable =
        statusHandle.has_value() ? statusHandle->AsTable() : nullptr;
    const auto intents = resolver.StatusUpdateIntents();
    BAHAMUT_REQUIRE((duration.has_value() && std::get<double>(duration->value) == 42.0), "status duration writes must overlay same-dispatch reads");
    BAHAMUT_REQUIRE((magnitude.has_value() && std::get<double>(magnitude->value) == 99.0), "status magnitude writes must overlay same-dispatch reads");
    BAHAMUT_REQUIRE((tier.has_value() && std::get<double>(tier->value) == 4.0), "status tier writes must overlay same-dispatch reads");
    BAHAMUT_REQUIRE((extra.has_value() && std::get<double>(extra->value) == 7.0), "status extra writes must overlay same-dispatch reads");
    BAHAMUT_REQUIRE((source.has_value() && std::get<double>(source->value) == 1234.0 && statusTable != nullptr && statusTable->fields.count("getSource") != 0 && statusTable->fields.count("GetSource") == 0), "status source accessor should use getSource and retain its actor id");
    BAHAMUT_REQUIRE((intents.size() == 4 && intents.front().ownerActorId == session.character->id && intents.front().statusEffectId == 223129), "status mutators must emit typed owner/effect update intents");
}

TEST_CASE("Map Lua resolver status add and removal overlay same-dispatch membership", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession   session = MakeSession();
    bahamut::map::StatusEffect effect;
    effect.id         = bahamut::map::ToEffectId(23129);
    effect.durationMs = 1000;
    effect.tier       = 1;
    session.statusEffects.Add(effect);
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaDispatchContext               context{
        session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt
    };
    bahamut::map::MapLuaHandleResolver                resolver(std::move(context));
    const bahamut::lua::LuaEntityKey                  player{ session.character->id };
    const std::string                                 statusPrefix = std::string("statusEffects") + '\x1f';
    const std::array<bahamut::lua::LuaHandleValue, 1> statusId     = {
        bahamut::lua::LuaHandleValue(223129.0)
    };

    const auto oldIdentity = resolver.HandleIdentity(
        bahamut::lua::LuaHandleKey::Status({ player.actorId, 223129 }));
    static_cast<void>(resolver.CallEntityMethod(
        player, statusPrefix + "removeStatusEffect", statusId));
    const auto removedHas = resolver.CallEntityMethod(
        player, statusPrefix + "hasStatusEffect", statusId);
    const auto removedGet = resolver.CallEntityMethod(
        player, statusPrefix + "getStatusEffect", statusId);

    const std::array<bahamut::lua::LuaHandleValue, 5> addArguments = {
        bahamut::lua::LuaHandleValue(223129.0),
        bahamut::lua::LuaHandleValue(4.0),
        bahamut::lua::LuaHandleValue(99.0),
        bahamut::lua::LuaHandleValue(42.0),
        bahamut::lua::LuaHandleValue(3000.0)
    };
    static_cast<void>(resolver.CallEntityMethod(
        player, statusPrefix + "addStatusEffect", addArguments));
    const auto addedHas = resolver.CallEntityMethod(
        player, statusPrefix + "hasStatusEffect", statusId);
    const auto addedGet = resolver.CallEntityMethod(
        player, statusPrefix + "getStatusEffect", statusId);
    const auto* addedReference = addedGet.has_value()
                                     ? std::get_if<bahamut::lua::LuaHandleReference>(
                                           &addedGet->value)
                                     : nullptr;
    const auto  newIdentity    = resolver.HandleIdentity(
        bahamut::lua::LuaHandleKey::Status({ player.actorId, 223129 }));
    const auto  projected = resolver.ResolveStatus({ player.actorId, 223129 });
    const auto* table     = projected.has_value() ? projected->AsTable() : nullptr;
    const auto  calls     = resolver.RecordedCalls();

    BAHAMUT_REQUIRE((removedHas.has_value() && std::holds_alternative<bool>(removedHas->value) && !std::get<bool>(removedHas->value) && removedGet.has_value() && removedGet->IsNil()), "status removal must hide same-dispatch membership");
    BAHAMUT_REQUIRE((addedHas.has_value() && std::holds_alternative<bool>(addedHas->value) && std::get<bool>(addedHas->value) && addedReference != nullptr), "status add must expose same-dispatch membership");
    BAHAMUT_REQUIRE((oldIdentity.has_value() && newIdentity.has_value() && oldIdentity != newIdentity), "status re-add must publish a fresh projected identity");
    BAHAMUT_REQUIRE((table != nullptr && std::get<double>(table->fields.at("tier").value) == 4.0 && std::get<double>(table->fields.at("magnitude").value) == 99.0 && std::get<double>(table->fields.at("durationMs").value) == 42.0 && std::get<double>(table->fields.at("tickIntervalMs").value) == 3000.0), "status add must project its fields within the dispatch");
    BAHAMUT_REQUIRE((calls.size() == 2 && calls[0].name == "removeStatusEffect" && calls[1].name == "addStatusEffect"), "status membership overlay must preserve ordered runtime calls");
}

TEST_CASE("Map Lua resolver hides a player status past its end before the sweep", "[map][map-lua-runtime-resolver]")
{
    const auto nowMillis = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch())
            .count());
    bahamut::map::MapSession session = MakeSession();
    // Blood for Blood (23219) ended half a second ago; 23220 is still running.
    bahamut::map::StatusEffect ended;
    ended.id         = bahamut::map::ToEffectId(23219);
    ended.durationMs = 30000;
    ended.appliedAt  = nowMillis - 30500U;
    session.statusEffects.Add(ended);
    bahamut::map::StatusEffect running;
    running.id         = bahamut::map::ToEffectId(23220);
    running.durationMs = 30000;
    running.appliedAt  = nowMillis;
    session.statusEffects.Add(running);
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaDispatchContext               context{
        session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt
    };
    bahamut::map::MapLuaHandleResolver resolver(std::move(context));
    const bahamut::lua::LuaEntityKey   player{ session.character->id };
    const std::string                  statusPrefix = std::string("statusEffects") + '';
    const auto                         read         = [&](std::string_view method, double id)
    {
        return resolver.CallEntityMethod(
            player, statusPrefix + std::string(method), std::array<bahamut::lua::LuaHandleValue, 1>{ bahamut::lua::LuaHandleValue(id) });
    };

    const auto endedHas = read("hasStatusEffect", 223219.0);
    const auto endedGet = read("getStatusEffect", 223219.0);
    const auto liveHas  = read("hasStatusEffect", 223220.0);
    const auto liveGet  = read("getStatusEffect", 223220.0);

    BAHAMUT_REQUIRE((session.statusEffects.Get(bahamut::map::ToEffectId(23219)) != nullptr), "the expired status stays in the container until the sweep");
    BAHAMUT_REQUIRE((endedHas.has_value() && std::holds_alternative<bool>(endedHas->value) && !std::get<bool>(endedHas->value) && endedGet.has_value() && endedGet->IsNil()), "a status past its end must read as absent");
    BAHAMUT_REQUIRE((liveHas.has_value() && std::holds_alternative<bool>(liveHas->value) && std::get<bool>(liveHas->value) && liveGet.has_value() && !liveGet->IsNil()), "a running status must still read as present");
}

TEST_CASE("Map Lua resolver captures the status instance generation", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession   session = MakeSession();
    bahamut::map::StatusEffect effect;
    effect.id        = bahamut::map::ToEffectId(23129);
    effect.appliedAt = 5000;
    session.statusEffects.Add(effect);
    const bahamut::map::StatusEffect* first =
        session.statusEffects.Get(bahamut::map::ToEffectId(23129));
    BAHAMUT_REQUIRE((first != nullptr && first->instanceGeneration != 0), "status container should assign a nonzero instance generation");
    const std::uint64_t firstGeneration = first->instanceGeneration;

    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaDispatchContext               context{
        session,
        session.zoneId,
        1,
        0,
        std::span<const bahamut::map::MapLuaStaticActorEntry>(actors),
        std::span<const bahamut::map::MapLuaStaticActorEntry>(actors),
        {},
        {},
        std::nullopt
    };
    bahamut::map::MapLuaHandleResolver resolver(std::move(context));
    const bahamut::lua::LuaStatusKey   key{ session.character->id, 223129 };
    static_cast<void>(resolver.CallStatusMethod(
        key,
        "setDuration",
        std::array<bahamut::lua::LuaHandleValue, 1>{
            bahamut::lua::LuaHandleValue(42.0) }));

    static_cast<void>(session.statusEffects.Remove(bahamut::map::ToEffectId(23129)));
    bahamut::map::StatusEffect replacement = effect;
    replacement.appliedAt                  = 5000;
    replacement.instanceGeneration         = 0;
    session.statusEffects.Add(std::move(replacement));
    const bahamut::map::StatusEffect* second =
        session.statusEffects.Get(bahamut::map::ToEffectId(23129));
    const auto intents = resolver.StatusUpdateIntents();
    BAHAMUT_REQUIRE((second != nullptr && second->instanceGeneration != 0 && second->instanceGeneration != firstGeneration), "re-added status should receive a fresh instance generation");
    BAHAMUT_REQUIRE((intents.size() == 1 && intents.front().hasIdentity && intents.front().expectedInstanceGeneration == firstGeneration), "status update intent should retain the original instance generation");
}

TEST_CASE("Map Lua resolver status overlay drops a re-added instance", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession   session = MakeSession();
    bahamut::map::StatusEffect effect;
    effect.id         = bahamut::map::ToEffectId(23129);
    effect.durationMs = 1000;
    session.statusEffects.Add(effect);
    const bahamut::map::StatusEffect* first =
        session.statusEffects.Get(bahamut::map::ToEffectId(23129));
    BAHAMUT_REQUIRE((first != nullptr && first->instanceGeneration != 0), "status overlay regression should start with a modeled status instance");

    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaDispatchContext               context{
        session,
        session.zoneId,
        1,
        0,
        std::span<const bahamut::map::MapLuaStaticActorEntry>(actors),
        std::span<const bahamut::map::MapLuaStaticActorEntry>(actors),
        {},
        {},
        std::nullopt
    };
    bahamut::map::MapLuaHandleResolver resolver(std::move(context));
    const bahamut::lua::LuaStatusKey   key{ session.character->id, 223129 };
    static_cast<void>(resolver.CallStatusMethod(
        key,
        "setDuration",
        std::array<bahamut::lua::LuaHandleValue, 1>{ bahamut::lua::LuaHandleValue(42.0) }));

    static_cast<void>(session.statusEffects.Remove(bahamut::map::ToEffectId(23129)));
    bahamut::map::StatusEffect replacement;
    replacement.id         = bahamut::map::ToEffectId(23129);
    replacement.durationMs = 777;
    session.statusEffects.Add(std::move(replacement));
    const auto   duration      = resolver.CallStatusMethod(key, "getDuration", {});
    const double durationValue = duration.has_value()
                                     ? std::get<double>(duration->value)
                                     : -1.0;
    BAHAMUT_REQUIRE((duration.has_value() && durationValue == 777.0), "status overlay must not leak across same-id status re-add");
}

TEST_CASE("Lua host runtime propagates the status instance generation", "[map][map-lua-runtime-resolver]")
{
    bahamut::lua::LuaHost                                   host(ScriptsRoot());
    const std::vector<bahamut::map::MapLuaStaticActorEntry> staticActors = {
        { 0xA0F00010, "DftFst", 1000458, "", "" },
        { 0xA0F055F7, "PlaceDrivenCommand", 1000458, "", "" }
    };
    const std::vector<bahamut::map::MapLuaStaticActorEntry> scriptActors = {
        { bahamut::map::MakeNpcActorId(155, 1),
          "Pfarahr",
          1000458,
          "/Chara/Npc/Populace/PopulaceStandard",
          "PopulaceStandard" }
    };
    bahamut::map::LuaHostMapRuntime runtime(
        host,
        staticActors,
        scriptActors);

    bahamut::map::MapSession session   = MakeSession();
    const auto               nowMillis = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch())
            .count());
    for (const bahamut::map::CharacterStatusEffect& row : session.character->statusEffects)
    {
        session.statusEffects.Add(bahamut::map::StatusEffect::FromCharacterRow(row, nowMillis));
    }

    const bahamut::map::MapLuaRuntimeStatus status = runtime.CallPlayerHook(
        bahamut::map::MapLuaHookKind::OnLogin,
        session,
        23001,
        "sea0Field01");
    const auto findAction = [&status](bahamut::map::MapLuaRuntimeActionKind kind,
                                      std::uint32_t                         effectId)
        -> const bahamut::map::MapLuaRuntimeAction*
    {
        const auto found = std::find_if(
            status.runtimeActions.begin(),
            status.runtimeActions.end(),
            [kind, effectId](const bahamut::map::MapLuaRuntimeAction& action)
            {
                return action.kind == kind && action.statusEffectId == effectId;
            });
        return found == status.runtimeActions.end() ? nullptr : &*found;
    };
    const bahamut::map::MapLuaRuntimeAction* replace = findAction(
        bahamut::map::MapLuaRuntimeActionKind::StatusEffectReplace,
        223129);
    const bahamut::map::MapLuaRuntimeAction* remove = findAction(
        bahamut::map::MapLuaRuntimeActionKind::StatusEffectRemove,
        223140);
    BAHAMUT_REQUIRE(status.Succeeded(), "status identity propagation fixture should execute");
    BAHAMUT_REQUIRE((replace != nullptr && replace->statusUpdateHasIdentity && replace->statusExpectedInstanceGeneration != 0), "status replace action should carry typed identity metadata");
    BAHAMUT_REQUIRE((remove != nullptr && remove->statusUpdateHasIdentity && remove->statusExpectedInstanceGeneration != 0), "status remove action should carry typed identity metadata");
}

TEST_CASE("Map Lua resolver drops a status update after a same-dispatch removal and keeps earlier ones ordered", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession   session = MakeSession();
    bahamut::map::StatusEffect effect;
    effect.id         = bahamut::map::ToEffectId(23129);
    effect.durationMs = 1000;
    effect.appliedAt  = 123456;
    session.statusEffects.Add(effect);
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaDispatchContext               context{
        session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt
    };
    bahamut::map::MapLuaHandleResolver resolver(std::move(context));
    const bahamut::lua::LuaStatusKey   statusKey{ session.character->id, 223129 };
    const bahamut::lua::LuaHandleValue statusReference =
        bahamut::lua::LuaHandleValue::Reference(bahamut::lua::LuaHandleKey::Status(statusKey));
    const std::array<bahamut::lua::LuaHandleValue, 1> removeArgs = { statusReference };
    static_cast<void>(resolver.CallStatusMethod(
        statusKey, "removeStatusEffect", removeArgs));
    static_cast<void>(resolver.CallStatusMethod(
        statusKey, "setDuration", std::array<bahamut::lua::LuaHandleValue, 1>{ bahamut::lua::LuaHandleValue(42.0) }));
    const auto removedThenUpdated = resolver.StatusUpdateIntents();

    bahamut::map::MapLuaHandleResolver reverse(std::move(context));
    static_cast<void>(reverse.CallStatusMethod(
        statusKey, "setDuration", std::array<bahamut::lua::LuaHandleValue, 1>{ bahamut::lua::LuaHandleValue(43.0) }));
    static_cast<void>(reverse.CallStatusMethod(
        statusKey, "removeStatusEffect", removeArgs));
    const auto updatedThenRemoved = reverse.StatusUpdateIntents();
    const auto ordered            = reverse.OrderedRecordedCalls();
    BAHAMUT_REQUIRE(removedThenUpdated.empty(), "status update after same-dispatch removal must be dropped");
    BAHAMUT_REQUIRE(updatedThenRemoved.size() == 1, "status update before same-dispatch removal must remain ordered");
    BAHAMUT_REQUIRE(ordered.empty(), "status-only removal should remain a typed resolver intent");
}

TEST_CASE("Map Lua resolver follows package add rules", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession            session  = MakeSession();
    bahamut::map::CharacterItemPackage* currency = nullptr;
    for (bahamut::map::CharacterItemPackage& package : session.character->itemPackages)
    {
        if (package.packageId == bahamut::map::kCharacterItemPackageCurrencyCrystals)
        {
            currency = &package;
            break;
        }
    }
    if (currency == nullptr)
    {
        session.character->itemPackages.push_back(
            { bahamut::map::kCharacterItemPackageCurrencyCrystals, {} });
        currency = &session.character->itemPackages.back();
    }
    const std::uint16_t currencyCapacity = bahamut::map::GetCharacterItemPackageCapacity(
                                               bahamut::map::kCharacterItemPackageCurrencyCrystals)
                                               .value_or(0);
    BAHAMUT_REQUIRE(currencyCapacity != 0, "resolver package-rule fixture should expose currency capacity");
    currency->items.resize(currencyCapacity);
    for (std::size_t index = 0; index < currency->items.size(); ++index)
    {
        currency->items[index] = MakeInventoryItem(
            0x500000 + index,
            2000000 + static_cast<std::uint32_t>(index),
            1,
            1);
    }
    currency->items[0] = MakeInventoryItem(0x500000, 1000001, 1, 1);

    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    const std::vector<bahamut::map::MapLuaItemEntry>  items = {
        { 1000001, "currency rule item", "currency", 1, 0, false, false },
        { 8040001, "unknown package item", "material", 1, 0, false, false }
    };
    bahamut::map::MapLuaDispatchContext context{
        session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt
    };
    context.items = items;
    bahamut::map::MapLuaHandleResolver resolver(std::move(context));
    const bahamut::lua::LuaEntityKey   playerKey{ session.character->id };

    std::string currencyAdd = "itemPackages";
    currencyAdd.push_back('\x1f');
    currencyAdd += std::to_string(bahamut::map::kCharacterItemPackageCurrencyCrystals);
    currencyAdd.push_back('\x1f');
    currencyAdd += "addItem";
    const std::array<bahamut::lua::LuaHandleValue, 3> currencyArguments = {
        bahamut::lua::LuaHandleValue(1000001.0),
        bahamut::lua::LuaHandleValue(1.0),
        bahamut::lua::LuaHandleValue(1.0)
    };
    const auto currencyResult = resolver.CallEntityMethod(
        playerKey, currencyAdd, currencyArguments);

    std::string unknownAdd = "itemPackages";
    unknownAdd.push_back('\x1f');
    unknownAdd += "65534";
    unknownAdd.push_back('\x1f');
    unknownAdd += "addItem";
    const std::array<bahamut::lua::LuaHandleValue, 1> unknownArguments = {
        bahamut::lua::LuaHandleValue(8040001.0)
    };
    const auto unknownResult = resolver.CallEntityMethod(
        playerKey, unknownAdd, unknownArguments);

    const double* currencyCode = currencyResult.has_value()
                                     ? std::get_if<double>(&currencyResult->value)
                                     : nullptr;
    const double* unknownCode  = unknownResult.has_value()
                                     ? std::get_if<double>(&unknownResult->value)
                                     : nullptr;
    BAHAMUT_REQUIRE((currencyCode != nullptr && *currencyCode == 0.0), "resolver should use the data-driven accumulating package rule");
    BAHAMUT_REQUIRE((unknownCode != nullptr && *unknownCode == 0.0), "resolver should defer zero-capacity package fullness");
}

TEST_CASE("Map Lua resolver exposes the world manager lookup and spawn surface", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession                          session = MakeSession();
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    std::vector<bahamut::map::MapLuaZoneEntry>        zones = {
        { 133, 0, "sea0Field01", "Lower La Noscea" },
        { 128, 0, "sea0Field02", "Upper La Noscea" }
    };
    const std::vector<std::int32_t>     entrances = { 18, 8 };
    bahamut::map::MapLuaDispatchContext context{
        session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, std::span<const bahamut::map::MapLuaZoneEntry>(zones), std::nullopt, std::span<const std::int32_t>(entrances)
    };
    context.mobSpawnPoints = ProductionMobSpawnPoints().SpawnPoints();
    bahamut::map::MapLuaHandleResolver resolver(std::move(context));
    const bahamut::lua::LuaEntityKey   worldManager{ bahamut::map::kWorldManagerHandleActorId };
    const bool                         hasCorrectSpawnMethod =
        resolver.HasMethod(
            bahamut::lua::LuaHandleKey::Entity(worldManager), "spawnBattleNpcById");
    const bool hasLegacySpawnTypo = resolver.HasMethod(
        bahamut::lua::LuaHandleKey::Entity(worldManager), "spawnBattleNpc");
    const auto zoneHit = resolver.CallEntityMethod(
        worldManager, "getZoneIdByName", std::array<bahamut::lua::LuaHandleValue, 1>{ bahamut::lua::LuaHandleValue("lower la noscea") });
    const auto zoneMiss = resolver.CallEntityMethod(
        worldManager, "getZoneIdByName", std::array<bahamut::lua::LuaHandleValue, 1>{ bahamut::lua::LuaHandleValue("missing zone") });
    const auto entranceHit = resolver.CallEntityMethod(
        worldManager, "getZoneEntranceId", std::array<bahamut::lua::LuaHandleValue, 1>{ bahamut::lua::LuaHandleValue(1.0) });
    const auto entranceMiss = resolver.CallEntityMethod(
        worldManager, "getZoneEntranceId", std::array<bahamut::lua::LuaHandleValue, 1>{ bahamut::lua::LuaHandleValue(99.0) });
    const auto battleNpc = resolver.CallEntityMethod(
        worldManager, "spawnBattleNpcById", std::array<bahamut::lua::LuaHandleValue, 2>{ bahamut::lua::LuaHandleValue(166000.0), bahamut::lua::LuaHandleValue(7.0) });
    const auto battleNpcFromAreaHandle = resolver.CallEntityMethod(
        worldManager, "spawnBattleNpcById", std::array<bahamut::lua::LuaHandleValue, 2>{ bahamut::lua::LuaHandleValue(166000.0), bahamut::lua::LuaHandleValue::Reference(bahamut::lua::LuaHandleKey::Entity({ bahamut::map::MakeMapLuaContentAreaHandleActorId(9) })) });
    const auto missingBattleNpc = resolver.CallEntityMethod(
        worldManager, "spawnBattleNpcById", std::array<bahamut::lua::LuaHandleValue, 1>{ bahamut::lua::LuaHandleValue(999999.0) });
    const auto* battleNpcReference = battleNpc.has_value()
                                         ? std::get_if<bahamut::lua::LuaHandleReference>(
                                               &battleNpc->value)
                                         : nullptr;
    const auto  recordedCalls      = resolver.RecordedCalls();
    const auto  normalizedAreaCall = std::find_if(
        recordedCalls.rbegin(), recordedCalls.rend(), [](const bahamut::lua::LuaCallbackTableRecordedCall& call)
        {
            return call.name == "spawnBattleNpcById" && call.arguments.size() == 3 &&
                   call.arguments[1].type == bahamut::lua::LuaCallbackArgumentType::Number &&
                   call.arguments[1].numberValue == 9.0 &&
                   call.arguments[2].type == bahamut::lua::LuaCallbackArgumentType::ActorId &&
                   call.arguments[2].actorId ==
                       bahamut::map::MakeContentBattleNpcActorId(166, 0, 166000);
        });
    BAHAMUT_REQUIRE((hasCorrectSpawnMethod && !hasLegacySpawnTypo), "world manager should advertise spawnBattleNpcById with exact casing");
    BAHAMUT_REQUIRE((zoneHit.has_value() && std::get<double>(zoneHit->value) == 133.0), "getZoneIdByName should resolve normalized zone and place names");
    BAHAMUT_REQUIRE((zoneMiss.has_value() && std::get<double>(zoneMiss->value) == 0.0), "getZoneIdByName should return zero for a missing zone");
    BAHAMUT_REQUIRE((entranceHit.has_value() && std::get<double>(entranceHit->value) == 8.0), "getZoneEntranceId should resolve an indexed entrance");
    BAHAMUT_REQUIRE((entranceMiss.has_value() && std::get<double>(entranceMiss->value) == 0.0), "getZoneEntranceId should return zero for an out-of-range index");
    BAHAMUT_REQUIRE((battleNpcReference != nullptr && battleNpcReference->key.kind == bahamut::lua::LuaHandleKind::Entity && battleNpcReference->key.entity.actorId == bahamut::map::MakeContentBattleNpcActorId(166, 0, 166000)), "spawnBattleNpcById should return a typed actor handle on a hit");
    BAHAMUT_REQUIRE((battleNpcFromAreaHandle.has_value() && !battleNpcFromAreaHandle->IsNil() && normalizedAreaCall != recordedCalls.rend()), "spawnBattleNpcById should normalize a typed content-area handle to its area id");
    BAHAMUT_REQUIRE((missingBattleNpc.has_value() && missingBattleNpc->IsNil()), "spawnBattleNpcById should return nil for an unknown battle NPC");
}

TEST_CASE("Map Lua resolver content area SpawnActor preserves the actor id type", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession          session = MakeSession();
    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = 0;
    contentArea.ownerSessionId  = session.sessionId;
    contentArea.starterActorId  = session.character->id;
    contentArea.parentZoneId    = session.zoneId;
    contentArea.directorActorId = bahamut::map::MakeDirectorActorId(session.zoneId, 0);
    contentArea.isFinished      = false;
    contentArea.instanceSlot    = 2;
    bahamut::map::MapContentActorState priorActor;
    priorActor.actorId      = bahamut::map::MakeContentSpawnActorId(session.zoneId, 2, 5);
    priorActor.actorClassId = 1090384;
    contentArea.spawnedActors.push_back(priorActor);
    session.contentAreas.push_back(std::move(contentArea));

    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaDispatchContext               context{
        session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt
    };
    bahamut::map::MapLuaHandleResolver resolver(std::move(context));
    const bahamut::lua::LuaEntityKey   contentAreaHandle{
        bahamut::map::MakeMapLuaContentAreaHandleActorId(0)
    };
    const auto                                        resolved  = resolver.ResolveEntity(contentAreaHandle);
    const std::array<bahamut::lua::LuaHandleValue, 7> spawnArgs = {
        bahamut::lua::LuaHandleValue(1090384.0), bahamut::lua::LuaHandleValue("Opening_Stoper"), bahamut::lua::LuaHandleValue(356.09), bahamut::lua::LuaHandleValue(3.74), bahamut::lua::LuaHandleValue(-701.62), bahamut::lua::LuaHandleValue(-1.41), bahamut::lua::LuaHandleValue(1001.0)
    };
    static_cast<void>(resolver.CallEntityMethod(contentAreaHandle, "spawnActor", spawnArgs));
    const auto calls = resolver.RecordedCalls();
    const auto call  = std::find_if(
        calls.begin(), calls.end(), [](const bahamut::lua::LuaCallbackTableRecordedCall& recorded)
        {
            return recorded.name == "spawnActor";
        });
    BAHAMUT_REQUIRE(resolved.has_value(), "an active content area should resolve its typed handle");
    BAHAMUT_REQUIRE((call != calls.end() && call->arguments.size() == 9 && call->arguments[0].type == bahamut::lua::LuaCallbackArgumentType::Number && call->arguments[0].numberValue == 0.0 && call->arguments[1].type == bahamut::lua::LuaCallbackArgumentType::ActorId && call->arguments[1].actorId == bahamut::map::MakeContentSpawnActorId(session.zoneId, 2, 6)), "generated content-area spawn actors should record an ActorId argument");
    BAHAMUT_REQUIRE((call != calls.end() && call->arguments.size() == 9 && call->arguments[8].type == bahamut::lua::LuaCallbackArgumentType::Number && call->arguments[8].numberValue == 1001.0), "the optional motion pack should arrive as the ninth recorded argument");
}

// A second concurrent instance of one content holds a non-zero slot, so the
// resolver must mint its spawn handles against that slot rather than slot 0.
TEST_CASE("Map Lua resolver SpawnBattleNpc carries the area instance slot", "[map][map-lua-runtime-resolver]")
{
    constexpr std::uint32_t kSecondInstanceSlot = 1;
    constexpr std::uint32_t kContentAreaId      = 0;
    constexpr std::uint32_t kBattleNpcId        = 166000;

    bahamut::map::MapSession          session = MakeSession();
    bahamut::map::MapContentAreaState contentArea;
    contentArea.contentAreaId   = kContentAreaId;
    contentArea.ownerSessionId  = session.sessionId;
    contentArea.starterActorId  = session.character->id;
    contentArea.parentZoneId    = session.zoneId;
    contentArea.instanceSlot    = kSecondInstanceSlot;
    contentArea.directorActorId = bahamut::map::MakeDirectorActorId(session.zoneId, 0);
    session.contentAreas.push_back(std::move(contentArea));

    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaDispatchContext               context{
        session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt
    };
    context.mobSpawnPoints = ProductionMobSpawnPoints().SpawnPoints();
    bahamut::map::MapLuaHandleResolver resolver(std::move(context));
    const bahamut::lua::LuaEntityKey   worldManager{ bahamut::map::kWorldManagerHandleActorId };
    const auto                         spawned = resolver.CallEntityMethod(
        worldManager, "spawnBattleNpcById", std::array<bahamut::lua::LuaHandleValue, 2>{ bahamut::lua::LuaHandleValue(static_cast<double>(kBattleNpcId)), bahamut::lua::LuaHandleValue::Reference(bahamut::lua::LuaHandleKey::Entity({ bahamut::map::MakeMapLuaContentAreaHandleActorId(kContentAreaId) })) });

    const bahamut::map::MapContentBattleSpawnPoint* spawnPoint =
        ProductionMobSpawnPoints().FindByBattleNpcId(kBattleNpcId);
    BAHAMUT_REQUIRE(spawnPoint != nullptr, "the slotted spawn test should find its battle NPC spawn point");
    const std::uint32_t slottedActorId = bahamut::map::MakeContentBattleNpcActorId(
        spawnPoint->zoneId, kSecondInstanceSlot, kBattleNpcId);
    const std::uint32_t slotZeroActorId = bahamut::map::MakeContentBattleNpcActorId(
        spawnPoint->zoneId, 0, kBattleNpcId);

    const auto* reference = spawned.has_value()
                                ? std::get_if<bahamut::lua::LuaHandleReference>(&spawned->value)
                                : nullptr;
    const auto  calls     = resolver.RecordedCalls();
    const auto  call      = std::find_if(
        calls.begin(), calls.end(), [](const bahamut::lua::LuaCallbackTableRecordedCall& recorded)
        {
            return recorded.name == "spawnBattleNpcById";
        });

    BAHAMUT_REQUIRE(slottedActorId != slotZeroActorId, "a non-zero instance slot should change the derived actor id");
    BAHAMUT_REQUIRE((reference != nullptr && reference->key.kind == bahamut::lua::LuaHandleKind::Entity && reference->key.entity.actorId == slottedActorId), "spawnBattleNpcById should hand the script its own instance's actor id");
    BAHAMUT_REQUIRE((call != calls.end() && call->arguments.size() == 3 && call->arguments[2].type == bahamut::lua::LuaCallbackArgumentType::ActorId && call->arguments[2].actorId == slottedActorId), "the recorded spawn should carry the area's slotted actor id");
}

TEST_CASE("Map Lua resolver exposes the item package read surface", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession           session = MakeSession();
    bahamut::map::CharacterItemPackage package;
    package.packageId = bahamut::map::kCharacterItemPackageNormal;
    package.items.push_back(MakeInventoryItem(1, 5001, 2, 1));
    bahamut::map::CharacterInventoryItem savedItem =
        MakeInventoryItem(2, 5001, 3, 2);
    savedItem.modifiers = bahamut::map::CharacterItemModifiers{
        .durability = 4321
    };
    package.items.push_back(std::move(savedItem));
    package.items.push_back(MakeInventoryItem(3, 5002, 4, 1));
    session.character->itemPackages.push_back(std::move(package));
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaDispatchContext               context{
        session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt
    };
    bahamut::map::MapLuaHandleResolver resolver(std::move(context));
    const bahamut::lua::LuaEntityKey   player{ session.character->id };
    const std::string                  packageMethod =
        std::string("itemPackages") + '\x1f' + "0" + '\x1f';
    const std::array<bahamut::lua::LuaHandleValue, 2> countArgs = {
        bahamut::lua::LuaHandleValue(5001.0), bahamut::lua::LuaHandleValue(2.0)
    };
    const std::array<bahamut::lua::LuaHandleValue, 3> hasArgs = {
        bahamut::lua::LuaHandleValue(5001.0), bahamut::lua::LuaHandleValue(3.0), bahamut::lua::LuaHandleValue(2.0)
    };
    const auto count = resolver.CallEntityMethod(
        player, packageMethod + "getItemCount", countArgs);
    const auto has = resolver.CallEntityMethod(
        player, packageMethod + "hasItem", hasArgs);
    const auto slot = resolver.CallEntityMethod(
        player, packageMethod + "getItemAtSlot", std::array<bahamut::lua::LuaHandleValue, 1>{ bahamut::lua::LuaHandleValue(1.0) });
    const auto emptySlot = resolver.CallEntityMethod(
        player, packageMethod + "getItemAtSlot", std::array<bahamut::lua::LuaHandleValue, 1>{ bahamut::lua::LuaHandleValue(7.0) });
    const bahamut::lua::LuaHandleTable* slotTable =
        slot.has_value() ? slot->AsTable() : nullptr;
    const bool slotItemMatches = slotTable != nullptr &&
                                 slotTable->fields.count("itemId") != 0 &&
                                 std::get<double>(slotTable->fields.at("itemId").value) == 5001.0 &&
                                 slotTable->fields.count("durability") != 0 &&
                                 std::get<double>(slotTable->fields.at("durability").value) == 4321.0;
    BAHAMUT_REQUIRE((count.has_value() && std::get<double>(count->value) == 3.0), "item-package count must filter by item id and quality");
    BAHAMUT_REQUIRE((has.has_value() && std::get<bool>(has->value)), "item-package hasItem must honor minimum quantity and quality");
    BAHAMUT_REQUIRE(slotItemMatches, "item-package getItemAtSlot must return the live row and durability");
    BAHAMUT_REQUIRE((emptySlot.has_value() && emptySlot->IsNil()), "item-package getItemAtSlot must return nil for an empty slot");
}

TEST_CASE("Map Lua resolver preserves item reference arguments", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession                          session = MakeSession();
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaDispatchContext               context{
        session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt
    };
    bahamut::map::MapLuaHandleResolver                resolver(std::move(context));
    const bahamut::lua::LuaHandleValue                itemRef   = bahamut::lua::LuaHandleValue::Table({ { "actorId", bahamut::lua::LuaHandleValue(256.0) },
                                                                                                        { "unknown", bahamut::lua::LuaHandleValue(0.0) },
                                                                                                        { "slot", bahamut::lua::LuaHandleValue(3.0) },
                                                                                                        { "itemPackage", bahamut::lua::LuaHandleValue(1.0) } });
    const std::array<bahamut::lua::LuaHandleValue, 2> arguments = {
        bahamut::lua::LuaHandleValue("trade"), itemRef
    };
    static_cast<void>(resolver.CallEntityMethod(
        { session.character->id }, "runEventFunction", arguments));
    const auto calls        = resolver.RecordedCalls();
    const bool itemArgument = calls.size() == 1 && calls.front().arguments.size() == 2 &&
                              calls.front().arguments[1].type ==
                                  bahamut::lua::LuaCallbackArgumentType::ItemRef;
    BAHAMUT_REQUIRE(itemArgument, "item reference tables must remain typed callback arguments");
    BAHAMUT_REQUIRE((calls.front().arguments[1].actorId == 256 && calls.front().arguments[1].itemRefSlot == 3 && calls.front().arguments[1].itemRefPackageId == 1), "item reference callback arguments must preserve identity fields");
}

TEST_CASE("Map Lua resolver drops nested stale handle arguments", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession                          session = MakeSession();
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors  = {
        { 0xA0F00010, "TargetActor", 1000458, "", "" },
        { 0xA0F00011, "NestedActor", 1000458, "", "" }
    };
    bahamut::map::MapLuaDispatchContext context{
        session,
        session.zoneId,
        1,
        0,
        std::span<const bahamut::map::MapLuaStaticActorEntry>(actors),
        std::span<const bahamut::map::MapLuaStaticActorEntry>(actors),
        {},
        {},
        std::nullopt
    };
    bahamut::map::MapLuaHandleResolver                resolver(std::move(context));
    const bahamut::lua::LuaEntityKey                  target{ 0xA0F00010 };
    const bahamut::lua::LuaHandleValue                nested    = bahamut::lua::LuaHandleValue::Table({ { "inner", bahamut::lua::LuaHandleValue::Table({ { "actor", bahamut::lua::LuaHandleValue::Reference(bahamut::lua::LuaHandleKey::Entity({ 0xA0F00011 })) } }) } });
    const std::array<bahamut::lua::LuaHandleValue, 1> arguments = { nested };
    static_cast<void>(resolver.CallEntityMethod(target, "runEventFunction", arguments));

    actors[1].actorId = 0xA0F00012;
    BAHAMUT_REQUIRE(resolver.ResolveEntity(target).has_value(), "nested stale argument target should remain live");
    BAHAMUT_REQUIRE(resolver.RecordedCalls().empty(), "recorded calls must drop arguments containing a stale nested handle");
}

TEST_CASE("Map Lua resolver tombstones generated content handles after finish", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession session = MakeSession();
    session.nextContentAreaId        = 7;

    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaDispatchContext               context{
        session,
        session.zoneId,
        1,
        0,
        std::span<const bahamut::map::MapLuaStaticActorEntry>(actors),
        std::span<const bahamut::map::MapLuaStaticActorEntry>(actors),
        {},
        {},
        std::nullopt
    };
    bahamut::map::MapLuaHandleResolver resolver(std::move(context));
    const bahamut::lua::LuaZoneKey     zoneHandle{ session.zoneId, 1 };
    const auto                         createdArea          = resolver.CallZoneMethod(zoneHandle, "createContentArea", {});
    const auto*                        createdAreaReference = createdArea.has_value()
                                                                  ? std::get_if<bahamut::lua::LuaHandleReference>(
                                                                        &createdArea->value)
                                                                  : nullptr;
    BAHAMUT_REQUIRE(createdAreaReference != nullptr, "generated content area should return a typed area handle");
    const bahamut::lua::LuaEntityKey                  areaHandle     = createdAreaReference->key.entity;
    const std::array<bahamut::lua::LuaHandleValue, 6> spawnArguments = {
        bahamut::lua::LuaHandleValue(1090384.0),
        bahamut::lua::LuaHandleValue("Opening_Stoper"),
        bahamut::lua::LuaHandleValue(356.09),
        bahamut::lua::LuaHandleValue(3.74),
        bahamut::lua::LuaHandleValue(-701.62),
        bahamut::lua::LuaHandleValue(-1.41)
    };
    BAHAMUT_REQUIRE(resolver.ResolveEntity(areaHandle).has_value(), "active content area should project its generated handle");
    const auto spawned = resolver.CallEntityMethod(
        areaHandle, "spawnActor", spawnArguments);
    const auto* spawnedReference = spawned.has_value()
                                       ? std::get_if<bahamut::lua::LuaHandleReference>(
                                             &spawned->value)
                                       : nullptr;
    BAHAMUT_REQUIRE(spawnedReference != nullptr, "active generated content area should return a typed actor handle");
    const bahamut::lua::LuaEntityKey actorHandle = spawnedReference->key.entity;
    static_cast<void>(resolver.CallZoneMethod(zoneHandle, "contentFinished", {}));
    const auto callsAfterFinish = resolver.RecordedCalls();
    const bool spawnRetained    = std::any_of(
        callsAfterFinish.begin(),
        callsAfterFinish.end(),
        [](const bahamut::lua::LuaCallbackTableRecordedCall& call)
        {
            return call.name == "spawnActor";
        });

    const auto staleAreaCall = resolver.CallEntityMethod(
        areaHandle, "spawnActor", spawnArguments);
    const auto staleActorCall = resolver.CallEntityMethod(
        actorHandle,
        "changeState",
        std::array<bahamut::lua::LuaHandleValue, 1>{ bahamut::lua::LuaHandleValue(1.0) });
    const auto callsAfterStale = resolver.RecordedCalls();
    BAHAMUT_REQUIRE((!resolver.ResolveEntity(areaHandle).has_value() && !resolver.ResolveEntity(actorHandle).has_value()), "contentFinished should invalidate held generated area and actor handles");
    BAHAMUT_REQUIRE(spawnRetained, "contentFinished should preserve the previously recorded generated actor call");
    BAHAMUT_REQUIRE((!staleAreaCall.has_value() && !staleActorCall.has_value()), "tombstoned generated handles should reject post-finish methods");
    BAHAMUT_REQUIRE(callsAfterStale.size() == callsAfterFinish.size(), "tombstoned generated handles must not record post-finish actions");
}

TEST_CASE("Map Lua resolver generated content recreate preserves generation intents", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession session = MakeSession();
    session.nextContentAreaId        = 7;

    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaDispatchContext               context{
        session,
        session.zoneId,
        1,
        0,
        std::span<const bahamut::map::MapLuaStaticActorEntry>(actors),
        std::span<const bahamut::map::MapLuaStaticActorEntry>(actors),
        {},
        {},
        std::nullopt
    };
    bahamut::map::MapLuaHandleResolver resolver(std::move(context));
    const bahamut::lua::LuaZoneKey     zone{ session.zoneId, 1 };
    const auto                         firstArea      = resolver.CallZoneMethod(zone, "createContentArea", {});
    const auto*                        firstReference = firstArea.has_value()
                                                            ? std::get_if<bahamut::lua::LuaHandleReference>(&firstArea->value)
                                                            : nullptr;
    BAHAMUT_REQUIRE(firstReference != nullptr, "first generated content area should return a typed handle");
    const bahamut::lua::LuaHandleKey areaKey       = firstReference->key;
    const auto                       firstIdentity = resolver.HandleIdentity(areaKey);
    BAHAMUT_REQUIRE(firstIdentity.has_value(), "first generated content area should have a resolver identity");
    const bahamut::lua::LuaHandleValue oldArea = bahamut::lua::LuaHandleValue::Reference(
        areaKey,
        {},
        *firstIdentity);
    const bahamut::lua::LuaEntityKey                  player{ session.character->id };
    const std::array<bahamut::lua::LuaHandleValue, 1> oldArgument = { oldArea };
    static_cast<void>(resolver.CallEntityMethod(player, "runEventFunction", oldArgument));

    static_cast<void>(resolver.CallZoneMethod(zone, "contentFinished", {}));
    const auto secondArea     = resolver.CallZoneMethod(zone, "createContentArea", {});
    const auto secondIdentity = resolver.HandleIdentity(areaKey);
    BAHAMUT_REQUIRE((secondArea.has_value() && secondIdentity.has_value() && *secondIdentity != *firstIdentity), "recreated content area should receive a fresh identity");

    // The old-generation call after finish must be dropped, while a new
    // handle returned by the equivalent recreate remains recordable.
    static_cast<void>(resolver.CallEntityMethod(player, "runEventFunction", oldArgument));
    const bahamut::lua::LuaHandleValue newArea = bahamut::lua::LuaHandleValue::Reference(
        areaKey,
        {},
        *secondIdentity);
    const std::array<bahamut::lua::LuaHandleValue, 1> newArgument = { newArea };
    static_cast<void>(resolver.CallEntityMethod(player, "runEventFunction", newArgument));

    const auto calls         = resolver.RecordedCalls();
    const auto runEventCalls = std::count_if(
        calls.begin(),
        calls.end(),
        [](const bahamut::lua::LuaCallbackTableRecordedCall& call)
        {
            return call.name == "runEventFunction";
        });
    BAHAMUT_REQUIRE(runEventCalls == 2, "drain should preserve pre-finish and new-generation intents only");
}

TEST_CASE("Map Lua resolver clearVarsWithPrefix hides persisted and pending vars and keeps unrelated ones", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession session = MakeSession();
    session.character->vars.push_back({ "PrefixPersisted", 11, 0 });
    session.character->vars.push_back({ "UnrelatedPersisted", 55, 0 });
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaDispatchContext               context{
        session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt
    };
    bahamut::map::MapLuaHandleResolver                resolver(std::move(context));
    const bahamut::lua::LuaEntityKey                  player{ session.character->id };
    const std::array<bahamut::lua::LuaHandleValue, 2> setArgs = {
        bahamut::lua::LuaHandleValue("PrefixPending"), bahamut::lua::LuaHandleValue(9.0)
    };
    const std::array<bahamut::lua::LuaHandleValue, 1> clearArgs = {
        bahamut::lua::LuaHandleValue("Prefix")
    };
    static_cast<void>(resolver.CallEntityMethod(player, "setCharVar", setArgs));
    static_cast<void>(resolver.CallEntityMethod(player, "clearVarsWithPrefix", clearArgs));
    const std::array<bahamut::lua::LuaHandleValue, 1> persistedName = {
        bahamut::lua::LuaHandleValue("PrefixPersisted")
    };
    const std::array<bahamut::lua::LuaHandleValue, 1> pendingName = {
        bahamut::lua::LuaHandleValue("PrefixPending")
    };
    const std::array<bahamut::lua::LuaHandleValue, 1> unrelatedName = {
        bahamut::lua::LuaHandleValue("UnrelatedPersisted")
    };
    const auto                                        persisted   = resolver.CallEntityMethod(player, "getCharVar", persistedName);
    const auto                                        pending     = resolver.CallEntityMethod(player, "getCharVar", pendingName);
    const auto                                        unrelated   = resolver.CallEntityMethod(player, "getCharVar", unrelatedName);
    const std::array<bahamut::lua::LuaHandleValue, 2> restoreArgs = {
        bahamut::lua::LuaHandleValue("PrefixPersisted"), bahamut::lua::LuaHandleValue(7.0)
    };
    static_cast<void>(resolver.CallEntityMethod(player, "setCharVar", restoreArgs));
    const auto restored = resolver.CallEntityMethod(player, "getCharVar", persistedName);
    BAHAMUT_REQUIRE((persisted.has_value() && std::get<double>(persisted->value) == 0.0), "clearVarsWithPrefix must hide persisted matching vars");
    BAHAMUT_REQUIRE((pending.has_value() && std::get<double>(pending->value) == 0.0), "clearVarsWithPrefix must hide pending matching vars");
    BAHAMUT_REQUIRE((unrelated.has_value() && std::get<double>(unrelated->value) == 55.0), "clearVarsWithPrefix must preserve unrelated vars");
    BAHAMUT_REQUIRE((restored.has_value() && std::get<double>(restored->value) == 7.0), "a write after clearVarsWithPrefix must become visible again");
}

TEST_CASE("Map Lua resolver returns nil for a stale entity lookup and fails a held stale method", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession                          session = MakeSession();
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors  = {
        { 0xA0F00010, "StaleActor", 1000458, "", "" }
    };
    bahamut::map::MapLuaDispatchContext context{
        session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt
    };
    bahamut::map::MapLuaHandleResolver resolver(std::move(context));
    const bahamut::lua::LuaEntityKey   key{ actors.front().actorId };
    const auto                         held = resolver.ResolveEntity(key);
    actors.front().actorId                  = 0xA0F00011;
    BAHAMUT_REQUIRE(held.has_value(), "entity lookup should produce a typed value before operation");
    BAHAMUT_REQUIRE(!resolver.ResolveEntity(key).has_value(), "stale entity lookup must return nil");
    BAHAMUT_REQUIRE(!resolver.CallEntityMethod(key, "getName", {}).has_value(), "held stale entity methods must fail rather than snapshot-fallback");
}

TEST_CASE("Map Lua resolver current target identity uses the source", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession                          session = MakeSession();
    const std::uint32_t                               actorId = 0xA0F00020;
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors  = {
        { actorId, "CatalogActor", 1000458, "", "" }
    };
    bahamut::map::MapLuaCurrentTargetEntry target;
    target.actorId          = actorId;
    target.actorClassId     = 1000999;
    target.zoneId           = session.zoneId;
    target.actorName        = "CurrentTarget";
    target.className        = "Monster";
    target.sourceIdentity   = 17;
    const auto makeResolver = [&](std::uint64_t sourceIdentity, std::uint32_t actorClassId)
    {
        target.sourceIdentity = sourceIdentity;
        target.actorClassId   = actorClassId;
        return bahamut::map::MapLuaHandleResolver(
            bahamut::map::MapLuaDispatchContext{
                session,
                session.zoneId,
                1,
                0,
                std::span<const bahamut::map::MapLuaStaticActorEntry>(actors),
                std::span<const bahamut::map::MapLuaStaticActorEntry>(actors),
                {},
                {},
                target });
    };
    const bahamut::lua::LuaHandleKey key =
        bahamut::lua::LuaHandleKey::Entity({ actorId });
    auto                               first                     = makeResolver(17, 1000999);
    auto                               sameSourceDifferentFields = makeResolver(17, 1001000);
    auto                               second                    = makeResolver(18, 1001000);
    const std::optional<std::uint64_t> firstIdentity             = first.HandleIdentity(key);
    const std::optional<std::uint64_t> sameSourceIdentity =
        sameSourceDifferentFields.HandleIdentity(key);
    const std::optional<std::uint64_t> secondIdentity = second.HandleIdentity(key);
    BAHAMUT_REQUIRE((firstIdentity.has_value() && secondIdentity.has_value() && sameSourceIdentity.has_value() && *firstIdentity != 0 && *firstIdentity == *sameSourceIdentity && *firstIdentity != *secondIdentity), "current-target handles should carry source identity independent of mutable projection fields");
}

TEST_CASE("Map Lua resolver PlayersInWorld identity uses the projection", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession                          session = MakeSession();
    const std::uint32_t                               actorId = 0xA0F00021;
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors  = {
        { actorId, "CatalogActor", 1000458, "", "" }
    };
    std::vector<bahamut::lua::LuaCallbackActorLookupEntry> players(1);
    players.front().actorId         = actorId;
    players.front().actorClassId    = 1000999;
    players.front().zoneId          = session.zoneId;
    players.front().className       = "Player";
    players.front().privateAreaType = 2;
    players.front().privateAreaName = "PrivateArea";
    players.front().sourceIdentity  = 27;
    const bahamut::lua::LuaHandleKey key =
        bahamut::lua::LuaHandleKey::Entity({ actorId });
    const auto identityFor = [&](std::uint32_t actorClassId, std::uint64_t sourceIdentity)
    {
        players.front().actorClassId   = actorClassId;
        players.front().sourceIdentity = sourceIdentity;
        bahamut::map::MapLuaHandleResolver resolver(
            bahamut::map::MapLuaDispatchContext{
                session,
                session.zoneId,
                1,
                0,
                std::span<const bahamut::map::MapLuaStaticActorEntry>(actors),
                std::span<const bahamut::map::MapLuaStaticActorEntry>(actors),
                std::span<const bahamut::lua::LuaCallbackActorLookupEntry>(players),
                {},
                std::nullopt });
        return resolver.HandleIdentity(key);
    };
    const std::optional<std::uint64_t> firstIdentity      = identityFor(1000999, 27);
    const std::optional<std::uint64_t> sameSourceIdentity = identityFor(1001000, 27);
    const std::optional<std::uint64_t> secondIdentity     = identityFor(1001000, 28);
    BAHAMUT_REQUIRE((firstIdentity.has_value() && secondIdentity.has_value() && sameSourceIdentity.has_value() && *firstIdentity != 0 && *firstIdentity == *sameSourceIdentity && *firstIdentity != *secondIdentity), "world-player handles should carry source identity independent of mutable projection fields");
}

TEST_CASE("Map Lua resolver session generation scopes identities", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession first = MakeSession();
    first.registrationGeneration   = 11;
    first.character->RegisterScenarioQuest(first.character->scenarioQuests.front());
    bahamut::map::MapContentAreaState area;
    area.contentAreaId = 77;
    area.isFinished    = false;
    bahamut::map::MapContentActorState actor;
    actor.actorId      = 0xA0F00031;
    actor.actorClassId = 1000458;
    first.RegisterContentArea(area);
    first.RegisterContentActor(actor);
    area.spawnedActors.push_back(actor);
    first.contentAreas.push_back(area);
    first.statusEffects.Add(bahamut::map::StatusEffect{
        bahamut::map::ToEffectId(23129), 5000, 1000, 1, 1, 0 });

    bahamut::map::MapSession second = first;
    second.registrationGeneration   = 12;
    const std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    const auto                                              identity = [&](const bahamut::map::MapSession& session,
                                                                           bahamut::lua::LuaHandleKey      key)
    {
        bahamut::map::MapLuaHandleResolver resolver(
            bahamut::map::MapLuaDispatchContext{
                session,
                session.zoneId,
                1,
                0,
                std::span<const bahamut::map::MapLuaStaticActorEntry>(actors),
                std::span<const bahamut::map::MapLuaStaticActorEntry>(actors),
                {},
                {},
                std::nullopt });
        return resolver.HandleIdentity(key);
    };
    const auto firstPlayer = identity(
        first, bahamut::lua::LuaHandleKey::Entity({ first.character->id }));
    const auto secondPlayer = identity(
        second, bahamut::lua::LuaHandleKey::Entity({ second.character->id }));
    const auto firstQuest = identity(
        first, bahamut::lua::LuaHandleKey::Quest({ first.character->id, 110001 }));
    const auto secondQuest = identity(
        second, bahamut::lua::LuaHandleKey::Quest({ second.character->id, 110001 }));
    const auto firstStatus = identity(
        first, bahamut::lua::LuaHandleKey::Status({ first.character->id, 223129 }));
    const auto secondStatus = identity(
        second, bahamut::lua::LuaHandleKey::Status({ second.character->id, 223129 }));
    const auto firstActor = identity(
        first, bahamut::lua::LuaHandleKey::Entity({ actor.actorId }));
    const auto secondActor = identity(
        second, bahamut::lua::LuaHandleKey::Entity({ actor.actorId }));
    BAHAMUT_REQUIRE((firstPlayer.has_value() && secondPlayer.has_value() && firstQuest.has_value() && secondQuest.has_value() && firstStatus.has_value() && secondStatus.has_value() && firstActor.has_value() && secondActor.has_value() && *firstPlayer != *secondPlayer && *firstQuest != *secondQuest && *firstStatus != *secondStatus && *firstActor != *secondActor), "session registration generation must scope player, quest, status, and content identities");
}

TEST_CASE("Map Lua resolver trade handle identity uses the relation group", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession session             = MakeSession();
    session.activeTradeTransaction               = MakeTradeTransaction();
    const bahamut::lua::LuaHandleKey key         = bahamut::lua::LuaHandleKey::Entity({ 0x200 });
    const auto                       identityFor = [&](std::uint64_t relationGroupId)
    {
        session.activeTradeTransaction->relationGroupId = relationGroupId;
        bahamut::map::MapLuaHandleResolver resolver(
            bahamut::map::MapLuaDispatchContext{
                session, session.zoneId, 1, 0, {}, {}, {}, {}, std::nullopt });
        return resolver.HandleIdentity(key);
    };
    const auto first  = identityFor(0x8000000000000042ULL);
    const auto second = identityFor(0x8000000000000043ULL);
    BAHAMUT_REQUIRE((first.has_value() && second.has_value() && *first != 0 && *first != *second), "trade handles should carry relation-group identity across partner replacement");
}

TEST_CASE("Map Lua resolver quest overlay reads after a write", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession                          session = MakeSession();
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaDispatchContext               context{
        session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt
    };
    bahamut::map::MapLuaHandleResolver                resolver(std::move(context));
    const bahamut::lua::LuaQuestKey                   key{ session.character->id, 110001 };
    const std::array<bahamut::lua::LuaHandleValue, 2> args = {
        bahamut::lua::LuaHandleValue(2.0), bahamut::lua::LuaHandleValue(true)
    };
    static_cast<void>(resolver.CallQuestMethod(key, "setQuestFlag", args));
    const auto value = resolver.CallQuestMethod(
        key, "getQuestFlag", std::span<const bahamut::lua::LuaHandleValue>(args).first(1));
    BAHAMUT_REQUIRE((value.has_value() && std::get<bool>(value->value)), "quest writes must overlay reads within one dispatch");
}

TEST_CASE("Map Lua resolver drops a stale quest intent", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession                          session = MakeSession();
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaDispatchContext               context{
        session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt
    };
    bahamut::map::MapLuaHandleResolver                resolver(std::move(context));
    const bahamut::lua::LuaQuestKey                   key{ session.character->id, 110001 };
    const std::array<bahamut::lua::LuaHandleValue, 2> args = {
        bahamut::lua::LuaHandleValue(1.0), bahamut::lua::LuaHandleValue(true)
    };
    static_cast<void>(resolver.CallQuestMethod(key, "setQuestFlag", args));
    const std::array<bahamut::lua::LuaHandleValue, 1> abandonArgs = {
        bahamut::lua::LuaHandleValue(110001.0)
    };
    static_cast<void>(resolver.CallEntityMethod(
        { session.character->id }, "abandonQuest", abandonArgs));
    const auto heldAfterAbandon  = resolver.CallQuestMethod(key, "getPhase", {});
    const auto callsAfterAbandon = resolver.RecordedCalls();
    const bool keptAbandon       = std::any_of(
        callsAfterAbandon.begin(), callsAfterAbandon.end(), [](const bahamut::lua::LuaCallbackTableRecordedCall& call)
        {
            return call.name == "abandonQuest";
        });
    const bool keptEarlierQuestMutation = std::any_of(
        callsAfterAbandon.begin(), callsAfterAbandon.end(), [](const bahamut::lua::LuaCallbackTableRecordedCall& call)
        {
            return call.name == "setQuestFlag";
        });
    BAHAMUT_REQUIRE((!heldAfterAbandon.has_value() && keptAbandon && keptEarlierQuestMutation), "quest removal should tombstone held handles after preserving earlier intents");

    bahamut::map::MapLuaHandleResolver externalRemovalResolver(
        bahamut::map::MapLuaDispatchContext{
            session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt });
    static_cast<void>(externalRemovalResolver.CallQuestMethod(key, "setQuestFlag", args));
    session.character->scenarioQuests.clear();
    BAHAMUT_REQUIRE(externalRemovalResolver.RecordedCalls().empty(), "stale quest intents must be discarded before conversion");
}

TEST_CASE("Map Lua resolver quest removal and a same-id re-add reset state", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession session = MakeSession();
    session.character->RegisterScenarioQuest(
        session.character->scenarioQuests.front());
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaHandleResolver                resolver(
        bahamut::map::MapLuaDispatchContext{
            session,
            session.zoneId,
            1,
            0,
            std::span<const bahamut::map::MapLuaStaticActorEntry>(actors),
            std::span<const bahamut::map::MapLuaStaticActorEntry>(actors),
            {},
            {},
            std::nullopt });
    const bahamut::lua::LuaQuestKey                   questKey{ session.character->id, 110001 };
    const bahamut::lua::LuaEntityKey                  playerKey{ session.character->id };
    const std::array<bahamut::lua::LuaHandleValue, 1> questArgument = {
        bahamut::lua::LuaHandleValue(110001.0)
    };
    const std::array<bahamut::lua::LuaHandleValue, 1> phaseArgument = {
        bahamut::lua::LuaHandleValue(5.0)
    };
    const std::array<bahamut::lua::LuaHandleValue, 2> flagArguments = {
        bahamut::lua::LuaHandleValue(2.0),
        bahamut::lua::LuaHandleValue(true)
    };
    const auto oldIdentity = resolver.HandleIdentity(
        bahamut::lua::LuaHandleKey::Quest(questKey));
    static_cast<void>(resolver.CallQuestMethod(
        questKey, "nextPhase", phaseArgument));
    static_cast<void>(resolver.CallQuestMethod(
        questKey, "setQuestFlag", flagArguments));
    static_cast<void>(resolver.CallEntityMethod(
        playerKey, "addQuest", questArgument));
    const auto identityAfterDuplicateAdd = resolver.HandleIdentity(
        bahamut::lua::LuaHandleKey::Quest(questKey));
    const auto phaseAfterDuplicateAdd = resolver.CallQuestMethod(
        questKey, "getPhase", {});
    BAHAMUT_REQUIRE((identityAfterDuplicateAdd == oldIdentity && phaseAfterDuplicateAdd.has_value() && std::get<double>(phaseAfterDuplicateAdd->value) == 5.0), "duplicate addQuest must preserve a live quest identity and overlay");
    static_cast<void>(resolver.CallEntityMethod(
        playerKey, "abandonQuest", questArgument));

    const auto removedQuest = resolver.CallEntityMethod(
        playerKey, "getQuest", questArgument);
    const auto removedHasQuest = resolver.CallEntityMethod(
        playerKey, "hasQuest", questArgument);
    const auto heldAfterRemoval = resolver.CallQuestMethod(
        questKey, "getPhase", {});
    BAHAMUT_REQUIRE((removedQuest.has_value() && removedQuest->IsNil() && removedHasQuest.has_value() && !std::get<bool>(removedHasQuest->value) && !heldAfterRemoval.has_value()), "quest removal must tombstone getQuest, hasQuest, and held handles");

    static_cast<void>(resolver.CallEntityMethod(
        playerKey, "addQuest", questArgument));
    const auto freshQuest = resolver.CallEntityMethod(
        playerKey, "getQuest", questArgument);
    const auto freshHasQuest = resolver.CallEntityMethod(
        playerKey, "hasQuest", questArgument);
    const auto freshIdentity = resolver.HandleIdentity(
        bahamut::lua::LuaHandleKey::Quest(questKey));
    const auto freshPhase = resolver.CallQuestMethod(
        questKey, "getPhase", {});
    const auto freshFlags = resolver.CallQuestMethod(
        questKey, "getQuestFlag", std::array<bahamut::lua::LuaHandleValue, 1>{ bahamut::lua::LuaHandleValue(2.0) });
    // This test does not re-check counter reset after the quest is re-added.

    BAHAMUT_REQUIRE((freshQuest.has_value() && !freshQuest->IsNil() && freshHasQuest.has_value() && std::get<bool>(freshHasQuest->value) && oldIdentity.has_value() && freshIdentity.has_value() && *oldIdentity != *freshIdentity && freshPhase.has_value() && std::get<double>(freshPhase->value) == 0.0 && freshFlags.has_value() && !std::get<bool>(freshFlags->value)), "same-id quest re-add must create a fresh zero-state identity");
}

// The overlay's lifecycle clears must shadow persisted CharVars, not just
// erase pending writes: erasure alone un-shadows the stored pre-clear value.
TEST_CASE("Map Lua resolver lifecycle clear shadows persisted vars", "[map][map-lua-runtime-resolver]")
{
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    const auto                                        makeResolver = [&actors](bahamut::map::MapSession& session)
    {
        return bahamut::map::MapLuaHandleResolver(
            bahamut::map::MapLuaDispatchContext{
                session,
                session.zoneId,
                1,
                0,
                std::span<const bahamut::map::MapLuaStaticActorEntry>(actors),
                std::span<const bahamut::map::MapLuaStaticActorEntry>(actors),
                {},
                {},
                std::nullopt });
    };
    const std::array<bahamut::lua::LuaHandleValue, 1> questArgument = {
        bahamut::lua::LuaHandleValue(110001.0)
    };

    bahamut::map::MapSession clearSession = MakeSession();
    clearSession.character->RegisterScenarioQuest(
        clearSession.character->scenarioQuests.front());
    clearSession.character->vars.push_back({ "Quest[110001]Prog", 5, 0 });
    clearSession.character->vars.push_back({ "Quest[110001]Milestone:turnIn", 7, 0 });
    clearSession.character->vars.push_back({ "Quest[110001]Counter0", 4, 0 });
    bahamut::map::MapLuaHandleResolver clearResolver = makeResolver(clearSession);
    const bahamut::lua::LuaQuestKey    clearKey{ clearSession.character->id, 110001 };
    static_cast<void>(clearResolver.CallQuestMethod(clearKey, "clearQuestData", {}));
    const std::array<bahamut::lua::LuaHandleValue, 1> progName = {
        bahamut::lua::LuaHandleValue(std::string("Quest[110001]Prog"))
    };
    const std::array<bahamut::lua::LuaHandleValue, 1> milestoneName = {
        bahamut::lua::LuaHandleValue(std::string("Quest[110001]Milestone:turnIn"))
    };
    const std::array<bahamut::lua::LuaHandleValue, 1> counterIndex = {
        bahamut::lua::LuaHandleValue(0.0)
    };
    const auto clearedProg =
        clearResolver.CallQuestMethod(clearKey, "getCharVar", progName);
    const auto clearedMilestone =
        clearResolver.CallQuestMethod(clearKey, "getCharVar", milestoneName);
    const auto clearedCounter =
        clearResolver.CallQuestMethod(clearKey, "getCounter", counterIndex);
    BAHAMUT_REQUIRE((clearedProg.has_value() && std::get<double>(clearedProg->value) == 0.0 && clearedMilestone.has_value() && std::get<double>(clearedMilestone->value) == 0.0 && clearedCounter.has_value() && std::get<double>(clearedCounter->value) == 0.0), "same-frame reads after clearQuestData must not see persisted vars");

    bahamut::map::MapSession abandonSession = MakeSession();
    abandonSession.character->RegisterScenarioQuest(
        abandonSession.character->scenarioQuests.front());
    abandonSession.character->vars.push_back(
        { "Quest[110001]Milestone:turnIn", 7, 0 });
    bahamut::map::MapLuaHandleResolver abandonResolver = makeResolver(abandonSession);
    const bahamut::lua::LuaQuestKey    abandonKey{ abandonSession.character->id, 110001 };
    const bahamut::lua::LuaEntityKey   abandonPlayerKey{ abandonSession.character->id };
    static_cast<void>(abandonResolver.CallEntityMethod(
        abandonPlayerKey, "abandonQuest", questArgument));
    static_cast<void>(abandonResolver.CallEntityMethod(
        abandonPlayerKey, "addQuest", questArgument));
    const auto readdedMilestone =
        abandonResolver.CallQuestMethod(abandonKey, "getCharVar", milestoneName);
    BAHAMUT_REQUIRE((readdedMilestone.has_value() && std::get<double>(readdedMilestone->value) == 0.0), "a same-frame abandon and re-add must not read persisted quest vars");
}

// A transition after a clear in the same call previews against the quest as
// the clear leaves it: the persisted Prog and milestone marker read as absent,
// as they do once the clear has applied.
TEST_CASE("Map Lua resolver transition after clear ignores persisted prog and marker", "[map][map-lua-runtime-resolver]")
{
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    const auto                                        transitionAfterClear = [&actors](double progFrom)
    {
        bahamut::map::MapSession session = MakeSession();
        session.character->RegisterScenarioQuest(session.character->scenarioQuests.front());
        session.character->vars.push_back({ "Quest[110001]Prog", 7, 0 });
        session.character->vars.push_back({ "Quest[110001]Milestone:test:milestone", 1, 0 });
        bahamut::map::MapLuaHandleResolver resolver(
            bahamut::map::MapLuaDispatchContext{
                session,
                session.zoneId,
                1,
                0,
                std::span<const bahamut::map::MapLuaStaticActorEntry>(actors),
                std::span<const bahamut::map::MapLuaStaticActorEntry>(actors),
                {},
                {},
                std::nullopt });
        const bahamut::lua::LuaQuestKey key{ session.character->id, 110001 };
        static_cast<void>(resolver.CallQuestMethod(key, "clearQuestData", {}));
        const std::array<bahamut::lua::LuaHandleValue, 1> specification = {
            bahamut::lua::LuaHandleValue::Table(
                { { "milestone", bahamut::lua::LuaHandleValue("test:milestone") },
                  { "cause", bahamut::lua::LuaHandleValue("immediate") },
                  { "prog", bahamut::lua::LuaHandleValue::Table({ { "from", bahamut::lua::LuaHandleValue(progFrom) }, { "to", bahamut::lua::LuaHandleValue(3.0) } }) } })
        };
        const auto result = resolver.CallQuestMethod(key, "transition", specification);
        const auto prog   = resolver.CallQuestMethod(
            key, "getCharVar", std::array<bahamut::lua::LuaHandleValue, 1>{ bahamut::lua::LuaHandleValue(std::string("Quest[110001]Prog")) });
        const std::string* text = result.has_value() ? std::get_if<std::string>(&result->value) : nullptr;
        return std::make_pair(text == nullptr ? std::string() : *text,
                              prog.has_value() ? std::get<double>(prog->value) : -1.0);
    };

    const auto fromZero = transitionAfterClear(0.0);
    BAHAMUT_REQUIRE((fromZero.first == "applied" && fromZero.second == 3.0), "a transition after a clear must not see the persisted milestone marker or Prog");
    const auto fromPersisted = transitionAfterClear(7.0);
    BAHAMUT_REQUIRE((fromPersisted.first == "preconditionFailed" && fromPersisted.second == 0.0), "a transition after a clear must compare prog.from against the cleared Prog");
}

TEST_CASE("Map Lua resolver transition reads pending marker writes", "[map][map-lua-runtime-resolver]")
{
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    const auto                                        transitionAfterWrite = [&actors](bool clearFirst, double marker)
    {
        bahamut::map::MapSession session = MakeSession();
        session.character->RegisterScenarioQuest(session.character->scenarioQuests.front());
        session.character->vars.push_back({ "Quest[110001]Milestone:test:milestone", 1, 0 });
        bahamut::map::MapLuaHandleResolver resolver(
            bahamut::map::MapLuaDispatchContext{
                session,
                session.zoneId,
                1,
                0,
                std::span<const bahamut::map::MapLuaStaticActorEntry>(actors),
                std::span<const bahamut::map::MapLuaStaticActorEntry>(actors),
                {},
                {},
                std::nullopt });
        const bahamut::lua::LuaQuestKey key{ session.character->id, 110001 };
        if (clearFirst)
        {
            static_cast<void>(resolver.CallQuestMethod(key, "clearQuestData", {}));
        }
        const std::array<bahamut::lua::LuaHandleValue, 2> write = {
            bahamut::lua::LuaHandleValue("Quest[110001]Milestone:test:milestone"), bahamut::lua::LuaHandleValue(marker)
        };
        static_cast<void>(resolver.CallEntityMethod(bahamut::lua::LuaEntityKey{ session.character->id }, "setCharVar", write));
        const std::array<bahamut::lua::LuaHandleValue, 1> specification = {
            bahamut::lua::LuaHandleValue::Table(
                { { "milestone", bahamut::lua::LuaHandleValue("test:milestone") },
                  { "cause", bahamut::lua::LuaHandleValue("immediate") },
                  { "prog", bahamut::lua::LuaHandleValue::Table({ { "from", bahamut::lua::LuaHandleValue(0.0) }, { "to", bahamut::lua::LuaHandleValue(3.0) } }) } })
        };
        const auto         result = resolver.CallQuestMethod(key, "transition", specification);
        const std::string* text   = result.has_value() ? std::get_if<std::string>(&result->value) : nullptr;
        return text == nullptr ? std::string() : *text;
    };

    BAHAMUT_REQUIRE(transitionAfterWrite(false, 0.0) == "applied", "a pending zero clears the persisted marker for the preview");
    BAHAMUT_REQUIRE(transitionAfterWrite(true, 1.0) == "alreadyApplied", "a marker written after a clear is set again");
}

TEST_CASE("Lua host runtime quest removal and a same-id re-add continue the handler", "[map][map-lua-runtime-resolver]")
{
    bahamut::tests::harness::ProcessTempDirectory scriptsDirectory("map_lua_runtime_tests", "TestLuaHostRuntimeQuestRemovalAndSameIdReAddContinuesHandler");
    const auto&                                   scriptsRoot = scriptsDirectory.Path();
    std::error_code                               errorCode;
    std::filesystem::create_directories(scriptsRoot / "globals", errorCode);
    BAHAMUT_REQUIRE(!errorCode, "quest re-add fixture should create its script directory");

    {
        std::ofstream script(scriptsRoot / "globals" / "player.lua");
        script << R"LUA(
function onLogin(player)
    local held = player:getQuest(110001)
    held:nextPhase(5)
    held:setQuestFlag(2, true)
    held:setCounter(0, 7)

    player:abandonQuest(110001)
    local removed = player:getQuest(110001)
    _G.QUEST_REMOVED_NIL = removed == nil and 1 or 0
    _G.QUEST_REMOVED_HAS = player:hasQuest(110001) and 1 or 0
    if removed ~= nil then
        removed:getPhase()
    end

    player:addQuest(110001)
    local fresh = player:getQuest(110001)
    _G.QUEST_FRESH_PHASE = fresh:getPhase()
    _G.QUEST_FRESH_FLAGS = fresh:getQuestFlag(2) and 1 or 0
    _G.QUEST_FRESH_COUNTER = fresh:getCounter(0)
    local heldOk = pcall(function()
        return held:getPhase()
    end)
    _G.QUEST_OLD_HANDLE_STALE = heldOk and 0 or 1
    player:endEvent()
end
)LUA";
        BAHAMUT_REQUIRE(script.good(), "quest re-add fixture should write its player script");
    }

    bahamut::lua::LuaHost           host(scriptsRoot);
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession session = MakeSession();
    session.character->RegisterScenarioQuest(
        session.character->scenarioQuests.front());
    const bahamut::map::MapLuaRuntimeStatus status = runtime.CallPlayerHook(
        bahamut::map::MapLuaHookKind::OnLogin,
        session,
        session.zoneId,
        "sea0Field01");

    const std::optional<double> removedNil =
        host.GetGlobalNumber("QUEST_REMOVED_NIL");
    const std::optional<double> removedHas =
        host.GetGlobalNumber("QUEST_REMOVED_HAS");
    const std::optional<double> freshPhase =
        host.GetGlobalNumber("QUEST_FRESH_PHASE");
    const std::optional<double> freshFlags =
        host.GetGlobalNumber("QUEST_FRESH_FLAGS");
    const std::optional<double> freshCounter =
        host.GetGlobalNumber("QUEST_FRESH_COUNTER");
    const std::optional<double> oldHandleStale =
        host.GetGlobalNumber("QUEST_OLD_HANDLE_STALE");
    const bool reachedEndEvent = std::any_of(
        status.runtimeActions.begin(),
        status.runtimeActions.end(),
        [](const bahamut::map::MapLuaRuntimeAction& action)
        {
            return action.kind == bahamut::map::MapLuaRuntimeActionKind::EndEvent;
        });
    BAHAMUT_REQUIRE((status.Succeeded() && status.executed), "quest removal and re-add handler should complete without a raw nil error");
    BAHAMUT_REQUIRE((removedNil.has_value() && *removedNil == 1.0), "Lua getQuest should observe the removal tombstone");
    BAHAMUT_REQUIRE((removedHas.has_value() && *removedHas == 0.0), "Lua hasQuest should observe the removal tombstone");
    BAHAMUT_REQUIRE((freshPhase.has_value() && *freshPhase == 0.0 && freshFlags.has_value() && *freshFlags == 0.0 && freshCounter.has_value() && *freshCounter == 0.0), "Lua same-id quest re-add should expose fresh zero state");
    BAHAMUT_REQUIRE((oldHandleStale.has_value() && *oldHandleStale == 1.0), "Lua held quest handle should reject the same-id replacement");
    BAHAMUT_REQUIRE(reachedEndEvent, "quest removal and re-add handler should still reach endEvent");
    BAHAMUT_REQUIRE(!errorCode, "quest re-add fixture should clean up its script directory");
}

TEST_CASE("Map Lua resolver AddQuest lookup overlays reads", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession session = MakeSession();
    const std::uint64_t      expectedRegistrationGeneration =
        session.character->nextScenarioQuestRegistrationGeneration;
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors = {
        { 110005, "Etc5g0", 1000458, "", "" }
    };
    bahamut::map::MapLuaDispatchContext context{
        session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt
    };
    bahamut::map::MapLuaHandleResolver                resolver(std::move(context));
    const std::array<bahamut::lua::LuaHandleValue, 1> addArgs = {
        bahamut::lua::LuaHandleValue("Etc5g0")
    };
    static_cast<void>(resolver.CallEntityMethod(
        { session.character->id }, "addQuest", addArgs));
    const auto quest = resolver.CallEntityMethod(
        { session.character->id }, "getQuest", addArgs);
    const auto identity = resolver.HandleIdentity(
        bahamut::lua::LuaHandleKey::Quest({ session.character->id, 110005 }));
    constexpr std::uint64_t kQuestDomain = 0x5155455354524547ULL;
    const std::uint64_t     expectedSessionGeneration =
        session.registrationGeneration != 0 ? session.registrationGeneration : session.sessionId;
    const std::uint64_t expectedIdentity =
        (expectedSessionGeneration ^ kQuestDomain) * 1099511628211ULL ^
        expectedRegistrationGeneration;
    BAHAMUT_REQUIRE((quest.has_value() && std::get<bahamut::lua::LuaHandleReference>(quest->value).key.kind == bahamut::lua::LuaHandleKind::Quest && std::get<bahamut::lua::LuaHandleReference>(quest->value).key.quest.questId == 110005 && identity.has_value() && *identity == expectedIdentity), "RecordCallAndAddQuestLookup must expose a typed pending quest lookup");
}

TEST_CASE("Map Lua resolver refuses addQuest when the journal is full", "[map][map-lua-runtime-resolver]")
{
    using namespace bahamut::map;
    auto                                                      session = MakeSession();
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(*session.character);
    auto                                                      zones = MakeZoneRegistry();
    bahamut::lua::LuaHost                                     host(ProjectScriptsRoot());
    LuaHostMapRuntime                                         lua(host);
    SeededMapRuntime                                          runtime(zones, lua);
    REQUIRE(runtime.ProcessSessionBegin({ session.sessionId, true }).Succeeded());

    // With the quest MakeSession holds, this leaves one free slot.
    for (std::uint32_t questId = 110002; questId <= 110015; ++questId)
    {
        session.character->scenarioQuests.push_back({ 0, questId, "{}", 0, 0 });
    }
    const auto makeResolver = [&]()
    {
        MapLuaDispatchContext context{ session };
        context.sessions = &runtime.Sessions();
        return MapLuaHandleResolver(std::move(context));
    };
    const bahamut::lua::LuaEntityKey playerKey{ session.character->id };
    const auto                       quest = [](double questId)
    {
        return std::array<bahamut::lua::LuaHandleValue, 1>{ bahamut::lua::LuaHandleValue(questId) };
    };
    const auto refused = [](const std::optional<bahamut::lua::LuaHandleValue>& result)
    {
        return result.has_value() && std::holds_alternative<bool>(result->value) && !std::get<bool>(result->value);
    };

    {
        const auto resolver = makeResolver();
        REQUIRE_FALSE(refused(resolver.CallEntityMethod(playerKey, "addQuest", quest(110100.0))));
        const std::size_t recorded = resolver.RecordedCalls().size();
        REQUIRE(refused(resolver.CallEntityMethod(playerKey, "addQuest", quest(110101.0))));
        const auto pending = resolver.CallEntityMethod(playerKey, "getQuest", quest(110101.0));
        const auto held    = resolver.CallEntityMethod(playerKey, "hasQuest", quest(110101.0));
        REQUIRE((pending.has_value() && pending->IsNil()));
        REQUIRE((held.has_value() && !std::get<bool>(held->value)));
        REQUIRE(resolver.RecordedCalls().size() == recorded + 1);
    }

    session.character->scenarioQuests.push_back({ 0, 110016, "{}", 0, 0 });
    for (const std::string_view removal : { "completeQuest", "abandonQuest" })
    {
        const auto resolver = makeResolver();
        static_cast<void>(resolver.CallEntityMethod(playerKey, removal, quest(110001.0)));
        REQUIRE_FALSE(refused(resolver.CallEntityMethod(playerKey, "addQuest", quest(110100.0))));
        const auto added = resolver.CallEntityMethod(playerKey, "getQuest", quest(110100.0));
        REQUIRE((added.has_value() && !added->IsNil()));
    }

    session.character->vars.push_back({ "Quest[111802]Prog", 4, 0 });
    const auto                                        resolver = makeResolver();
    const std::array<bahamut::lua::LuaHandleValue, 2> coupled  = {
        bahamut::lua::LuaHandleValue(111802.0),
        bahamut::lua::LuaHandleValue::Table({ { "recruitCompany", bahamut::lua::LuaHandleValue(3.0) } })
    };
    REQUIRE(refused(resolver.CallEntityMethod(playerKey, "addQuest", coupled)));
    const std::array<bahamut::lua::LuaHandleValue, 1> var  = { bahamut::lua::LuaHandleValue("Quest[111802]Prog") };
    const auto                                        kept = resolver.CallEntityMethod(playerKey, "getCharVar", var);
    REQUIRE((kept.has_value() && std::get<double>(kept->value) == 4.0));
}

TEST_CASE("Map Lua resolver drops a stale actor intent", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession                          session = MakeSession();
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors  = {
        { 0xA0F00010, "IntentActor", 1000458, "", "" }
    };
    bahamut::map::MapLuaDispatchContext context{
        session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt
    };
    bahamut::map::MapLuaHandleResolver                resolver(std::move(context));
    const bahamut::lua::LuaEntityKey                  key{ actors.front().actorId };
    const std::array<bahamut::lua::LuaHandleValue, 1> args = {
        bahamut::lua::LuaHandleValue(2.0)
    };
    static_cast<void>(resolver.CallEntityMethod(key, "setQuestGraphic", args));
    actors.front().actorId = 0xA0F00011;
    BAHAMUT_REQUIRE(resolver.RecordedCalls().empty(), "stale actor intents must be discarded before conversion");

    actors.front() = { 0xA0F00010, "IntentActor", 1000458, "", "" };
    bahamut::map::MapLuaHandleResolver reusedIdResolver(
        bahamut::map::MapLuaDispatchContext{
            session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt });
    static_cast<void>(reusedIdResolver.CallEntityMethod(key, "setQuestGraphic", args));
    actors.front().actorClassId = 1000459;
    actors.front().classPath    = "replacement";
    BAHAMUT_REQUIRE(reusedIdResolver.RecordedCalls().empty(), "same-id replacement actors must reject intents for the old identity");
}

TEST_CASE("Map Lua resolver fresh yield re-resolves all handle kinds", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession                          session = MakeSession();
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaDispatchContext               context{
        session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt
    };
    bahamut::map::MapLuaHandleResolver resolver(std::move(context));
    session.character->playTime                            = 2000;
    session.character->scenarioQuests.front().currentPhase = 7;
    bahamut::map::StatusEffect statusEffect;
    statusEffect.id         = bahamut::map::ToEffectId(23129);
    statusEffect.durationMs = 77;
    session.statusEffects.Add(statusEffect);
    const auto player = resolver.CallEntityMethod(
        { session.character->id }, "getPlaytime", {});
    const auto quest = resolver.CallQuestMethod(
        { session.character->id, 110001 }, "getPhase", {});
    const auto status = resolver.CallStatusMethod(
        { session.character->id, 223129 }, "getDuration", {});
    static_cast<void>(session.statusEffects.Remove(bahamut::map::ToEffectId(23129)));
    const auto persistedStatus = resolver.CallStatusMethod(
        { session.character->id, 223129 }, "getDuration", {});
    const auto missingStatus = resolver.ResolveStatus(
        { session.character->id, 223141 });
    BAHAMUT_REQUIRE((player.has_value() && std::get<double>(player->value) == 2000.0), "yield resume must refresh player handles");
    BAHAMUT_REQUIRE((quest.has_value() && std::get<double>(quest->value) == 7.0), "yield resume must refresh quest handles");
    BAHAMUT_REQUIRE(resolver.ResolveZone({ session.zoneId, 1 }).has_value(), "yield resume must retain the active zone handle");
    BAHAMUT_REQUIRE((status.has_value() && std::get<double>(status->value) == 77.0), "yield resume must refresh status handles");
    BAHAMUT_REQUIRE((persistedStatus.has_value() && std::get<double>(persistedStatus->value) == 30.0), "status handles must fall back to the character status rows");
    BAHAMUT_REQUIRE(!missingStatus.has_value(), "missing status lookups must return nil rather than stale handles");
}

TEST_CASE("Map runtime fresh yield re-resolves held handle kinds", "[map][map-lua-runtime-resolver]")
{
    bahamut::lua::LuaHost           host(HandleFreshnessScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession session = MakeSession();
    // A live status: the script reads it through getStatusEffect.
    const auto nowMillis = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch())
            .count());

    bahamut::map::StatusEffect statusEffect;
    statusEffect.id             = bahamut::map::ToEffectId(23129);
    statusEffect.appliedAt      = nowMillis;
    statusEffect.durationMs     = 600000;
    statusEffect.magnitude      = 1;
    statusEffect.tier           = 1;
    statusEffect.tickIntervalMs = 0;
    statusEffect.extra          = 0;
    session.statusEffects.Add(statusEffect);

    const bahamut::map::MapLuaRuntimeStatus first = runtime.CallPlayerHook(
        bahamut::map::MapLuaHookKind::OnLogin, session, 23001, "sea0Field01");
    BAHAMUT_REQUIRE((first.Succeeded() && first.eventCoroutineId != 0 && first.eventCoroutineWaitKind.has_value() && *first.eventCoroutineWaitKind == bahamut::map::MapCoroutineWaitKind::Signal && first.eventCoroutineSignalName == "handleFreshness"), "map runtime freshness hook should park on its first signal");

    session.character->playTime                            = 4321;
    session.character->scenarioQuests.front().currentPhase = 7;
    std::vector<bahamut::map::CharacterStatusEffect> refreshedStatuses =
        session.statusEffects.SerializeForPersistence();
    refreshedStatuses.front().duration = 77;
    session.statusEffects.LoadFromPersistence(refreshedStatuses, nowMillis);

    const bahamut::map::MapLuaRuntimeStatus second = runtime.ResumeEventCoroutine(
        session,
        23001,
        "sea0Field01",
        first.eventCoroutineId,
        std::span<const bahamut::map::MapLuaRuntimeActionArgument>{});
    BAHAMUT_REQUIRE((second.Succeeded() && second.eventCoroutineId != 0 && second.eventCoroutineWaitKind.has_value() && *second.eventCoroutineWaitKind == bahamut::map::MapCoroutineWaitKind::Signal && second.eventCoroutineSignalName == "handleFreshnessRemove"), "map runtime freshness hook should observe operations before its second signal");

    session.character->scenarioQuests.clear();
    static_cast<void>(session.statusEffects.Remove(bahamut::map::ToEffectId(23129)));
    session.character->statusEffects.erase(
        std::remove_if(
            session.character->statusEffects.begin(),
            session.character->statusEffects.end(),
            [](const bahamut::map::CharacterStatusEffect& row)
            {
                return row.statusId == 223129;
            }),
        session.character->statusEffects.end());

    const bahamut::map::MapLuaRuntimeStatus finished = runtime.ResumeEventCoroutine(
        session,
        23001,
        "sea0Field01",
        second.eventCoroutineId,
        std::span<const bahamut::map::MapLuaRuntimeActionArgument>{});
    const std::optional<double> initial     = host.GetGlobalNumber("FRESHNESS_INITIAL");
    const std::optional<double> playtime    = host.GetGlobalNumber("FRESHNESS_PLAYTIME");
    const std::optional<double> phase       = host.GetGlobalNumber("FRESHNESS_PHASE");
    const std::optional<double> zone        = host.GetGlobalNumber("FRESHNESS_ZONE");
    const std::optional<double> duration    = host.GetGlobalNumber("FRESHNESS_STATUS_DURATION");
    const std::optional<double> questStale  = host.GetGlobalNumber("FRESHNESS_QUEST_STALE");
    const std::optional<double> statusStale = host.GetGlobalNumber("FRESHNESS_STATUS_STALE");
    const std::optional<double> playtimeAfterRemove =
        host.GetGlobalNumber("FRESHNESS_PLAYTIME_AFTER_REMOVE");
    const std::optional<double> zoneAfterRemove =
        host.GetGlobalNumber("FRESHNESS_ZONE_AFTER_REMOVE");

    BAHAMUT_REQUIRE((finished.Succeeded() && finished.executed && finished.eventCoroutineId == 0), "map runtime freshness hook should complete after stale handles are probed");
    BAHAMUT_REQUIRE((initial.has_value() && *initial == 1.0), "map runtime freshness hook should retain initial typed handles");
    BAHAMUT_REQUIRE((playtime.has_value() && *playtime == 4321.0), "map runtime freshness hook should refresh the held player handle");
    BAHAMUT_REQUIRE((phase.has_value() && *phase == 7.0), "map runtime freshness hook should refresh the held quest handle");
    BAHAMUT_REQUIRE((zone.has_value() && *zone == 23001.0), "map runtime freshness hook should refresh the held zone handle");
    BAHAMUT_REQUIRE((duration.has_value() && *duration == 77000.0), "map runtime freshness hook should refresh the held status handle");
    BAHAMUT_REQUIRE((questStale.has_value() && *questStale == 1.0), "map runtime freshness hook should reject a removed quest handle");
    BAHAMUT_REQUIRE((statusStale.has_value() && *statusStale == 1.0), "map runtime freshness hook should reject a removed status handle");
    BAHAMUT_REQUIRE((playtimeAfterRemove.has_value() && *playtimeAfterRemove == 4321.0), "map runtime freshness hook should retain player access after removals");
    BAHAMUT_REQUIRE((zoneAfterRemove.has_value() && *zoneAfterRemove == 23001.0), "map runtime freshness hook should retain zone access after removals");
}

TEST_CASE("Map runtime replaces the resolver across a yield", "[map][map-lua-runtime-resolver]")
{
    const std::uint32_t questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110005U;
    const std::vector<bahamut::map::MapLuaStaticActorEntry> staticActors = {
        { questActorId, "Etc5g0", 0, "", "" }
    };
    bahamut::lua::LuaHost           host(HandleReplacementScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host, staticActors);

    bahamut::map::MapSession session = MakeSession();

    const bahamut::map::MapLuaRuntimeStatus first = runtime.CallPlayerHook(
        bahamut::map::MapLuaHookKind::OnLogin, session, 23001, "sea0Field01");
    BAHAMUT_REQUIRE((first.Succeeded() && first.eventCoroutineId != 0 && first.eventCoroutineWaitKind.has_value() && *first.eventCoroutineWaitKind == bahamut::map::MapCoroutineWaitKind::Signal && first.eventCoroutineSignalName == "resolverReplacement"), "resolver replacement fixture should park on its first signal");

    const std::optional<double> initial = host.GetGlobalNumber("REPLACEMENT_INITIAL");
    session.character->scenarioQuests.erase(
        std::remove_if(
            session.character->scenarioQuests.begin(),
            session.character->scenarioQuests.end(),
            [](const bahamut::map::CharacterScenarioQuest& quest)
            {
                return quest.questId == 110005;
            }),
        session.character->scenarioQuests.end());

    const bahamut::map::MapLuaRuntimeStatus resumed = runtime.ResumeEventCoroutine(
        session,
        23001,
        "sea0Field01",
        first.eventCoroutineId,
        std::span<const bahamut::map::MapLuaRuntimeActionArgument>{});
    const std::optional<double> stale = host.GetGlobalNumber("REPLACEMENT_STALE");

    BAHAMUT_REQUIRE((initial.has_value() && *initial == 1.0), "resolver replacement fixture should resolve its pending quest before yield");
    BAHAMUT_REQUIRE((resumed.Succeeded() && resumed.executed && resumed.eventCoroutineId == 0), "resolver replacement fixture should finish after resume");
    BAHAMUT_REQUIRE((stale.has_value() && *stale == 1.0), "resume must reject a held quest from the prior resolver dispatch");
}

TEST_CASE("Map runtime resume event coroutine rejects an owner mismatch", "[map][map-lua-runtime-resolver]")
{
    const std::uint32_t questActorId =
        bahamut::map::kCharacterScenarioQuestPrefix | 110005U;
    const std::vector<bahamut::map::MapLuaStaticActorEntry> staticActors = {
        { questActorId, "Etc5g0", 0, "", "" }
    };
    bahamut::lua::LuaHost           host(HandleReplacementScriptsRoot());
    bahamut::map::LuaHostMapRuntime runtime(host, staticActors);

    bahamut::map::MapSession session = MakeSession();

    const bahamut::map::MapLuaRuntimeStatus first = runtime.CallPlayerHook(
        bahamut::map::MapLuaHookKind::OnLogin, session, 23001, "sea0Field01");
    BAHAMUT_REQUIRE((first.Succeeded() && first.eventCoroutineId != 0), "owner mismatch fixture should retain a coroutine");

    session.sessionId += 1;
    const bahamut::map::MapLuaRuntimeStatus resumed = runtime.ResumeEventCoroutine(
        session,
        23001,
        "sea0Field01",
        first.eventCoroutineId,
        std::span<const bahamut::map::MapLuaRuntimeActionArgument>{});
    const std::optional<double> stale = host.GetGlobalNumber("REPLACEMENT_STALE");

    BAHAMUT_REQUIRE((!resumed.Succeeded() && resumed.error == bahamut::map::MapLuaRuntimeError::HookFailed), "resume must reject a coroutine owned by another session");
    BAHAMUT_REQUIRE((!stale.has_value() && host.HasCoroutine(first.eventCoroutineId)), "owner mismatch must reject before Lua execution or coroutine release");
}

TEST_CASE("Map runtime releases a non-event yielded coroutine", "[map][map-lua-runtime-resolver]")
{
    bahamut::tests::harness::ProcessTempDirectory scriptsDirectory("map_lua_runtime_tests", "TestMapRuntimeReleasesNonEventYieldedCoroutine");
    const auto&                                   scriptsRoot = scriptsDirectory.Path();
    std::error_code                               errorCode;
    std::filesystem::create_directories(scriptsRoot / "effects", errorCode);
    BAHAMUT_REQUIRE(!errorCode, "non-event wait fixture should create its script directory");

    {
        std::ofstream effectScript(scriptsRoot / "effects" / "regen.lua");
        effectScript << R"LUA(
function onEffectTick(player, effect)
    coroutine.yield("_WAIT_SIGNAL", "unsupportedEffectWait")
end
)LUA";
        BAHAMUT_REQUIRE(effectScript.good(), "non-event wait fixture should write its effect script");
    }

    bahamut::map::MapSession fixtureSession = MakeSession();
    bahamut::test::TestChar  characterFixture =
        bahamut::test::TestChar::Create(*fixtureSession.character);
    bahamut::map::ZoneRegistry      zoneRegistry = MakeZoneRegistry();
    bahamut::lua::LuaHost           host(scriptsRoot);
    bahamut::map::LuaHostMapRuntime luaRuntime(host);
    luaRuntime.SetMobSpawnPoints(ProductionMobSpawnPoints());
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    runtime.SetMobSpawnPoints(ProductionMobSpawnPoints());

    const bahamut::map::MapRuntimeResult beginResult =
        runtime.ProcessSessionBegin({ fixtureSession.sessionId, true });
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(fixtureSession.sessionId);
    BAHAMUT_REQUIRE((beginResult.Succeeded() && session != nullptr && session->character.has_value()), "non-event wait fixture should prime its map session");

    bahamut::map::StatusEffect effect;
    effect.id             = bahamut::map::ToEffectId(23180);
    effect.durationMs     = 0;
    effect.tickIntervalMs = 1;
    effect.lastTickAt     = 0;
    session->statusEffects.Add(effect);
    const bahamut::map::MapStatusTickResult tickResult =
        runtime.TickStatusEffectsAt(fixtureSession.sessionId, 1);

    bool retainedCoroutine = false;
    for (std::uint64_t coroutineId = 1; coroutineId <= 8; ++coroutineId)
    {
        retainedCoroutine |= host.HasCoroutine(coroutineId);
    }
    BAHAMUT_REQUIRE(tickResult.Succeeded(), "non-event yielded effect should not fail its status tick");
    BAHAMUT_REQUIRE(!retainedCoroutine, "non-event yielded effect should release its coroutine after applying actions");
    BAHAMUT_REQUIRE(!errorCode, "non-event wait fixture should clean up its script directory");
}

TEST_CASE("Map Lua resolver equivalent content area creates reuse generated ids", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession                          session = MakeSession();
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaDispatchContext               context{
        session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt
    };
    bahamut::map::MapLuaHandleResolver                resolver(std::move(context));
    const bahamut::lua::LuaZoneKey                    zone{ session.zoneId, 1 };
    const std::array<bahamut::lua::LuaHandleValue, 3> equivalentArguments = {
        bahamut::lua::LuaHandleValue("Court"),
        bahamut::lua::LuaHandleValue("SimpleContent30079"),
        bahamut::lua::LuaHandleValue(0.0),
    };
    const std::array<bahamut::lua::LuaHandleValue, 3> distinctArguments = {
        bahamut::lua::LuaHandleValue("Other"),
        bahamut::lua::LuaHandleValue("SimpleContent30079"),
        bahamut::lua::LuaHandleValue(0.0),
    };
    const auto first      = resolver.CallZoneMethod(zone, "createContentArea", equivalentArguments);
    const auto equivalent = resolver.CallZoneMethod(
        zone, "createContentArea", equivalentArguments);
    const auto distinct      = resolver.CallZoneMethod(zone, "createContentArea", distinctArguments);
    const auto contentAreaId = [](const std::optional<bahamut::lua::LuaHandleValue>& value)
        -> std::optional<std::uint32_t>
    {
        if (!value.has_value())
        {
            return std::nullopt;
        }
        const auto* reference =
            std::get_if<bahamut::lua::LuaHandleReference>(&value->value);
        if (reference == nullptr || reference->key.kind != bahamut::lua::LuaHandleKind::Entity)
        {
            return std::nullopt;
        }
        return bahamut::map::MakeMapLuaContentAreaHandleActorId(0) ==
                       reference->key.entity.actorId
                   ? 0U
                   : static_cast<std::uint32_t>(
                         reference->key.entity.actorId & 0x0fffffffU);
    };
    const std::optional<std::uint32_t> firstId      = contentAreaId(first);
    const std::optional<std::uint32_t> equivalentId = contentAreaId(equivalent);
    const std::optional<std::uint32_t> distinctId   = contentAreaId(distinct);
    const auto                         calls        = resolver.RecordedCalls();

    BAHAMUT_REQUIRE((firstId.has_value() && equivalentId.has_value() && distinctId.has_value()), "content-area create should return typed handles");
    BAHAMUT_REQUIRE(*firstId == *equivalentId, "equivalent content-area creates should reuse their generated id");
    BAHAMUT_REQUIRE(*distinctId != *firstId, "different content-area create arguments should allocate a distinct id");
    BAHAMUT_REQUIRE((calls.size() == 3 && calls[0].name == "createContentArea" && calls[0].arguments.size() == 4 && calls[0].arguments[0].type == bahamut::lua::LuaCallbackArgumentType::ActorId), "content-area create should record its generated director as an ActorId");
}

TEST_CASE("Map Lua resolver generated content identities refresh on re-registration", "[map][map-lua-runtime-resolver]")
{
    bahamut::map::MapSession session = MakeSession();
    session.nextContentAreaId        = 7;
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaDispatchContext               context{
        session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt
    };
    context.mobSpawnPoints = ProductionMobSpawnPoints().SpawnPoints();
    bahamut::map::MapLuaHandleResolver                resolver(std::move(context));
    const bahamut::lua::LuaZoneKey                    zone{ session.zoneId, 1 };
    const std::array<bahamut::lua::LuaHandleValue, 3> createArguments = {
        bahamut::lua::LuaHandleValue("Court"),
        bahamut::lua::LuaHandleValue("SimpleContent30079"),
        bahamut::lua::LuaHandleValue(0.0),
    };
    const auto entityKey = [](const std::optional<bahamut::lua::LuaHandleValue>& value)
        -> std::optional<bahamut::lua::LuaEntityKey>
    {
        if (!value.has_value())
        {
            return std::nullopt;
        }
        const auto* reference =
            std::get_if<bahamut::lua::LuaHandleReference>(&value->value);
        return reference == nullptr || reference->key.kind != bahamut::lua::LuaHandleKind::Entity
                   ? std::nullopt
                   : std::optional<bahamut::lua::LuaEntityKey>(reference->key.entity);
    };
    const auto firstArea  = resolver.CallZoneMethod(zone, "createContentArea", createArguments);
    const auto areaHandle = entityKey(firstArea);
    BAHAMUT_REQUIRE(areaHandle.has_value(), "generated content area should expose an entity handle");
    const auto firstAreaIdentity = resolver.HandleIdentity(
        bahamut::lua::LuaHandleKey::Entity(*areaHandle));
    const auto firstDirector  = resolver.CallEntityMethod(*areaHandle, "getContentDirector", {});
    const auto directorHandle = entityKey(firstDirector);
    BAHAMUT_REQUIRE(directorHandle.has_value(), "generated content area should expose its director");
    const auto firstDirectorIdentity = resolver.HandleIdentity(
        bahamut::lua::LuaHandleKey::Entity(*directorHandle));
    const auto firstActor = resolver.CallEntityMethod(
        { bahamut::map::kWorldManagerHandleActorId },
        "spawnBattleNpcById",
        std::array<bahamut::lua::LuaHandleValue, 2>{
            bahamut::lua::LuaHandleValue(166000.0), bahamut::lua::LuaHandleValue(7.0) });
    const auto actorHandle = entityKey(firstActor);
    BAHAMUT_REQUIRE(actorHandle.has_value(), "generated battle actor should expose an entity handle");
    const auto firstActorIdentity = resolver.HandleIdentity(
        bahamut::lua::LuaHandleKey::Entity(*actorHandle));

    const auto secondArea         = resolver.CallZoneMethod(zone, "createContentArea", createArguments);
    const auto secondAreaHandle   = entityKey(secondArea);
    const auto secondAreaIdentity = resolver.HandleIdentity(
        bahamut::lua::LuaHandleKey::Entity(*areaHandle));
    const auto secondDirectorIdentity = resolver.HandleIdentity(
        bahamut::lua::LuaHandleKey::Entity(*directorHandle));
    static_cast<void>(resolver.CallEntityMethod(
        { bahamut::map::kWorldManagerHandleActorId },
        "spawnBattleNpcById",
        std::array<bahamut::lua::LuaHandleValue, 2>{
            bahamut::lua::LuaHandleValue(166000.0), bahamut::lua::LuaHandleValue(7.0) }));
    const auto secondActorIdentity = resolver.HandleIdentity(
        bahamut::lua::LuaHandleKey::Entity(*actorHandle));

    static_cast<void>(resolver.CallZoneMethod(zone, "contentFinished", {}));
    BAHAMUT_REQUIRE((secondAreaHandle.has_value() && *secondAreaHandle == *areaHandle), "equivalent content-area registration should retain its generated key");
    BAHAMUT_REQUIRE((firstAreaIdentity.has_value() && secondAreaIdentity.has_value() && firstAreaIdentity != secondAreaIdentity), "content-area re-registration should refresh its resolver identity");
    BAHAMUT_REQUIRE((firstDirectorIdentity.has_value() && secondDirectorIdentity.has_value() && firstDirectorIdentity != secondDirectorIdentity), "content-director re-registration should refresh its resolver identity");
    BAHAMUT_REQUIRE((firstActorIdentity.has_value() && secondActorIdentity.has_value() && firstActorIdentity != secondActorIdentity), "same-key battle actor re-registration should refresh its resolver identity");
    BAHAMUT_REQUIRE((!resolver.HandleIdentity(bahamut::lua::LuaHandleKey::Entity(*areaHandle)).has_value() && !resolver.HandleIdentity(bahamut::lua::LuaHandleKey::Entity(*directorHandle)).has_value() && !resolver.HandleIdentity(bahamut::lua::LuaHandleKey::Entity(*actorHandle)).has_value()), "finished generated content should tombstone all held identities");
}

TEST_CASE("Map Lua resolver coroutine ownership rejects a mismatch", "[map][map-lua-runtime-resolver]")
{
    const bahamut::map::MapSession session = MakeSession();
    const auto                     owner   = bahamut::map::MakeMapLuaCoroutineOwnership(
        session.sessionId,
        session.registrationGeneration,
        session.ActorId(),
        session.zoneId,
        3,
        bahamut::lua::LuaHandleWaitKind::Signal,
        9);
    auto mismatch = owner;
    mismatch.sessionId += 1;
    bahamut::lua::LuaHandleRuntime handles;
    const auto                     slot = handles.CreateResolverSlot();
    handles.RegisterCoroutine(42, slot, owner);
    std::string message;
    const bool  accepted = handles.ValidateResume(42, &mismatch, owner.scriptGeneration, message);
    BAHAMUT_REQUIRE((!accepted && !message.empty() && owner.sessionId != mismatch.sessionId && owner.zoneId == session.zoneId && owner.instanceId == 3 && owner.scriptGeneration == 9), "resume must reject ownership mismatches before Lua execution");
}

TEST_CASE("Map Lua resolver teardown releases a parked coroutine", "[map][map-lua-runtime-resolver]")
{
    const bahamut::map::MapSession session = MakeSession();
    const auto                     owner   = bahamut::map::MakeMapLuaCoroutineOwnership(
        session.sessionId,
        session.registrationGeneration,
        session.ActorId(),
        session.zoneId,
        3,
        bahamut::lua::LuaHandleWaitKind::Signal,
        9);
    bahamut::lua::LuaHandleRuntime handles;
    const auto                     slot = handles.CreateResolverSlot();
    handles.RegisterCoroutine(43, slot, owner);
    handles.UnregisterCoroutine(43);
    BAHAMUT_REQUIRE(!handles.Coroutine(43).has_value(), "teardown must release parked coroutine resolver state");
}

TEST_CASE("typed zone lookup rejects ambiguity and pins normal Limsa", "[map][lua][gm][map-lua-runtime-resolver]")
{
    using namespace bahamut::map;
    auto                         session = MakeSession();
    std::vector<MapLuaZoneEntry> zones(5);
    zones[0].zoneId    = 155U;
    zones[0].zoneName  = "fst0Town01";
    zones[0].placeName = "Gridania";
    zones[1].zoneId    = 206U;
    zones[1].zoneName  = "fst0Town01a";
    zones[1].placeName = "Gridania";
    zones[2].zoneId    = 133U;
    zones[2].zoneName  = "sea0Town01";
    zones[2].placeName = "Limsa Lominsa";
    zones[3].zoneId    = 230U;
    zones[3].zoneName  = "sea0Town01a";
    zones[3].placeName = "Limsa Lominsa";
    zones[4].zoneId    = 175U;
    zones[4].zoneName  = "wil0Town01";
    zones[4].placeName = "Ul'dah";
    MapLuaDispatchContext context{ session, 0U, 0U, 0U, {}, {}, {}, {}, std::nullopt, {}, {}, {}, {}, {}, GetSynthesisActions(), {}, {}, {}, {} };
    context.zones = zones;
    MapLuaHandleResolver resolver(std::move(context));
    const auto           lookup = [&](const char* name)
    {
        return resolver.CallEntityMethod({ kWorldManagerHandleActorId }, "getZoneIdByName", std::array<bahamut::lua::LuaHandleValue, 1>{ bahamut::lua::LuaHandleValue(name) });
    };
    const auto ambiguous = lookup("Gridania");
    const auto normal    = lookup("Limsa_Lominsa");
    const auto exactCode = lookup("fst0Town01");
    REQUIRE(ambiguous.has_value());
    REQUIRE(normal.has_value());
    REQUIRE(exactCode.has_value());
    CHECK(std::get<double>(ambiguous->value) == 0.0);
    CHECK(std::get<double>(normal->value) == 133.0);
    CHECK(std::get<double>(exactCode->value) == 155.0);

    // The name key ignores apostrophes, case and separator runs.
    CHECK(std::get<double>(lookup("uldah")->value) == 175.0);
    CHECK(std::get<double>(lookup("  ul'dah ")->value) == 175.0);
    CHECK(std::get<double>(lookup("limsa  lominsa")->value) == 133.0);
    CHECK(std::get<double>(lookup("limsalominsa")->value) == 0.0);

    const auto results = [&](const char* name)
    {
        return resolver.CallEntityMethodResults({ kWorldManagerHandleActorId }, "getZoneIdByName", std::array<bahamut::lua::LuaHandleValue, 1>{ bahamut::lua::LuaHandleValue(name) });
    };
    const auto shared = results("Gridania");
    REQUIRE(shared.has_value());
    REQUIRE(shared->size() == 2U);
    CHECK(shared->at(0).IsNil());
    const auto* candidates = shared->at(1).AsTable();
    REQUIRE(candidates != nullptr);
    REQUIRE(candidates->indexedFields.size() == 2U);
    CHECK(std::get<double>(candidates->indexedFields.at(1).value) == 155.0);
    CHECK(std::get<double>(candidates->indexedFields.at(2).value) == 206.0);

    const auto alias = results("Limsa Lominsa");
    REQUIRE(alias.has_value());
    REQUIRE(alias->size() == 1U);
    CHECK(std::get<double>(alias->at(0).value) == 133.0);
    const auto unknown = results("Nowhere");
    REQUIRE(unknown.has_value());
    REQUIRE(unknown->size() == 1U);
    CHECK(std::get<double>(unknown->at(0).value) == 0.0);
}

TEST_CASE("typed player lookup falls back to a unique name key", "[map][lua][gm][map-lua-runtime-resolver]")
{
    using namespace bahamut::map;
    auto                                                   session = MakeSession();
    std::vector<bahamut::lua::LuaCallbackActorLookupEntry> players(4);
    players[0].name    = "Multi Word";
    players[0].actorId = 0x101U;
    players[1].name    = "Other One";
    players[1].actorId = 0x102U;
    players[2].name    = "Twin_Name";
    players[2].actorId = 0x103U;
    players[3].name    = "Twin Name";
    players[3].actorId = 0x104U;
    MapLuaDispatchContext context{ session, 0U, 0U, 0U, {}, {}, {}, {}, std::nullopt };
    context.playersInWorld = players;
    MapLuaHandleResolver resolver(std::move(context));
    const auto           lookup = [&](const char* method, const char* name) -> std::uint64_t
    {
        const auto found = resolver.CallEntityMethod({ kWorldManagerHandleActorId }, method, std::array<bahamut::lua::LuaHandleValue, 1>{ bahamut::lua::LuaHandleValue(name) });
        REQUIRE(found.has_value());
        const auto* reference = std::get_if<bahamut::lua::LuaHandleReference>(&found->value);
        return reference == nullptr ? 0U : reference->key.entity.actorId;
    };

    CHECK(lookup("getPCInWorld", "Multi Word") == 0x101U);
    CHECK(lookup("getPCInWorld", "multi_word") == 0x101U);
    CHECK(lookup("getPCInWorld", " MULTI   word ") == 0x101U);
    CHECK(lookup("getPCInWorld", "Twin Name") == 0x104U);
    CHECK(lookup("getPCInWorld", "TWIN name") == 0U);
    CHECK(lookup("getPCInWorld", "nobody") == 0U);
    CHECK(lookup("getPCInWorld", "multiword") == 0U);
    CHECK(lookup("getActorInWorldByUniqueId", "multi_word") == 0U);
}

TEST_CASE("recipe menu catalog filters class and sorts eight results", "[map][lua][craft][map-lua-runtime-resolver]")
{
    using namespace bahamut::map;
    auto                           session = MakeSession();
    std::vector<MapLuaRecipeEntry> recipes;
    for (std::uint32_t index = 0; index < 12U; ++index)
    {
        MapLuaRecipeEntry recipe;
        recipe.id           = 100U + index;
        recipe.resultItemId = 1000U - index;
        recipe.job          = index == 11U ? "CRP" : "BSM";
        recipe.level        = 50U;
        recipes.push_back(recipe);
    }
    recipes[10].job.clear();
    recipes[9].job = "unlisted";
    MapLuaDispatchContext context{ session, 0U, 0U, 0U, {}, {}, {}, {}, std::nullopt };
    context.recipes = recipes;
    MapLuaHandleResolver                              resolver(std::move(context));
    const std::array<bahamut::lua::LuaHandleValue, 1> arguments = {
        bahamut::lua::LuaHandleValue(30.0)
    };
    const auto result = resolver.CallGlobalMethod("getRecipeIdsForCrafter", arguments);
    REQUIRE(result.has_value());
    const auto* table = result->AsTable();
    REQUIRE(table != nullptr);
    REQUIRE(table->indexedFields.size() == 8U);
    for (std::int64_t index = 1; index <= 8; ++index)
    {
        CHECK(std::get<double>(table->indexedFields.at(index).value) ==
              static_cast<double>(111 - index));
    }
    const auto invalid = resolver.CallGlobalMethod("getRecipeIdsForCrafter", {});
    REQUIRE(invalid.has_value());
    REQUIRE(invalid->AsTable() != nullptr);
    CHECK(invalid->AsTable()->indexedFields.empty());
}

TEST_CASE("recipe menu catalog narrows to a result item before the cap", "[map][lua][craft][guildleve][map-lua-runtime-resolver]")
{
    using namespace bahamut::map;
    auto                           session = MakeSession();
    std::vector<MapLuaRecipeEntry> recipes;
    for (std::uint32_t index = 0; index < 12U; ++index)
    {
        MapLuaRecipeEntry recipe;
        recipe.id           = 100U + index;
        recipe.resultItemId = index < 10U ? 500U : 9000U;
        recipe.job          = "BSM";
        recipe.level        = 1U;
        recipes.push_back(recipe);
    }
    recipes[10].job = "CRP";
    MapLuaDispatchContext context{ session, 0U, 0U, 0U, {}, {}, {}, {}, std::nullopt };
    context.recipes = recipes;
    MapLuaHandleResolver resolver(std::move(context));
    const auto           ids = [&resolver](double classId, double itemId)
    {
        const std::array<bahamut::lua::LuaHandleValue, 2> arguments = {
            bahamut::lua::LuaHandleValue(classId), bahamut::lua::LuaHandleValue(itemId)
        };
        std::vector<double> found;
        const auto          result = resolver.CallGlobalMethod("getRecipeIdsForCrafter", arguments);
        REQUIRE(result.has_value());
        REQUIRE(result->AsTable() != nullptr);
        for (const auto& [index, value] : result->AsTable()->indexedFields)
        {
            found.push_back(std::get<double>(value.value));
        }
        return found;
    };
    // Ten Blacksmith recipes share one result item, so the narrowed list still stops at eight.
    CHECK(ids(30.0, 500.0) == std::vector<double>{ 100.0, 101.0, 102.0, 103.0, 104.0, 105.0, 106.0, 107.0 });
    // Recipe 110 is Carpenter only and 111 is Blacksmith only.
    CHECK(ids(30.0, 9000.0) == std::vector<double>{ 111.0 });
    CHECK(ids(29.0, 9000.0) == std::vector<double>{ 110.0 });
    CHECK(ids(30.0, 77.0).empty());
    // An explicit nil second argument keeps the unfiltered class menu.
    const std::array<bahamut::lua::LuaHandleValue, 2> nilItem    = { bahamut::lua::LuaHandleValue(29.0), bahamut::lua::LuaHandleValue() };
    const auto                                        unfiltered = resolver.CallGlobalMethod("getRecipeIdsForCrafter", nilItem);
    REQUIRE(unfiltered.has_value());
    REQUIRE(unfiltered->AsTable() != nullptr);
    CHECK(unfiltered->AsTable()->indexedFields.size() == 1U);
}

TEST_CASE("every enabled local Guildleve objective resolves to a same-class recipe", "[map][lua][craft][guildleve][database][map-lua-runtime-resolver]")
{
    using namespace bahamut::map;
    const auto&           data    = bahamut::test::ProductionMapStaticData();
    auto                  session = MakeSession();
    MapLuaDispatchContext context{ session, 0U, 0U, 0U, {}, {}, {}, {}, std::nullopt };
    context.recipes = data->recipes;
    MapLuaHandleResolver resolver(std::move(context));
    const auto           call = [&resolver](double classId, std::optional<double> itemId)
    {
        std::vector<bahamut::lua::LuaHandleValue> arguments = { bahamut::lua::LuaHandleValue(classId) };
        if (itemId.has_value())
        {
            arguments.emplace_back(*itemId);
        }
        std::vector<std::uint32_t> found;
        const auto                 result = resolver.CallGlobalMethod("getRecipeIdsForCrafter", arguments);
        REQUIRE(result.has_value());
        REQUIRE(result->AsTable() != nullptr);
        for (const auto& [index, value] : result->AsTable()->indexedFields)
        {
            found.push_back(static_cast<std::uint32_t>(std::get<double>(value.value)));
        }
        return found;
    };
    std::size_t enabledVariants = 0;
    std::size_t inertRows       = 0;
    for (const auto& entry : data->localGuildleves)
    {
        // The 17 class-1 rows have no published commission and no craft menu.
        if (entry.recommendedClass == 1)
        {
            ++inertRows;
            continue;
        }
        for (const auto& variant : entry.variants)
        {
            ++enabledVariants;
            CAPTURE(entry.guildleveId, variant.variant, variant.objectiveItemId);
            const auto found = call(entry.recommendedClass, static_cast<double>(variant.objectiveItemId));
            REQUIRE_FALSE(found.empty());
            REQUIRE(found.size() <= 8U);
            for (const std::uint32_t id : found)
            {
                const auto recipe = std::find_if(data->recipes.begin(), data->recipes.end(), [id](const auto& row)
                                                 {
                                                     return row.id == id;
                                                 });
                REQUIRE(recipe != data->recipes.end());
                CHECK(recipe->resultItemId == variant.objectiveItemId);
            }
        }
    }
    CHECK(enabledVariants == 608U);
    CHECK(inertRows == 17U);

    // The one-argument menu keeps its eight-result cap and result-item order.
    const auto menu = call(29.0, std::nullopt);
    REQUIRE(menu.size() == 8U);
    std::uint32_t previous = 0;
    for (const std::uint32_t id : menu)
    {
        const auto recipe = std::find_if(data->recipes.begin(), data->recipes.end(), [id](const auto& row)
                                         {
                                             return row.id == id;
                                         });
        REQUIRE(recipe != data->recipes.end());
        CHECK(recipe->resultItemId >= previous);
        previous = recipe->resultItemId;
    }
}

TEST_CASE("Guildleve reward methods return the event owner's synchronous result", "[map][lua][guildleve][map-lua-runtime-resolver]")
{
    using namespace bahamut::map;
    using Value                   = bahamut::lua::LuaHandleValue;
    auto                  session = MakeSession();
    MapLuaDispatchContext context{ session, session.zoneId, 1, 0, {}, {}, {}, {}, std::nullopt };
    std::size_t           calls    = 0;
    bool                  saved    = false;
    context.guildleveRewardHandler = [&](std::uint32_t actor, std::string_view method, std::span<const Value> arguments) -> std::optional<Value>
    {
        CHECK(actor == session.character->id);
        ++calls;
        if (method == "claimGuildleveReward")
        {
            REQUIRE(arguments.size() == 2);
            CHECK(std::get<double>(arguments[0].value) == 12487.0);
            CHECK(std::get<double>(arguments[1].value) == 7.0);
            return Value(saved);
        }
        return Value::Table({ { "attemptCount", 7.0 } });
    };
    MapLuaHandleResolver             resolver(std::move(context));
    const bahamut::lua::LuaEntityKey player{ session.character->id };
    const std::array                 args    = { Value(12487.0), Value(7.0) };
    auto                             refused = resolver.CallEntityMethod(player, "claimGuildleveReward", args);
    REQUIRE(refused);
    CHECK_FALSE(std::get<bool>(refused->value));
    saved         = true;
    auto accepted = resolver.CallEntityMethod(player, "claimGuildleveReward", args);
    REQUIRE(accepted);
    CHECK(std::get<bool>(accepted->value));
    const auto quote = resolver.CallEntityMethod(player, "getGuildleveReward", args);
    REQUIRE(quote);
    REQUIRE(quote->AsTable());
    CHECK(std::get<double>(quote->AsTable()->fields.at("attemptCount").value) == 7.0);
    CHECK(calls == 3);
    CHECK(resolver.RecordedCalls().empty());
    MapLuaDispatchContext unowned{ session, session.zoneId, 1, 0, {}, {}, {}, {}, std::nullopt };
    MapLuaHandleResolver  noOwner(std::move(unowned));
    const auto            absent = noOwner.CallEntityMethod(player, "claimGuildleveReward", args);
    REQUIRE(absent);
    CHECK_FALSE(std::get<bool>(absent->value));
    CHECK(noOwner.RecordedCalls().empty());
}

TEST_CASE("Local Guildleve native snapshot and disabled operation retain owned identity", "[map][guildleve][lua][map-lua-runtime-resolver]")
{
    using namespace bahamut::map;
    using Value           = bahamut::lua::LuaHandleValue;
    auto session          = MakeSession();
    session.character->id = 7;
    session.zoneId        = 133;
    MapLuaLocalGuildleveEntry source;
    source.guildleveId      = 120005;
    source.recommendedClass = 30;
    source.issuingLocation  = 1051;
    source.unknown          = { 361, 362, 363, 364 };
    source.variants[3]      = { 4, 4030001, 5, 7, 1, 8080615, 1 };
    session.character->localGuildleves.push_back({ 2, 120005, false, false, CharacterLocalGuildleveAttempt{ 4, 0x100000001ULL, CharacterLocalGuildleveAttempt::State::Accepted, 7 } });
    MapLuaStaticActorEntry issuer;
    issuer.actorId            = kStaticActorIdBase | 26U;
    issuer.actorClassId       = 1000455;
    issuer.classPath          = "actor_templates/populace/PopulacePassiveGLPublisher";
    session.currentEventOwner = issuer.actorId;
    MapLuaStaticActorEntry localActor;
    localActor.actorId           = kCharacterGuildleveQuestPrefix | source.guildleveId;
    localActor.actorClassId      = source.guildleveId;
    localActor.isQuest           = true;
    localActor.actorName         = "PgConv";
    const std::array      actors = { issuer, localActor };
    MapLuaDispatchContext context{ session, session.zoneId, 1, 0, actors, actors, {}, {}, std::nullopt };
    bool                  enabled              = false;
    context.localGuildlevePublisherDefinitions = [&]()
    {
        return enabled ? std::vector{ source } : std::vector<MapLuaLocalGuildleveEntry>{};
    };
    std::size_t synthesisCalls      = 0;
    context.synthesisSessionHandler = [&](const MapLuaSynthesisRequest&) -> MapLuaSynthesisResult
    {
        ++synthesisCalls;
        return { "123", {} };
    };
    std::size_t terminalCalls      = 0;
    context.guildleveRewardHandler = [&](std::uint32_t character, std::string_view method, std::span<const Value> arguments) -> std::optional<Value>
    {
        ++terminalCalls;
        REQUIRE(character == 7);
        REQUIRE(method == "abandonLocalGuildleve");
        REQUIRE(arguments.size() == 4);
        CHECK(std::get<std::string>(arguments[2].value) == "4294967297");
        session.character->localGuildleves.clear();
        return Value(true);
    };
    auto                                        sharedResolver = std::make_shared<MapLuaHandleResolver>(std::move(context));
    auto&                                       resolver       = *sharedResolver;
    const bahamut::lua::LuaEntityKey            player{ 7 };
    const std::array                            id      = { Value(120005.0) };
    const std::array                            request = { Value(static_cast<double>((30U << 8U) | 1U)), Value(4.0), Value(120005.0), Value("42"), Value("0"), Value(true), Value(false) };
    bahamut::db::testing::KeyedFakeDatabase     database;
    bahamut::db::testing::ScopedDatabaseInstall install(&database);
    const auto                                  disabled = resolver.CallEntityMethod(player, "acceptLocalGuildlevePublisherOffer", request);
    REQUIRE(disabled);
    CHECK_FALSE(disabled->AsTable());
    CHECK(database.calls.empty());
    CHECK(resolver.RecordedCalls().empty());
    const auto receiptsDisabled = resolver.CallEntityMethod(player, "getLocalGuildleveCraftResults", id);
    REQUIRE(receiptsDisabled);
    CHECK_FALSE(receiptsDisabled->AsTable());
    const std::array localBegin    = { Value(17.0), Value::Table({}, {}), Value(0.0), Value(120007.0), Value(4.0), Value("4294967297") };
    const auto       localDisabled = resolver.CallEntityMethodResults(player, "beginLocalGuildleveSynthesis", localBegin);
    REQUIRE(localDisabled);
    REQUIRE(localDisabled->size() == 2);
    CHECK_FALSE(std::get<bool>((*localDisabled)[0].value));
    CHECK(std::get<std::string>((*localDisabled)[1].value) == "unavailable");
    const std::array localComplete    = { Value("123"), Value::Table({}, {}), Value(0.0), Value(36.75) };
    const auto       completeDisabled = resolver.CallEntityMethodResults(player, "completeLocalGuildleveSynthesis", localComplete);
    REQUIRE(completeDisabled);
    CHECK_FALSE(std::get<bool>((*completeDisabled)[0].value));
    const std::array localBonus        = { Value("123"), Value::Table({}, {}), Value(100.0), Value(36.75), Value(8.0) };
    const auto       completeWithBonus = resolver.CallEntityMethodResults(player, "completeLocalGuildleveSynthesis", localBonus);
    REQUIRE(completeWithBonus);
    CHECK(std::get<std::string>((*completeWithBonus)[1].value) == "unavailable");
    CHECK(synthesisCalls == 0);
    CHECK(database.calls.empty());
    enabled           = true; // Pending resolver boundary only; production eligibility remains false.
    const auto before = resolver.CallEntityMethod(player, "getLocalGuildleveAttempt", id);
    REQUIRE(before);
    REQUIRE(before->AsTable());
    CHECK(std::get<std::string>(before->AsTable()->fields.at("generation").value) == "4294967297");
    CHECK(std::get<double>(before->AsTable()->fields.at("objectiveItemId").value) == 4030001.0);
    CHECK(std::get<double>(before->AsTable()->fields.at("numberOfAttempts").value) == 7.0);
    session.character->localGuildleves.front().attempt->state             = CharacterLocalGuildleveAttempt::State::Failed;
    session.character->localGuildleves.front().attempt->attemptsRemaining = 2;
    const auto after                                                      = resolver.CallEntityMethod(player, "getLocalGuildleveAttempt", id);
    REQUIRE(after);
    REQUIRE(after->AsTable());
    CHECK(std::get<double>(after->AsTable()->fields.at("attemptsRemaining").value) == 2.0);
    CHECK(std::get<double>(before->AsTable()->fields.at("attemptsRemaining").value) == 7.0);
    const auto                      localBeforeTerminal = session.character->localGuildleves;
    const bahamut::lua::LuaQuestKey localKey{ 7, 120005 };
    const auto                      presentation = resolver.ResolveQuest(localKey);
    REQUIRE(presentation);
    REQUIRE(presentation->AsTable());
    CHECK(std::get<double>(presentation->AsTable()->fields.at("actorId").value) == static_cast<double>(kCharacterGuildleveQuestPrefix | 120005U));
    const auto identity = resolver.HandleIdentity(bahamut::lua::LuaHandleKey::Quest(localKey));
    REQUIRE(identity);
    const std::array stage    = { Value(3.0) };
    const auto       dialogue = resolver.CallQuestMethod(localKey, "getDialogueId", stage);
    REQUIRE(dialogue);
    CHECK(std::get<double>(dialogue->value) == 364.0);
    CHECK_FALSE(resolver.CallQuestMethod(localKey, "nextPhase", stage));
    ++session.character->localGuildleves.front().attempt->generation;
    CHECK(resolver.HandleIdentity(bahamut::lua::LuaHandleKey::Quest(localKey)) != identity);
    --session.character->localGuildleves.front().attempt->generation;
    const std::array abandon   = { Value(120005.0), Value(4.0), Value("4294967297"), Value(500.0) };
    const auto       abandoned = resolver.CallEntityMethod(player, "abandonLocalGuildleve", abandon);
    REQUIRE(abandoned);
    CHECK(std::get<bool>(abandoned->value));
    CHECK(terminalCalls == 1);
    CHECK(session.character->localGuildleves.empty());
    CHECK(resolver.CallQuestMethod(localKey, "getDialogueId", stage));
    // The same dispatch can finish the client dialogue, but has no local mutator.
    CHECK_FALSE(resolver.CallQuestMethod(localKey, "craftSuccess", {}));
    // The following quantity projection uses its original owned fixture row.
    session.character->localGuildleves = localBeforeTerminal;
    session.localGuildleveSaving       = true;
    const auto reentered               = resolver.CallEntityMethod(player, "acceptLocalGuildlevePublisherOffer", request);
    REQUIRE(reentered);
    CHECK_FALSE(reentered->AsTable());
    CHECK(database.calls.empty());
    CHECK(resolver.RecordedCalls().empty());

    session.localGuildleveSaving                       = false;
    source.guildleveId                                 = 120007;
    source.recommendedClass                            = 29;
    source.variants                                    = { MapLuaLocalGuildleveVariant{ 1, 10008203, 2, 4, 1, 6010009, 1 },
                                                           { 2, 10008203, 3, 5, 1, 8032501, 1 },
                                                           { 3, 10008203, 4, 6, 1, 8070320, 1 },
                                                           { 4, 10008203, 5, 7, 1, 8080615, 1 } };
    session.character->localGuildleves.front().questId = 120007;
    database.onSelect("SELECT id FROM chara WHERE id = ? FOR UPDATE", { "id" }, { bahamut::db::testing::Row{ 7 } });
    database.onSelect(std::string(kReadLocalGuildleveTerminalsSql),
                      { "commission_id", "slot", "quest_id", "abandoned", "completed", "variant", "first_attempt_generation", "attempt_generation", "attempt_state", "attempts_remaining", "terminal_outcome", "reward_item_id", "reward_quantity" });
    database.onSelect(std::string(kReadLocalGuildleveCommissionSql), { "id" }, { bahamut::db::testing::Row{ 500 } });
    const std::vector<std::string> appraisalColumns = { "guildleve_id", "variant", "attempt_generation", "craft_sequence", "appraisal_increment", "reward_item_id", "reward_quantity", "extra_reward_selected" };
    // Stored increments 10 + 26 sum to rating 36 (below the 100 threshold), so the
    // planned quantity is the frozen reward quantity of 2 times one.
    database.onSelect(std::string(kReadLocalGuildleveAppraisalsSql), appraisalColumns, { bahamut::db::testing::Row{ 120007, 3, 4294967297LL, 1, 10, 8070320, 2, std::monostate{} }, bahamut::db::testing::Row{ 120007, 3, 4294967297LL, 2, 26, 8070320, 2, std::monostate{} } });
    database.onSelect(std::string(kReadLocalGuildleveAttemptsSql),
                      { "slot", "quest_id", "abandoned", "completed", "variant", "attempt_generation", "attempt_state", "attempts_remaining" },
                      { bahamut::db::testing::Row{ 2, 120007, 0, 0, 3, 4294967297LL, 2, 4 } });
    database.onSelect(std::string(kReadLocalGuildleveCraftsSql),
                      { "guildleve_id", "variant", "attempt_generation", "craft_sequence", "recipe_id", "token", "outcome", "output_quantity", "final_quality" },
                      { bahamut::db::testing::Row{ 120007, 3, 1, 1, 18, std::string("120"), 1, 3, 4.0 },
                        bahamut::db::testing::Row{ 120007, 3, 4294967297LL, 1, 17, std::string("123"), 1, 1, 4.0 },
                        bahamut::db::testing::Row{ 120007, 3, 4294967297LL, 2, 18, std::string("124"), 1, 3, 36.75 } });
    bahamut::lua::LuaHost host(ScriptsRoot());
    host.SetHandleResolver(sharedResolver);
    host.Handles().PushHandle(host.RawState(), bahamut::lua::LuaHandleKey::Entity(player));
    lua_setglobal(host.RawState(), "creditPlayer");
    sol::state_view lua(host.RawState());
    const auto      credit = lua.safe_script(
        "local result = creditPlayer:getLocalGuildleveCraftResults(120007)\n"
        "assert(result.guildleveId == 120007 and result.variant == 3)\n"
        "assert(result.generation == '4294967297' and result.state == 2)\n"
        "assert(result.producedQuantity == '4' and result.successfulCrafts == 2)\n"
        "assert(result.objectiveQuantity == 4 and result.objectiveComplete)\n"
        "assert(not result.objectiveCreditHeld and not result.reservationPending)\n"
        "assert(result.receipts[2].finalQuality == 36.75)\n"
        "assert(result.appraisalHeld == false and result.appraisalRating == 36)\n"
        "assert(result.commissionId == 500 and result.plannedRewardQuantity == 2)\n",
        sol::script_pass_on_error);
    REQUIRE(credit.valid());
    // A craft success without a stored increment holds the typed appraisal fields.
    database.onSelect(std::string(kReadLocalGuildleveAppraisalsSql), appraisalColumns, { bahamut::db::testing::Row{ 120007, 3, 4294967297LL, 1, 10, 8070320, 2, std::monostate{} } });
    const auto held = lua.safe_script(
        "local result = creditPlayer:getLocalGuildleveCraftResults(120007)\n"
        "assert(result.appraisalHeld == true and result.plannedRewardQuantity == 0)\n",
        sol::script_pass_on_error);
    REQUIRE(held.valid());
    // The added projection cannot independently enable local gameplay.
    enabled                   = false;
    const auto disabledCredit = lua.safe_script(
        "assert(creditPlayer:getLocalGuildleveCraftResults(120007) == nil)",
        sol::script_pass_on_error);
    REQUIRE(disabledCredit.valid());
}

TEST_CASE("Tonic resolver exports a real method on both descriptor surfaces", "[map][lua][Tonic][resolver][medicine][map-lua-runtime-resolver]")
{
    using namespace bahamut::map;
    const bool                          suppliedDescriptor = GENERATE(false, true);
    auto                                session            = MakeSession();
    std::vector<MapLuaStaticActorEntry> actors;
    MapLuaDispatchContext               context{ session, session.zoneId, 1U, 0U, std::span<const MapLuaStaticActorEntry>(actors), std::span<const MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt };
    if (suppliedDescriptor)
    {
        context.playerDescriptorBuilder = []
        {
            return bahamut::lua::LuaCallbackArgument{};
        };
    }
    std::uint32_t called            = 0U;
    context.resourceMedicineHandler = [&](const MapLuaResourceMedicineRequest& request)
    {
        ++called;
        CHECK(request.actorId == session.ActorId());
        CHECK(request.packageId == kCharacterItemPackageNormal);
        CHECK(request.slot == 0U);
        CHECK(request.kind == MapLuaMedicineUseKind::Tonic);
        return true;
    };
    MapLuaHandleResolver             resolver(std::move(context));
    const bahamut::lua::LuaEntityKey player{ session.ActorId() };
    const auto                       handle = resolver.ResolveEntity(player);
    REQUIRE(handle);
    const auto* table = handle->AsTable();
    REQUIRE(table);
    REQUIRE(table->fields.contains("useTonicMedicine"));
    CHECK(std::get_if<bahamut::lua::LuaHandleMethod>(&table->fields.at("useTonicMedicine").value));
    const auto item     = bahamut::lua::LuaHandleValue::Table({ { "actorId", bahamut::lua::LuaHandleValue(static_cast<double>(session.ActorId())) },
                                                                { "itemPackage", bahamut::lua::LuaHandleValue(static_cast<double>(kCharacterItemPackageNormal)) },
                                                                { "slot", bahamut::lua::LuaHandleValue(0.0) } });
    const auto accepted = resolver.CallEntityMethod(player, "useTonicMedicine", std::array<bahamut::lua::LuaHandleValue, 1>{ item });
    REQUIRE(accepted);
    CHECK(std::get<bool>(accepted->value));
    CHECK(called == 1U);
}

TEST_CASE("Harmful resolver exports a real method on both descriptor surfaces", "[map][lua][Harmful][resolver][medicine][map-lua-runtime-resolver]")
{
    using namespace bahamut::map;
    const bool                          suppliedDescriptor = GENERATE(false, true);
    auto                                session            = MakeSession();
    std::vector<MapLuaStaticActorEntry> actors;
    MapLuaDispatchContext               context{ session, session.zoneId, 1U, 0U, std::span<const MapLuaStaticActorEntry>(actors), std::span<const MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt };
    if (suppliedDescriptor)
    {
        context.playerDescriptorBuilder = []
        {
            return bahamut::lua::LuaCallbackArgument{};
        };
    }
    std::uint32_t called            = 0U;
    context.resourceMedicineHandler = [&](const MapLuaResourceMedicineRequest& request)
    {
        ++called;
        CHECK(request.actorId == session.ActorId());
        CHECK(request.packageId == kCharacterItemPackageNormal);
        CHECK(request.slot == 0U);
        CHECK(request.kind == MapLuaMedicineUseKind::Harmful);
        return true;
    };
    MapLuaHandleResolver             resolver(std::move(context));
    const bahamut::lua::LuaEntityKey player{ session.ActorId() };
    const auto                       handle = resolver.ResolveEntity(player);
    REQUIRE(handle);
    const auto* table = handle->AsTable();
    REQUIRE(table);
    REQUIRE(table->fields.contains("useHarmfulMedicine"));
    CHECK(std::get_if<bahamut::lua::LuaHandleMethod>(&table->fields.at("useHarmfulMedicine").value));
    const auto item     = bahamut::lua::LuaHandleValue::Table({ { "actorId", bahamut::lua::LuaHandleValue(static_cast<double>(session.ActorId())) },
                                                                { "itemPackage", bahamut::lua::LuaHandleValue(static_cast<double>(kCharacterItemPackageNormal)) },
                                                                { "slot", bahamut::lua::LuaHandleValue(0.0) } });
    const auto accepted = resolver.CallEntityMethod(player, "useHarmfulMedicine", std::array<bahamut::lua::LuaHandleValue, 1>{ item });
    REQUIRE(accepted);
    CHECK(std::get<bool>(accepted->value));
    CHECK(called == 1U);
}

TEST_CASE("stored recipe bands resolve to effective ranks for craft EXP", "[map][lua][craft][database][map-lua-runtime-resolver]")
{
    using namespace bahamut::map;
    const auto& data                             = bahamut::test::ProductionMapStaticData();
    auto        session                          = MakeSession();
    session.character->parameters.mainSkill      = bahamut::ClassId::Crp;
    session.character->parameters.mainSkillLevel = 11;
    REQUIRE(session.character->classLevels.SetLevelForClassId(bahamut::ClassId::Crp, 11));
    MapLuaDispatchContext context{ session, 0U, 0U, 0U, {}, {}, {}, {}, std::nullopt };
    context.recipes = data->recipes;
    MapLuaHandleResolver             resolver(std::move(context));
    const bahamut::lua::LuaEntityKey player{ session.character->id };
    const auto                       rankOf = [&](double recipeId)
    {
        const auto result = resolver.CallEntityMethod(
            player, "getCraftingRecipeRank", std::array<bahamut::lua::LuaHandleValue, 1>{ bahamut::lua::LuaHandleValue(recipeId) });
        REQUIRE(result.has_value());
        return std::get<double>(result->value);
    };

    // Recipe 66 (Ash Log to Ash Lumber) is rank 11, the first of band 2.
    const double rank = rankOf(66.0);
    CHECK(rank == 11.0);
    const auto experience = resolver.CallEntityMethod(
        player, "getCraftingSynthesisExperience", std::array<bahamut::lua::LuaHandleValue, 2>{ bahamut::lua::LuaHandleValue(rank), bahamut::lua::LuaHandleValue(0.0) });
    REQUIRE(experience.has_value());
    CHECK(std::get<double>(experience->value) == 250.0);

    // Quest recipes keep their literal ranks.
    CHECK(rankOf(5385.0) == 21.0);
    CHECK(rankOf(5386.0) == 20.0);
    CHECK(rankOf(5387.0) == 20.0);
    CHECK(rankOf(5388.0) == 36.0);
    CHECK(rankOf(5389.0) == 36.0);
    CHECK(rankOf(1.0) == 1.0);
    CHECK(rankOf(353.0) == 52.0);
}

TEST_CASE("seeded exact recipe ranks reach craft rank and EXP", "[map][lua][craft][database][map-lua-runtime-resolver]")
{
    using namespace bahamut::map;
    const auto& data                             = bahamut::test::ProductionMapStaticData();
    auto        session                          = MakeSession();
    session.character->parameters.mainSkill      = bahamut::ClassId::Crp;
    session.character->parameters.mainSkillLevel = 30;
    REQUIRE(session.character->classLevels.SetLevelForClassId(bahamut::ClassId::Crp, 30));
    MapLuaDispatchContext context{ session, 0U, 0U, 0U, {}, {}, {}, {}, std::nullopt };
    context.recipes = data->recipes;
    MapLuaHandleResolver             resolver(std::move(context));
    const bahamut::lua::LuaEntityKey player{ session.character->id };
    const auto                       numberOf = [&](const char* method, double first, std::optional<double> second)
    {
        std::vector<bahamut::lua::LuaHandleValue> arguments{ bahamut::lua::LuaHandleValue(first) };
        if (second)
        {
            arguments.emplace_back(*second);
        }
        const auto result = resolver.CallEntityMethod(player, method, arguments);
        REQUIRE(result.has_value());
        return std::get<double>(result->value);
    };

    for (const auto& [recipeId, rank] : { std::pair{ 122.0, 20.0 }, { 194.0, 30.0 }, { 739.0, 50.0 }, { 1526.0, 40.0 }, { 2242.0, 40.0 }, { 353.0, 52.0 }, { 72.0, 11.0 }, { 128.0, 21.0 } })
    {
        INFO("recipe " << recipeId);
        CHECK(numberOf("getCraftingRecipeRank", recipeId, std::nullopt) == rank);
    }

    // Recipe 194 is level with a rank 30 crafter, not nine ranks below.
    const double recipeExperience = numberOf("getCraftingSynthesisExperience", numberOf("getCraftingRecipeRank", 194.0, std::nullopt), 0.0);
    CHECK(recipeExperience == numberOf("getCraftingSynthesisExperience", 30.0, 0.0));
    CHECK(recipeExperience != numberOf("getCraftingSynthesisExperience", 21.0, 0.0));
}

namespace
{

bahamut::lua::LuaCallbackTableRecordedCall MakeStatusCall(
    std::string                                    name,
    std::vector<bahamut::lua::LuaCallbackArgument> arguments)
{
    bahamut::lua::LuaCallbackTableRecordedCall call;
    call.name      = std::move(name);
    call.arguments = std::move(arguments);
    return call;
}

} // namespace

TEST_CASE("Status remove routes by the actor typed owner", "[map][lua][map-lua-runtime-resolver]")
{
    using bahamut::lua::LuaCallbackArgument;
    constexpr std::uint32_t kCaster = 5U;

    // A routed [owner, id] removal is not read as status id 777 on the
    // caster; the owner is actor-typed.
    const auto routed = bahamut::map::MakeStatusEffectRemoveAction(
        MakeStatusCall("removeStatusEffect", { LuaCallbackArgument::ActorId(777U), LuaCallbackArgument::Number(223129.0) }),
        kCaster);
    REQUIRE(routed.has_value());
    CHECK(routed->actorId == 777U);
    CHECK(routed->statusEffectId == 223129U);

    const auto own = bahamut::map::MakeStatusEffectRemoveAction(
        MakeStatusCall("removeStatusEffect", { LuaCallbackArgument::Number(223129.0) }), kCaster);
    REQUIRE(own.has_value());
    CHECK(own->actorId == kCaster);
    CHECK(own->statusEffectId == 223129U);

    // A trailing nil is an unprefixed removal, not a routed one.
    const auto ownWithNil = bahamut::map::MakeStatusEffectRemoveAction(
        MakeStatusCall("removeStatusEffect", { LuaCallbackArgument::Number(223129.0), LuaCallbackArgument::Nil() }),
        kCaster);
    REQUIRE(ownWithNil.has_value());
    CHECK(ownWithNil->actorId == kCaster);
    CHECK(ownWithNil->statusEffectId == 223129U);
}

TEST_CASE("Status add routes short forms by the actor typed owner", "[map][lua][map-lua-runtime-resolver]")
{
    using bahamut::lua::LuaCallbackArgument;
    constexpr std::uint32_t kCaster = 5U;

    // An actor-typed owner routes short [owner, id] and [owner, id, tier] forms.
    const auto idOnly = bahamut::map::MakeStatusEffectAddAction(
        MakeStatusCall("addStatusEffect", { LuaCallbackArgument::ActorId(777U), LuaCallbackArgument::Number(223129.0) }),
        kCaster);
    REQUIRE(idOnly.has_value());
    CHECK(idOnly->actorId == 777U);
    CHECK(idOnly->statusEffectId == 223129U);

    const auto withTier = bahamut::map::MakeStatusEffectAddAction(
        MakeStatusCall("addStatusEffect", { LuaCallbackArgument::ActorId(777U), LuaCallbackArgument::Number(223129.0), LuaCallbackArgument::Number(2.0) }),
        kCaster);
    REQUIRE(withTier.has_value());
    CHECK(withTier->actorId == 777U);
    CHECK(withTier->statusEffectId == 223129U);
    CHECK(withTier->statusTier == 2U);

    const auto own = bahamut::map::MakeStatusEffectAddAction(
        MakeStatusCall("addStatusEffect", { LuaCallbackArgument::Number(223129.0), LuaCallbackArgument::Number(2.0) }),
        kCaster);
    REQUIRE(own.has_value());
    CHECK(own->actorId == kCaster);
    CHECK(own->statusEffectId == 223129U);
    CHECK(own->statusTier == 2U);
}

namespace
{

std::optional<std::uint32_t> StaticActorReferenceId(const std::optional<bahamut::lua::LuaHandleValue>& value)
{
    const auto* reference = value.has_value() ? std::get_if<bahamut::lua::LuaHandleReference>(&value->value) : nullptr;
    if (reference == nullptr)
    {
        return std::nullopt;
    }
    return static_cast<std::uint32_t>(reference->key.entity.actorId);
}

} // namespace

TEST_CASE("global getStaticActor resolves a static actor by name", "[map][lua][resolver][map-lua-runtime-resolver]")
{
    using bahamut::lua::LuaHandleValue;
    auto                                              session = MakeSession();
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors(2);
    actors[0].actorId   = 0xA0F00010U;
    actors[0].actorName = "DftFst";
    actors[1].actorId   = 0xA0F00011U;
    actors[1].actorName = "DftSea";
    bahamut::map::MapLuaDispatchContext context{ session, session.zoneId, 1, 0, actors, actors, {}, {}, std::nullopt };
    bahamut::map::MapLuaHandleResolver  resolver(std::move(context));

    const std::array<LuaHandleValue, 1> hit = { LuaHandleValue("DftSea") };
    CHECK(StaticActorReferenceId(resolver.CallGlobalMethod("getStaticActor", hit)) == 0xA0F00011U);

    const std::array<LuaHandleValue, 1> miss   = { LuaHandleValue("Missing") };
    const auto                          missed = resolver.CallGlobalMethod("getStaticActor", miss);
    REQUIRE(missed.has_value());
    CHECK(missed->IsNil());

    const std::array<LuaHandleValue, 1> wrongType = { LuaHandleValue(static_cast<double>(0xA0F00010U)) };
    CHECK_FALSE(resolver.CallGlobalMethod("getStaticActor", wrongType).has_value());

    const std::array<LuaHandleValue, 1> nilName = { LuaHandleValue() };
    const auto                          absent  = resolver.CallGlobalMethod("getStaticActor", nilName);
    REQUIRE(absent.has_value());
    CHECK(absent->IsNil());

    const auto noArgument = resolver.CallGlobalMethod("getStaticActor", {});
    REQUIRE(noArgument.has_value());
    CHECK(noArgument->IsNil());
}

TEST_CASE("global getStaticActorById resolves a static actor by id", "[map][lua][resolver][map-lua-runtime-resolver]")
{
    using bahamut::lua::LuaHandleValue;
    auto                                              session = MakeSession();
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors(2);
    actors[0].actorId   = 0xA0F00010U;
    actors[0].actorName = "DftFst";
    actors[1].actorId   = 0xA0F00011U;
    actors[1].actorName = "DftSea";
    bahamut::map::MapLuaDispatchContext context{ session, session.zoneId, 1, 0, actors, actors, {}, {}, std::nullopt };
    bahamut::map::MapLuaHandleResolver  resolver(std::move(context));

    const std::array<LuaHandleValue, 1> hit = { LuaHandleValue(static_cast<double>(0xA0F00010U)) };
    CHECK(StaticActorReferenceId(resolver.CallGlobalMethod("getStaticActorById", hit)) == 0xA0F00010U);

    const std::array<LuaHandleValue, 1> miss   = { LuaHandleValue(static_cast<double>(0xA0F09999U)) };
    const auto                          missed = resolver.CallGlobalMethod("getStaticActorById", miss);
    REQUIRE(missed.has_value());
    CHECK(missed->IsNil());

    const std::array<LuaHandleValue, 1> fractional = { LuaHandleValue(static_cast<double>(0xA0F00010U) + 0.5) };
    CHECK_FALSE(resolver.CallGlobalMethod("getStaticActorById", fractional).has_value());

    const std::array<LuaHandleValue, 1> byName = { LuaHandleValue("DftFst") };
    CHECK_FALSE(resolver.CallGlobalMethod("getStaticActorById", byName).has_value());
}

TEST_CASE("Player handles no longer offer the retired host bindings", "[map][lua][resolver][map-lua-runtime-resolver]")
{
    auto                                              session = MakeSession();
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaDispatchContext               context{
        session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt
    };
    bahamut::map::MapLuaHandleResolver resolver(std::move(context));
    const bahamut::lua::LuaHandleKey   player = bahamut::lua::LuaHandleKey::Entity({ session.character->id });

    // The chocobo issuance and rental routes stay live.
    CHECK(resolver.HasMethod(player, "claimChocoboIssuance"));
    CHECK(resolver.HasMethod(player, "startChocoboRental"));
    for (const char* retired : { "grantChocobo", "savePlayTime", "removeFromCurrentPartyAndCleanup" })
    {
        CAPTURE(retired);
        CHECK_FALSE(resolver.HasMethod(player, retired));
    }
}

TEST_CASE("World manager offers no static actor lookup", "[map][lua][resolver][map-lua-runtime-resolver]")
{
    using bahamut::lua::LuaHandleValue;
    auto                                              session = MakeSession();
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors(1);
    actors[0].actorId   = 0xA0F00010U;
    actors[0].actorName = "DftFst";
    bahamut::map::MapLuaDispatchContext context{ session, session.zoneId, 1, 0, actors, actors, {}, {}, std::nullopt };
    bahamut::map::MapLuaHandleResolver  resolver(std::move(context));
    const bahamut::lua::LuaHandleKey    manager = bahamut::lua::LuaHandleKey::Entity({ bahamut::map::kWorldManagerHandleActorId });

    CHECK(resolver.HasMethod(manager, "getPCInWorld"));
    CHECK_FALSE(resolver.HasMethod(manager, "getStaticActor"));
    CHECK_FALSE(resolver.HasMethod(manager, "getStaticActorById"));

    const std::array<LuaHandleValue, 1> byName = { LuaHandleValue("DftFst") };
    CHECK_FALSE(StaticActorReferenceId(resolver.CallEntityMethod(manager.entity, "getStaticActor", byName)).has_value());
    const std::array<LuaHandleValue, 1> byId = { LuaHandleValue(static_cast<double>(0xA0F00010U)) };
    CHECK_FALSE(StaticActorReferenceId(resolver.CallEntityMethod(manager.entity, "getStaticActorById", byId)).has_value());
}

TEST_CASE("recorded integer readers reject fractions and non-finite numbers", "[map][lua][numerics][map-lua-runtime-resolver]")
{
    using bahamut::lua::LuaCallbackArgument;
    using bahamut::lua::LuaCallbackTableField;
    using bahamut::map::ReadSignedNumberArgument;
    using bahamut::map::ReadUnsignedNumberTableArgument;

    const std::vector<LuaCallbackArgument> arguments = {
        LuaCallbackArgument::Number(7.0),
        LuaCallbackArgument::Number(1.5),
        LuaCallbackArgument::Number(std::numeric_limits<double>::quiet_NaN()),
        LuaCallbackArgument::Number(std::numeric_limits<double>::infinity()),
        LuaCallbackArgument::String("7"),
    };
    CHECK(ReadSignedNumberArgument<std::int32_t>(arguments, 0) == 7);
    CHECK_FALSE(ReadSignedNumberArgument<std::int32_t>(arguments, 1).has_value());
    CHECK_FALSE(ReadSignedNumberArgument<std::int32_t>(arguments, 2).has_value());
    CHECK_FALSE(ReadSignedNumberArgument<std::int32_t>(arguments, 3).has_value());
    CHECK_FALSE(ReadSignedNumberArgument<std::int32_t>(arguments, 4).has_value());

    const std::vector<LuaCallbackArgument> whole      = { LuaCallbackArgument::Table(
        { LuaCallbackTableField::NumberIndex(1, 3.0), LuaCallbackTableField::NumberIndex(2, 4.0) }, {}) };
    const std::vector<LuaCallbackArgument> fractional = { LuaCallbackArgument::Table(
        { LuaCallbackTableField::NumberIndex(1, 3.0), LuaCallbackTableField::NumberIndex(2, 4.5) }, {}) };
    REQUIRE(ReadUnsignedNumberTableArgument<std::uint32_t>(whole, 0).has_value());
    CHECK_FALSE(ReadUnsignedNumberTableArgument<std::uint32_t>(fractional, 0).has_value());
}

TEST_CASE("recorded optional integers default only when absent or nil", "[map][lua][numerics][map-lua-runtime-resolver]")
{
    using bahamut::lua::LuaCallbackArgument;
    using bahamut::map::ReadOptionalSignedArgument;
    using bahamut::map::ReadOptionalUnsignedArgument;

    const std::vector<LuaCallbackArgument> arguments = {
        LuaCallbackArgument::Number(4.0),
        LuaCallbackArgument::Nil(),
        LuaCallbackArgument::String("4"),
        LuaCallbackArgument::Number(0.25),
    };
    CHECK(ReadOptionalUnsignedArgument<std::uint32_t>(arguments, 0, 9U) == 4U);
    CHECK(ReadOptionalUnsignedArgument<std::uint32_t>(arguments, 1, 9U) == 9U);
    CHECK(ReadOptionalUnsignedArgument<std::uint32_t>(arguments, 4, 9U) == 9U);
    CHECK_FALSE(ReadOptionalUnsignedArgument<std::uint32_t>(arguments, 2, 9U).has_value());
    CHECK_FALSE(ReadOptionalUnsignedArgument<std::uint32_t>(arguments, 3, 9U).has_value());
    CHECK(ReadOptionalSignedArgument<std::int32_t>(arguments, 4, -1) == -1);
    CHECK_FALSE(ReadOptionalSignedArgument<std::int32_t>(arguments, 3, -1).has_value());
}

TEST_CASE("recorded calls with a wrong typed optional argument are rejected", "[map][lua][numerics][map-lua-runtime-resolver]")
{
    using bahamut::lua::LuaCallbackArgument;

    // The item add keeps its quantity default of 1 only when the argument is absent.
    const auto defaulted = bahamut::map::MakeItemPackageAddItemAction(
        MakeStatusCall("addItem", { LuaCallbackArgument::Number(0.0), LuaCallbackArgument::Number(8040001.0) }));
    REQUIRE(defaulted.has_value());
    CHECK(defaulted->quantity == 1U);
    CHECK_FALSE(bahamut::map::MakeItemPackageAddItemAction(
                    MakeStatusCall("addItem", { LuaCallbackArgument::Number(0.0), LuaCallbackArgument::Number(8040001.0), LuaCallbackArgument::String("2") }))
                    .has_value());
    CHECK_FALSE(bahamut::map::MakeItemPackageAddItemAction(
                    MakeStatusCall("addItem", { LuaCallbackArgument::Number(0.0), LuaCallbackArgument::Number(8040001.0), LuaCallbackArgument::Number(2.5) }))
                    .has_value());

    // A fractional maximum HP is rejected instead of truncated.
    CHECK_FALSE(bahamut::map::MakePlayerSetHpAction(
                    MakeStatusCall("setMaxHP", { LuaCallbackArgument::Number(75.75) }), 5U)
                    .has_value());

    // Status adds apply the same rule to tier and magnitude.
    constexpr std::uint32_t kCaster = 5U;
    CHECK_FALSE(bahamut::map::MakeStatusEffectAddAction(
                    MakeStatusCall("addStatusEffect", { LuaCallbackArgument::Number(223129.0), LuaCallbackArgument::Number(1.5) }), kCaster)
                    .has_value());
    CHECK_FALSE(bahamut::map::MakeStatusEffectAddAction(
                    MakeStatusCall("addStatusEffect", { LuaCallbackArgument::Number(223129.0), LuaCallbackArgument::Number(2.0), LuaCallbackArgument::String("9") }), kCaster)
                    .has_value());
    const auto nilTier = bahamut::map::MakeStatusEffectAddAction(
        MakeStatusCall("addStatusEffect", { LuaCallbackArgument::Number(223129.0), LuaCallbackArgument::Nil() }), kCaster);
    REQUIRE(nilTier.has_value());
    CHECK(nilTier->statusTier == 0U);

    // A fractional variable expiry is rejected, an absent one means no expiry.
    CHECK_FALSE(bahamut::map::MakePlayerSetVarAction(
                    MakeStatusCall("setCharVar", { LuaCallbackArgument::String("v"), LuaCallbackArgument::Number(1.0), LuaCallbackArgument::Number(2.5) }), kCaster)
                    .has_value());
    const auto noExpiry = bahamut::map::MakePlayerSetVarAction(
        MakeStatusCall("setCharVar", { LuaCallbackArgument::String("v"), LuaCallbackArgument::Number(1.0) }), kCaster);
    REQUIRE(noExpiry.has_value());
    CHECK(noExpiry->varExpiry == 0U);
}

namespace
{

using HandleArguments = std::vector<bahamut::lua::LuaHandleValue>;

// A rejected call is a nullopt result, which Lua sees as LUA_HANDLE_ARGUMENT.
bool HandleCallIsRejected(
    bahamut::map::MapLuaHandleResolver& resolver,
    std::uint32_t                       actorId,
    std::string_view                    method,
    const HandleArguments&              arguments)
{
    return !resolver.CallEntityMethod(bahamut::lua::LuaEntityKey{ actorId }, method, arguments).has_value();
}

} // namespace

TEST_CASE("Entity method calls reject wrong typed and fractional arguments", "[map][lua][numerics][map-lua-runtime-resolver]")
{
    auto                                              session = MakeSession();
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaDispatchContext               context{
        session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt
    };
    auto                  resolver = std::make_shared<bahamut::map::MapLuaHandleResolver>(std::move(context));
    bahamut::lua::LuaHost host(ScriptsRoot());
    host.SetHandleResolver(resolver);
    host.Handles().PushHandle(host.RawState(), bahamut::lua::LuaHandleKey::Entity(bahamut::lua::LuaEntityKey{ session.character->id }));
    lua_setglobal(host.RawState(), "player");
    sol::state_view lua(host.RawState());

    // Each row has a valid control, so a rejection cannot come from another method
    // that happens to fail, and each rejection must be the invalid-arguments error.
    const auto  checked = lua.safe_script(R"lua(
        local unpack = table.unpack or unpack
        local function invalidArguments(method, ...)
            local ok, err = pcall(player[method], player, ...)
            return not ok and type(err) == 'table' and err.kind == 'invalid_arguments' and err.code == 'LUA_HANDLE_ARGUMENT'
        end
        local rows = {
            { 'addMod', { 15, 1 }, { { '15', 1 }, { 15.5, 1 }, { 15, 1.5 }, { 15, '1' } } },
            { 'subtractMod', { 15, 1 }, { { 15, 0 / 0 } } },
            { 'addMP', { 1 }, { { 1.5 }, { '5' } } },
            { 'addHP', { 1 }, { { true } } },
            { 'setCharVar', { 'Counter', 1 }, { { 'Counter', 1.5 }, { 'Counter', 1, 2.5 }, { 'Counter', 1, '9' } } },
            { 'incrementCharVar', { 'Counter', 1 }, { { 'Counter', 0.5 }, { 'Counter', 'x' } } },
            { 'getCharVar', { 'Counter' }, { { 5 } } },
            { 'hasCommand', { 1 }, { { 1.5 } } },
            { 'hasItemEquippedInSlot', { 1, 1 }, { { 'a', 1 } } },
            { 'getItemPackage', { 0 }, { { 1.5 } } },
            { 'getQuest', { 110001 }, { { 110001.5 }, { true } } },
            { 'hasQuest', { 110001 }, { { 110001.5 }, { true } } },
            { 'getClassLevel', { 1 }, { { 'x' }, { 1.5 }, { true } } },
        }
        for _, row in ipairs(rows) do
            local method, valid, invalid = row[1], row[2], row[3]
            assert(pcall(player[method], player, unpack(valid)), method .. ' must accept its valid call')
            for _, arguments in ipairs(invalid) do
                assert(invalidArguments(method, unpack(arguments)), method .. ' must raise invalid_arguments')
            end
        end
    )lua",
                                          sol::script_pass_on_error);
    std::string failure;
    if (!checked.valid())
    {
        const sol::error error = checked;
        failure                = error.what();
    }
    INFO(failure);
    CHECK(checked.valid());
}

TEST_CASE("Character variable writes validate expiry and default the increment on every path", "[map][lua][numerics][map-lua-runtime-resolver]")
{
    auto                                              session = MakeSession();
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaDispatchContext               context{
        session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt
    };
    bahamut::map::MapLuaHandleResolver resolver(std::move(context));
    const std::uint32_t                id   = session.character->id;
    const auto                         read = [&]
    {
        return std::get<double>(resolver.CallEntityMethod({ id }, "getCharVar", HandleArguments{ "Counter" })->value);
    };

    // A rejected expiry leaves the projection untouched.
    CHECK(HandleCallIsRejected(resolver, id, "setCharVar", { "Counter", 4.0, 1.5 }));
    CHECK(HandleCallIsRejected(resolver, id, "setCharVar", { "Counter", 4.0, "60" }));
    CHECK(read() == 0.0);
    CHECK(resolver.CallEntityMethod({ id }, "setCharVar", HandleArguments{ "Counter", 4.0, 60.0 }).has_value());
    CHECK(read() == 4.0);

    // Omitted and nil deltas both add one, like the recorded decoder.
    CHECK(resolver.CallEntityMethod({ id }, "incrementCharVar", HandleArguments{ "Counter" }).has_value());
    CHECK(read() == 5.0);
    CHECK(resolver.CallEntityMethod({ id }, "incrementCharVar", HandleArguments{ "Counter", bahamut::lua::LuaHandleValue() }).has_value());
    CHECK(read() == 6.0);
    CHECK(HandleCallIsRejected(resolver, id, "incrementCharVar", { "Counter", 0.5 }));
    CHECK(read() == 6.0);
}

TEST_CASE("Class level and quest checks reject a malformed identifier", "[map][lua][numerics][map-lua-runtime-resolver]")
{
    auto                                              session = MakeSession();
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaDispatchContext               context{
        session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt
    };
    bahamut::map::MapLuaHandleResolver resolver(std::move(context));
    const std::uint32_t                id = session.character->id;

    const double active = std::get<double>(resolver.CallEntityMethod({ id }, "getClassLevel", HandleArguments{})->value);
    CHECK(std::get<double>(resolver.CallEntityMethod({ id }, "getClassLevel", HandleArguments{ bahamut::lua::LuaHandleValue() })->value) == active);
    CHECK(std::get<double>(resolver.CallEntityMethod({ id }, "getClassLevel", HandleArguments{ 0.0 })->value) == active);
    CHECK(HandleCallIsRejected(resolver, id, "getClassLevel", { "x" }));
    CHECK(HandleCallIsRejected(resolver, id, "getClassLevel", { 1.5 }));
    CHECK(HandleCallIsRejected(resolver, id, "getClassLevel", { 256.0 }));

    CHECK(resolver.CallEntityMethod({ id }, "hasQuest", HandleArguments{ 110001.0 }).has_value());
    CHECK(HandleCallIsRejected(resolver, id, "hasQuest", { 110001.5 }));
    CHECK(HandleCallIsRejected(resolver, id, "hasQuest", { true }));
}

TEST_CASE("Integer readers use an exclusive representable 64-bit bound", "[map][lua][numerics][map-lua-runtime-resolver]")
{
    using bahamut::lua::LuaCallbackArgument;
    constexpr double two63 = 9223372036854775808.0;
    constexpr double two64 = 18446744073709551616.0;

    CHECK_FALSE(bahamut::map::IsIntegerInRange<std::uint64_t>(two64));
    CHECK(bahamut::map::IsIntegerInRange<std::uint64_t>(two64 - 4096.0));
    CHECK_FALSE(bahamut::map::IsIntegerInRange<std::int64_t>(two63));
    CHECK(bahamut::map::IsIntegerInRange<std::int64_t>(-two63));
    CHECK_FALSE(bahamut::map::IsIntegerInRange<std::int64_t>(-two63 - 2048.0));
    CHECK_FALSE(bahamut::map::IsIntegerInRange<std::uint32_t>(4294967296.0));
    CHECK(bahamut::map::IsIntegerInRange<std::uint32_t>(4294967295.0));
    CHECK_FALSE(bahamut::map::IsIntegerInRange<std::uint16_t>(-1.0));

    const std::vector<LuaCallbackArgument> arguments = {
        LuaCallbackArgument::Number(two64),
        LuaCallbackArgument::Number(two64 - 4096.0),
        LuaCallbackArgument::Number(two63),
        LuaCallbackArgument::Number(-two63),
    };
    CHECK_FALSE(bahamut::map::ReadUnsignedNumberArgument<std::uint64_t>(arguments, 0).has_value());
    CHECK(bahamut::map::ReadUnsignedNumberArgument<std::uint64_t>(arguments, 1).has_value());
    CHECK_FALSE(bahamut::map::ReadSignedNumberArgument<std::int64_t>(arguments, 2).has_value());
    CHECK(bahamut::map::ReadSignedNumberArgument<std::int64_t>(arguments, 3).has_value());
}

TEST_CASE("Item package grants reject malformed quantity and quality arguments", "[map][lua][numerics][map-lua-runtime-resolver]")
{
    using bahamut::lua::LuaCallbackArgument;
    using bahamut::lua::LuaCallbackTableField;

    const auto ids   = LuaCallbackArgument::Table({ LuaCallbackTableField::NumberIndex(1, 3000001.0), LuaCallbackTableField::NumberIndex(2, 3000002.0) }, {});
    const auto some  = LuaCallbackArgument::Table({ LuaCallbackTableField::NumberIndex(1, 4.0) }, {});
    const auto bad   = LuaCallbackArgument::Table({ LuaCallbackTableField::NumberIndex(1, 4.0), LuaCallbackTableField::NumberIndex(2, 1.5) }, {});
    const auto words = LuaCallbackArgument::Table({ LuaCallbackTableField::NumberIndex(1, 4.0), LuaCallbackTableField::Number("two", 2.0) }, {});

    const auto make = [&](std::vector<LuaCallbackArgument> extra)
    {
        std::vector<LuaCallbackArgument> arguments = { LuaCallbackArgument::Number(0.0), ids };
        arguments.insert(arguments.end(), extra.begin(), extra.end());
        return bahamut::map::MakeItemPackageAddItemsAction(MakeStatusCall("addItems", std::move(arguments)));
    };

    const auto defaulted = make({});
    REQUIRE(defaulted.has_value());
    CHECK(defaulted->batchQuantities == std::vector<std::uint32_t>{ 1U, 1U });
    CHECK(defaulted->batchQualities == std::vector<std::uint16_t>{ 1U, 1U });

    const auto nilTables = make({ LuaCallbackArgument::Nil(), LuaCallbackArgument::Nil() });
    REQUIRE(nilTables.has_value());
    CHECK(nilTables->batchQuantities == std::vector<std::uint32_t>{ 1U, 1U });

    // A missing element defaults; a malformed one rejects the whole grant.
    const auto partial = make({ some });
    REQUIRE(partial.has_value());
    CHECK(partial->batchQuantities == std::vector<std::uint32_t>{ 4U, 1U });
    CHECK_FALSE(make({ bad }).has_value());
    CHECK_FALSE(make({ words }).has_value());
    CHECK_FALSE(make({ LuaCallbackArgument::Number(5.0) }).has_value());
    CHECK_FALSE(make({ some, LuaCallbackArgument::String("2") }).has_value());
    CHECK_FALSE(make({ some, bad }).has_value());
}

TEST_CASE("Live item package grants reject present malformed arguments", "[map][lua][numerics][map-lua-runtime-resolver]")
{
    using bahamut::lua::LuaHandleValue;
    auto                                              session = MakeSession();
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaDispatchContext               context{
        session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt
    };
    bahamut::map::MapLuaHandleResolver resolver(std::move(context));
    const std::uint32_t                id      = session.character->id;
    const std::string                  addItem = std::string("itemPackages") + '\x1f' + "0" + '\x1f' + "addItem";
    const std::string                  addMany = std::string("itemPackages") + '\x1f' + "0" + '\x1f' + "addItems";
    const auto                         ids     = LuaHandleValue::Table({}, { { 1, 3000001.0 } });

    // An absent item id keeps the status code; a present malformed one is rejected.
    const auto missing = resolver.CallEntityMethod({ id }, addItem, HandleArguments{});
    REQUIRE(missing.has_value());
    CHECK(std::get<double>(missing->value) == 3.0);
    CHECK(HandleCallIsRejected(resolver, id, addItem, { "x" }));
    CHECK(HandleCallIsRejected(resolver, id, addItem, { 3000001.5 }));
    CHECK(HandleCallIsRejected(resolver, id, addItem, { 3000001.0, "2" }));
    CHECK(HandleCallIsRejected(resolver, id, addItem, { 3000001.0, 1.0, 65536.0 }));

    const auto missingBatch = resolver.CallEntityMethod({ id }, addMany, HandleArguments{});
    REQUIRE(missingBatch.has_value());
    CHECK(std::get<double>(missingBatch->value) == 3.0);
    CHECK(HandleCallIsRejected(resolver, id, addMany, { "x" }));
    CHECK(HandleCallIsRejected(resolver, id, addMany, { ids, 5.0 }));
    CHECK(HandleCallIsRejected(resolver, id, addMany, { ids, LuaHandleValue(), "q" }));
    CHECK(resolver.CallEntityMethod({ id }, addMany, HandleArguments{ ids, LuaHandleValue(), LuaHandleValue() }).has_value());
}

TEST_CASE("Crafting result item treats an omitted and a nil quality alike", "[map][lua][numerics][map-lua-runtime-resolver]")
{
    using bahamut::lua::LuaHandleValue;
    auto                                              session = MakeSession();
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    std::vector<bahamut::map::MapLuaRecipeEntry>      recipes(1);
    recipes[0].id           = 7;
    recipes[0].resultItemId = 10011178;
    bahamut::map::MapLuaDispatchContext context{
        session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt
    };
    context.recipes = recipes;
    bahamut::map::MapLuaHandleResolver resolver(std::move(context));
    const std::uint32_t                id = session.character->id;

    const auto result = [&](const HandleArguments& arguments)
    {
        return resolver.CallEntityMethod({ id }, "getCraftingResultItemId", arguments);
    };
    const auto omitted = result({ 7.0 });
    const auto nilled  = result({ 7.0, LuaHandleValue() });
    REQUIRE(omitted.has_value());
    REQUIRE(nilled.has_value());
    CHECK(std::get<double>(omitted->value) == std::get<double>(nilled->value));
    CHECK(std::get<double>(omitted->value) == 10011159.0);
    CHECK(std::get<double>(result({ 7.0, 1.0 })->value) == 10011178.0);
    CHECK_FALSE(result({ 7.0, "1" }).has_value());
}

TEST_CASE("pushActionResult defaults only an absent or nil amount", "[map][lua][numerics][map-lua-runtime-resolver]")
{
    using bahamut::lua::LuaCallbackArgument;
    constexpr double target = 5.0;

    const auto absent = bahamut::map::MakePushActionResultAction(MakeStatusCall("pushActionResult", { LuaCallbackArgument::Number(target) }));
    REQUIRE(absent.has_value());
    CHECK(absent->actionAmount == 0U);
    const auto nilled = bahamut::map::MakePushActionResultAction(MakeStatusCall("pushActionResult", { LuaCallbackArgument::Number(target), LuaCallbackArgument::Nil() }));
    REQUIRE(nilled.has_value());
    CHECK(nilled->actionAmount == 0U);
    const auto given = bahamut::map::MakePushActionResultAction(MakeStatusCall("pushActionResult", { LuaCallbackArgument::Number(target), LuaCallbackArgument::Number(75.0) }));
    REQUIRE(given.has_value());
    CHECK(given->actionAmount == 75U);

    for (const LuaCallbackArgument& invalid : { LuaCallbackArgument::Number(1.5), LuaCallbackArgument::Number(-1.0), LuaCallbackArgument::Number(65536.0), LuaCallbackArgument::String("5") })
    {
        CHECK_FALSE(bahamut::map::MakePushActionResultAction(MakeStatusCall("pushActionResult", { LuaCallbackArgument::Number(target), invalid })).has_value());
    }
}

TEST_CASE("Crafting quality entity methods default only for an absent or nil argument", "[map][lua][numerics][map-lua-runtime-resolver]")
{
    using bahamut::lua::LuaHandleValue;
    auto                                              session = MakeSession();
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaDispatchContext               context{
        session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt
    };
    bahamut::map::MapLuaHandleResolver resolver(std::move(context));
    const std::uint32_t                id = session.character->id;

    const auto bonus = [&](const HandleArguments& arguments)
    {
        return resolver.CallEntityMethod({ id }, "getCraftingQualityExperienceBonusPercent", arguments);
    };
    CHECK(bonus({}).has_value());
    CHECK(bonus({ LuaHandleValue() }).has_value());
    CHECK(bonus({ 3.0 }).has_value());
    CHECK_FALSE(bonus({ "3" }).has_value());
    CHECK_FALSE(bonus({ 2.5 }).has_value());
    CHECK_FALSE(bonus({ std::numeric_limits<double>::infinity() }).has_value());

    const auto attribute = [&](const HandleArguments& arguments)
    {
        return resolver.CallEntityMethod({ id }, "getCraftingQualityAttribute", arguments);
    };
    CHECK(attribute({}).has_value());
    CHECK(attribute({ LuaHandleValue() }).has_value());
    CHECK_FALSE(attribute({ "2" }).has_value());
    CHECK_FALSE(attribute({ 1.5 }).has_value());
}

TEST_CASE("Status setDuration rejects a value the stored width cannot hold in milliseconds", "[map][lua][numerics][map-lua-runtime-resolver]")
{
    using bahamut::lua::LuaHandleValue;
    bahamut::map::MapSession   session = MakeSession();
    bahamut::map::StatusEffect effect;
    effect.id         = bahamut::map::ToEffectId(23129);
    effect.durationMs = 1000;
    session.statusEffects.Add(effect);
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaDispatchContext               context{
        session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt
    };
    bahamut::map::MapLuaHandleResolver resolver(std::move(context));
    const bahamut::lua::LuaStatusKey   key{ session.character->id, 223129 };
    const auto                         set = [&](const LuaHandleValue& value)
    {
        return resolver.CallStatusMethod(key, "setDuration", std::array<LuaHandleValue, 1>{ value });
    };

    CHECK(set(LuaHandleValue(4294967.0)).has_value());
    for (const LuaHandleValue& invalid : { LuaHandleValue(4294968.0),
                                           LuaHandleValue(-1.0),
                                           LuaHandleValue(1.5),
                                           LuaHandleValue(std::numeric_limits<double>::infinity()),
                                           LuaHandleValue("5"),
                                           LuaHandleValue() })
    {
        CHECK_FALSE(set(invalid).has_value());
    }
    CHECK(resolver.StatusUpdateIntents().size() == 1);
}

TEST_CASE("Item package addItems rejects a fractional table element", "[map][lua][numerics][map-lua-runtime-resolver]")
{
    using bahamut::lua::LuaHandleValue;
    auto                                              session = MakeSession();
    std::vector<bahamut::map::MapLuaStaticActorEntry> actors;
    bahamut::map::MapLuaDispatchContext               context{
        session, session.zoneId, 1, 0, std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), std::span<const bahamut::map::MapLuaStaticActorEntry>(actors), {}, {}, std::nullopt
    };
    bahamut::map::MapLuaHandleResolver resolver(std::move(context));
    const std::uint32_t                id            = session.character->id;
    const std::string                  method        = std::string("itemPackages") + '\x1f' + "0" + '\x1f' + "addItems";
    const auto                         ids           = LuaHandleValue::Table({}, { { 1, 3000001.0 }, { 2, 3000002.0 } });
    const auto                         badIds        = LuaHandleValue::Table({}, { { 1, 3000001.0 }, { 2, 3000002.5 } });
    const auto                         quantities    = LuaHandleValue::Table({}, { { 1, 2.0 }, { 2, 3.0 } });
    const auto                         badQuantities = LuaHandleValue::Table({}, { { 1, 2.0 }, { 2, 3.5 } });

    CHECK(resolver.CallEntityMethod({ id }, method, HandleArguments{ ids, quantities }).has_value());
    CHECK(HandleCallIsRejected(resolver, id, method, { badIds, quantities }));
    CHECK(HandleCallIsRejected(resolver, id, method, { ids, badQuantities }));
}
