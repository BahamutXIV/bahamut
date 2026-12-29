// Parse the wire enum before Windows headers can remap SendMessage.
#include "harness/starter_actions.h"
#include "protocol/opcodes.h"

#include "harness/test_application.h"
#include "harness/test_game_messages.h"
#include "harness/test_player.h"
#include "item_change_saves.h"
#include "map/map_runtime_inventory.h"
#include "map/map_runtime_movement.h"
#include "map_lua_runtime_tests_common.h"
#include "map_runtime_tests_common.h"

#include "actor/script/script_actors.h"
#include "crafting/crafting_facility.h"
#include "crafting/recipe_support.h"
#include "protocol/game/support/lua_params.h"

#include "common/db/fake_database.h"
#include "common/db/keyed_fake_database.h"
#include "guildleve_journal.h"
#include "guildleve_publisher_data.h"
#include "guildleve_schedule.h"
#include "inventory/guildleve_items.h"
#include "inventory/item_package.h"
#include "inventory/item_persistence.h"
#include "inventory/repair.h"
#include "lua/items.h"
#include "lua/lua_handle_resolver.h"
#include "lua/lua_host.h"
#include "lua/lua_host_runtime.h"
#include "map_settings.h"
#include "map_static_data.h"
#include "protocol/game/s2c/0x0003_send_message.h"
#include "protocol/game/s2c/game_message_variants.h"
#include "protocol/game/s2c/inventory_list.h"
#include "settings.h"
#include "zone/zone_registry.h"
#include <algorithm>
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <charconv>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <ctime>
#include <functional>
#include <future>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <sol/sol.hpp>
#include <stdexcept>
#include <tuple>

#ifdef SendMessage
#undef SendMessage
#endif

namespace
{

namespace fixtures = bahamut::test::map_lua_runtime;
using bahamut::map::MapLuaRuntimeActionArgument;
using bahamut::map::MapLuaRuntimeActionArgumentType;
using bahamut::map::ScriptActorSpawnDefinition;
using bahamut::test::EventCallResult;
using bahamut::test::TestApplication;
using bahamut::test::TestPlayer;

constexpr std::uint32_t kSessionId              = 0x100;
constexpr std::uint32_t kDftSea                 = bahamut::map::kStaticActorIdBase | 110540U;
constexpr std::uint32_t kDftFst                 = bahamut::map::kStaticActorIdBase | 110541U;
constexpr std::uint32_t kForbiddenLove          = 110664U;
constexpr std::uint32_t kForbiddenLoveActor     = bahamut::map::kStaticActorIdBase | kForbiddenLove;
constexpr std::uint32_t kHearingConfession      = 110763U;
constexpr std::uint32_t kHearingConfessionActor = bahamut::map::kStaticActorIdBase | kHearingConfession;

struct ExpectedNpc
{
    std::uint32_t zoneId;
    const char*   name;
    std::uint32_t classId;
    std::uint32_t displayId;
    const char*   defaultEvent = nullptr;
};

constexpr std::array<ExpectedNpc, 18> kReportedNpcs = { {
    { 155U, "L'tandhaa", 1000431U, 1900099U, "defaultTalkWithLtandhaa_001" },
    { 206U, "Powle", 1000238U, 1000029U, "defaultTalkWithPowle_001" },
    { 206U, "Aunillie", 1000410U, 1300028U, "defaultTalkWithAunillie_001" },
    { 206U, "Elyn", 1000411U, 1100294U, "defaultTalkWithElyn_001" },
    { 206U, "Ryd", 1000412U, 1000414U, "defaultTalkWithRyd_001" },
    { 206U, "Louisoix", 1060022U, 2700013U, "defaultTalkLouisoix_001" },
    { 206U, "Biddy", 1000737U, 1100121U, "defaultTalkWithBiddy_001" },
    { 206U, "Gugula", 1000513U, 1500077U, "defaultTalkWithGugula_001" },
    { 150U, "Manine", 1500068U, 1300085U },
    { 150U, "Ayled", 1500094U, 1100050U },
    { 150U, "Garthrite", 1500258U, 1100074U },
    { 150U, "Gerraldieux", 1600061U, 1200051U },
    { 154U, "Wawaramu", 1001614U, 1400199U, "defaultTalkWithWawaramu_001" },
    { 154U, "Chamberliaux", 1001610U, 1200038U, "defaultTalkWithChamberliaux_001" },
    { 154U, "Xbhowaqi", 1001613U, 1900102U, "defaultTalkWithXbhowaqi_001" },
    { 154U, "Gc_1001628", 1001628U, 1100167U, "defaultTalkWithAilith_001" },
    { 154U, "Keketo", 1001346U, 1500041U, "defaultTalkWithKeketo_001" },
    { 154U, "Ethelinda", 1001352U, 1100071U },
} };

// Operands that follow the callback name; nullopt is a Lua nil.
struct ExpectedDefaultTalk
{
    std::uint32_t                            zoneId;
    const char*                              name;
    std::uint32_t                            classId;
    std::uint32_t                            defaultActor;
    const char*                              callback;
    std::vector<std::optional<std::int32_t>> operands;
    std::uint32_t                            completedQuest = 0U;
};

ScriptActorSpawnDefinition PublicNpc(std::uint32_t zoneId, const std::string& name)
{
    const auto actors = bahamut::test::ProductionActorSpawnDefinitions(zoneId);
    const auto actor  = std::find_if(actors.begin(), actors.end(), [&name](const auto& entry)
                                     {
                                        return entry.uniqueId == name && entry.privateAreaName.empty();
                                     });
    REQUIRE(actor != actors.end());
    REQUIRE(actor->actorId == bahamut::test::ProductionScriptActorId(zoneId, name));
    return *actor;
}

bahamut::map::CharacterCore MatureCharacter(
    std::uint32_t                          zoneId,
    const bahamut::map::CharacterPosition& position,
    std::uint8_t                           mainSkill = static_cast<std::uint8_t>(bahamut::ClassId::Thm))
{
    bahamut::test::PlayerSpec spec;
    spec.zoneId          = zoneId;
    spec.position        = position;
    spec.name            = "Npc Fixture";
    spec.mainSkill       = mainSkill;
    spec.mainSkillLevel  = 50U;
    spec.completedQuests = { 110005U };
    auto character       = bahamut::test::MakeTestCharacter(spec);
    character.playTime   = 3600U;
    return character;
}

bahamut::map::MapSession& Session(TestApplication& app)
{
    auto* session = app.Runtime().Sessions().GetSession(kSessionId);
    REQUIRE(session != nullptr);
    REQUIRE(session->character.has_value());
    return *session;
}

void CompleteZoneIn(TestApplication& app)
{
    const auto packet = BuildZoneInCompletePacket(kSessionId, 0U);
    REQUIRE(packet.has_value());
    const auto result = fixtures::ProcessClientSubPacket(app.Runtime(), *packet);
    INFO(bahamut::map::ToString(result.error));
    REQUIRE(result.Succeeded());
    REQUIRE(Session(app).zoneInComplete);
}

void Login(TestApplication& app, bahamut::map::CharacterCore character)
{
    app.RegisterCharacter(std::move(character));
    TestPlayer player(app, kSessionId);
    const auto login = player.Login();
    INFO(login.errorName);
    REQUIRE(login.succeeded);
    REQUIRE(Session(app).loginReady);
    CompleteZoneIn(app);
    REQUIRE_FALSE(Session(app).eventCoroutineWait.has_value());
}

bahamut::map::MapRuntimeResult MoveTo(
    TestApplication&                       app,
    const bahamut::map::CharacterPosition& position)
{
    const auto packet = BuildPositionUpdatePacket(kSessionId,
                                                  static_cast<float>(position.x),
                                                  static_cast<float>(position.y),
                                                  static_cast<float>(position.z),
                                                  static_cast<float>(position.rotation),
                                                  0U);
    REQUIRE(packet.has_value());
    auto result = fixtures::ProcessClientSubPacket(app.Runtime(), *packet);
    INFO(bahamut::map::ToString(result.error));
    REQUIRE(result.Succeeded());
    return result;
}

void TargetNpc(TestApplication& app, std::uint32_t actorId)
{
    bahamut::protocol::ByteWriter payload(8U);
    REQUIRE(payload.WriteUInt32(actorId));
    REQUIRE(payload.WriteUInt32(bahamut::protocol::map::kSetTargetNoAttackTarget));
    const auto packet = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::SetTarget),
        kSessionId,
        payload.Bytes());
    REQUIRE(packet.has_value());
    REQUIRE(fixtures::ProcessClientSubPacket(app.Runtime(), *packet).Succeeded());
    REQUIRE(Session(app).currentTarget == actorId);
}

std::string FixedString(const std::vector<std::uint8_t>& payload, std::size_t offset)
{
    REQUIRE(payload.size() >= offset + 0x20U);
    const auto first = payload.begin() + static_cast<std::ptrdiff_t>(offset);
    const auto last  = std::find(first, first + 0x20U, std::uint8_t{ 0 });
    return std::string(first, last);
}

bool HasCallPacket(const EventCallResult& result, std::string_view functionName)
{
    return std::any_of(result.clientSends.begin(), result.clientSends.end(), [functionName](const auto& packet)
                       {
                           return packet.opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::RunEventFunction) &&
                                  FixedString(packet.payload, 0x29U) == functionName;
                       });
}

bool HasCall(const EventCallResult& result, std::string_view functionName)
{
    INFO(result.errorName);
    REQUIRE(result.succeeded);
    return HasCallPacket(result, functionName);
}

std::vector<MapLuaRuntimeActionArgument> Call(
    const EventCallResult& result,
    std::string_view       functionName)
{
    INFO(result.errorName);
    REQUIRE(result.succeeded);
    const auto packet = std::find_if(result.clientSends.begin(), result.clientSends.end(), [functionName](const auto& entry)
                                     {
                                         return entry.opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::RunEventFunction) &&
                                                FixedString(entry.payload, 0x29U) == functionName;
                                     });
    REQUIRE(packet != result.clientSends.end());
    const auto decoded = bahamut::map::DecodeLuaParams(
        std::span<const std::uint8_t>(packet->payload).subspan(0x49U));
    REQUIRE(decoded.Succeeded());
    return decoded.arguments;
}

void CheckActor(const MapLuaRuntimeActionArgument& argument, std::uint32_t actorId)
{
    CHECK(argument.type == MapLuaRuntimeActionArgumentType::ActorId);
    CHECK(argument.actorId == actorId);
}

void CheckDelegate(const EventCallResult& result, std::uint32_t actorId, std::string_view callback)
{
    const auto arguments = Call(result, "delegateEvent");
    REQUIRE(arguments.size() == (actorId == kDftFst ? 6U : 3U));
    CheckActor(arguments[0], kSessionId);
    CheckActor(arguments[1], actorId);
    CHECK(arguments[2].type == MapLuaRuntimeActionArgumentType::String);
    CHECK(arguments[2].stringValue == callback);
    for (std::size_t index = 3; index < arguments.size(); ++index)
    {
        CHECK(arguments[index].type == MapLuaRuntimeActionArgumentType::Nil);
    }
}

void CheckClosed(TestApplication& app, const EventCallResult& result)
{
    INFO(result.errorName);
    REQUIRE(result.succeeded);
    CHECK(std::any_of(result.clientSends.begin(), result.clientSends.end(), [](const auto& packet)
                      {
                          return packet.opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::EndEvent);
                      }));
    CHECK(Session(app).currentEventOwner == 0U);
    CHECK_FALSE(Session(app).eventCoroutineWait.has_value());
}

std::uint32_t ItemCount(TestApplication& app, std::uint32_t itemId)
{
    std::uint32_t count = 0;
    for (const auto& package : Session(app).character->itemPackages)
    {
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

void AddGil(bahamut::map::CharacterCore& character, std::uint32_t quantity)
{
    auto package = std::find_if(character.itemPackages.begin(), character.itemPackages.end(), [](const auto& entry)
                                {
                                    return entry.packageId == bahamut::map::kCharacterItemPackageCurrencyCrystals;
                                });
    REQUIRE(package != character.itemPackages.end());
    package->items.push_back(fixtures::MakeInventoryItem(0U, 1000001U, quantity));
}

void AddFireShards(bahamut::map::CharacterCore& character, std::uint32_t quantity)
{
    auto package = std::find_if(character.itemPackages.begin(), character.itemPackages.end(), [](const auto& entry)
                                {
                                    return entry.packageId == bahamut::map::kCharacterItemPackageCurrencyCrystals;
                                });
    REQUIRE(package != character.itemPackages.end());
    package->items.push_back(fixtures::MakeInventoryItem(0U, 1000003U, quantity));
}

EventCallResult StartTalk(TestPlayer& player, std::uint32_t actorId)
{
    return player.StartEvent(actorId, "talkDefault", 1U);
}

EventCallResult Reply(TestPlayer& player, std::initializer_list<std::int32_t> values = {})
{
    return player.UpdateEvent(0U, std::nullopt, fixtures::LuaNumberTail(values));
}

// confirmRepairItem answers one Boolean, not a number.
EventCallResult AnswerRepair(TestPlayer& player, bool accepted)
{
    std::vector<std::uint8_t> tail;
    bahamut::protocol::game::support::AppendLuaBoolean(tail, accepted);
    bahamut::protocol::game::support::AppendLuaEnd(tail);
    return player.UpdateEvent(0U, std::nullopt, tail);
}

// The operands of each NPC repair line, in send order: item id, quality and percent restored.
std::vector<std::array<double, 3>> RepairLines(const EventCallResult& result)
{
    std::vector<std::array<double, 3>> lines;
    for (const auto& send : result.clientSends)
    {
        const auto view = bahamut::test::ReadGameMessage(send);
        if (!view || view->textId != 40125)
        {
            continue;
        }
        const auto decoded = bahamut::map::DecodeLuaParams(std::span<const std::uint8_t>(send.payload).subspan(view->paramsOffset));
        REQUIRE(decoded.Succeeded());
        REQUIRE(decoded.arguments.size() == 3U);
        lines.push_back({ decoded.arguments[0].numberValue, decoded.arguments[1].numberValue, decoded.arguments[2].numberValue });
    }
    return lines;
}

// The percent an NPC repair restores to an item seeded at durability 500.
double RestoredPercent(std::uint32_t itemId)
{
    bahamut::map::QueryItems repository;
    const auto               catalog = repository.GetItems();
    REQUIRE(catalog.Succeeded());
    const auto found = std::find_if(catalog.entries.begin(), catalog.entries.end(), [itemId](const auto& item)
                                    {
                                        return item.itemId == itemId;
                                    });
    REQUIRE(found != catalog.entries.end());
    return 100.0 - static_cast<double>(50000U / found->durability);
}

void CheckChooser(const EventCallResult& result, bool offersQuest)
{
    const auto arguments = Call(result, "switchEvent");
    REQUIRE(arguments.size() == 7U);
    CheckActor(arguments[0], offersQuest ? kForbiddenLoveActor : kDftFst);
    if (offersQuest)
    {
        CheckActor(arguments[1], kDftFst);
    }
    else
    {
        CHECK(arguments[1].type == MapLuaRuntimeActionArgumentType::Nil);
    }
    CHECK(arguments[2].type == MapLuaRuntimeActionArgumentType::Nil);
    CHECK(arguments[3].type == MapLuaRuntimeActionArgumentType::Nil);
    CHECK(arguments[4].numberValue == 1.0);
    CHECK(arguments[5].numberValue == 1.0);
}

} // namespace

TEST_CASE("reported NPC catalog identities retain public and story scope", "[map][lua][npc][database][npc-interaction]")
{
    bahamut::lua::LuaHost host(std::filesystem::path("scripts"));
    REQUIRE(host.StartupSucceeded());
    // Actor zone names are client identifiers, not script folder names.
    for (const auto* zone : { "Gridania", "South_Shroud" })
    {
        CAPTURE(zone);
        const auto loaded = host.ExecuteScriptFile(std::filesystem::path("scripts") / "zones" / zone / "DefaultActions.lua");
        INFO(loaded.message);
        REQUIRE(loaded.Succeeded());
    }
    sol::state_view state(host.RawState());
    const auto      reader = state.safe_script(R"lua(
        return function(zoneId, name)
            local definition = bahamut.npc.lookup(zoneId, name)
            assert(type(definition) == 'table', 'NPC lookup returned no definition')
            local talk = definition.defaultTalk
            assert(type(talk) == 'table', 'NPC definition has no defaultTalk')
            assert(type(talk.actor) == 'string', 'NPC defaultTalk actor must be a string')
            assert(type(talk.eventName) == 'string', 'NPC defaultTalk eventName must be a string')
            return talk.actor, talk.eventName
        end
    )lua",
                                               sol::script_pass_on_error);
    if (!reader.valid())
    {
        const sol::error error = reader;
        FAIL(error.what());
    }
    REQUIRE(reader.get_type() == sol::type::function);
    const auto readDefault  = reader.get<sol::protected_function>();
    const auto checkDefault = [&readDefault](std::uint32_t zoneId, const char* name, const char* eventName)
    {
        CAPTURE(zoneId, name);
        const auto result = readDefault(zoneId, name);
        if (!result.valid())
        {
            const sol::error error = result;
            FAIL(error.what());
        }
        REQUIRE(result.return_count() == 2);
        REQUIRE(result.get_type(0) == sol::type::string);
        REQUIRE(result.get_type(1) == sol::type::string);
        CHECK(result.get<std::string>(0) == "DftFst");
        CHECK(result.get<std::string>(1) == eventName);
    };
    for (const auto& expected : kReportedNpcs)
    {
        CAPTURE(expected.name);
        const auto actor = PublicNpc(expected.zoneId, expected.name);
        CHECK(actor.actorClassId == expected.classId);
        CHECK(actor.displayNameId == expected.displayId);
        CHECK(actor.zoneId == expected.zoneId);
        CHECK(actor.privateAreaName.empty());
        CHECK_FALSE(actor.customDisplayName.has_value());
        CHECK(bahamut::map::ZoneIdFromNpcActorId(actor.actorId) == expected.zoneId);
        if (expected.defaultEvent != nullptr)
        {
            checkDefault(expected.zoneId, expected.name, expected.defaultEvent);
        }
    }

    checkDefault(154U, "Ethelinda", "defaultTalkWithEthelinda_001");

    const auto publicLtandhaa  = PublicNpc(155U, "L'tandhaa");
    const auto privateLtandhaa = bahamut::test::ProductionScriptActorId(
        155U, "Man0g0_Ltandhaa", "PrivateAreaMasterPast", 1U);
    REQUIRE(privateLtandhaa != 0U);
    CHECK(privateLtandhaa != publicLtandhaa.actorId);
    for (const auto& name : { "Biddy", "Gugula" })
    {
        const auto privateActor = bahamut::test::ProductionScriptActorId(
            206U, std::string("Man0g1_") + name + "_Echo", "PrivateAreaMasterPast", 0U);
        REQUIRE(privateActor != 0U);
        CHECK(privateActor != PublicNpc(206U, name).actorId);
    }

    // Their Finest Hour's amphitheatre Papalymo stands only in its instance.
    CHECK(bahamut::test::ProductionScriptActorId(206U, "Com0g5_Papalymo_City") == 0U);
    CHECK(bahamut::test::ProductionScriptActorId(206U, "Com0g5_Papalymo_City", "PrivateAreaMasterPast", 13U) != 0U);

    // An Officer and a Wise Man's clearing pair and fence stand only in the zone 130 instance,
    // and its Bridge cast only in the zone 140 instance.
    for (const auto* name : { "Com0l5_Merlwyb", "Com0l5_Urianger", "Com0l5_Clearing_Privarea_Exit" })
    {
        CAPTURE(name);
        CHECK(bahamut::test::ProductionScriptActorId(130U, name) == 0U);
        CHECK(bahamut::test::ProductionScriptActorId(130U, name, "PrivateAreaMasterPast", 1U) != 0U);
    }
    for (const auto* name : { "Com0l5_Yshtola_Bridge", "Com0l5_Tattooed_Pirate", "Com0l5_Hot_Headed_Pirate", "Com0l5_Slaiboli", "Com0l5_Syhrdaeg" })
    {
        CAPTURE(name);
        CHECK(bahamut::test::ProductionScriptActorId(140U, name) == 0U);
        CHECK(bahamut::test::ProductionScriptActorId(140U, name, "PrivateAreaMasterPast", 1U) != 0U);
        CHECK(bahamut::test::ProductionScriptActorId(134U, name, "PrivateAreaMasterPast", 0U) == 0U);
    }
}

TEST_CASE("production NPC defaults delegate exact callbacks and reopen", "[map][lua][npc][database][npc-interaction]")
{
    for (const auto& expected : kReportedNpcs)
    {
        // PopulaceStandard and Louisoix's zone script have distinct dispatch paths.
        if (std::string_view(expected.name) != "Powle" && std::string_view(expected.name) != "Louisoix")
        {
            continue;
        }
        CAPTURE(expected.name);
        const auto      actor = PublicNpc(expected.zoneId, expected.name);
        TestApplication app{ bahamut::test::ProductionMapStaticData() };
        auto            character = MatureCharacter(expected.zoneId, actor.position);
        character.completedQuests.push_back(kHearingConfession);
        Login(app, std::move(character));
        TestPlayer player(app, kSessionId);
        CheckDelegate(StartTalk(player, actor.actorId), kDftFst, expected.defaultEvent);
        CHECK(Session(app).currentEventOwner == actor.actorId);
        CheckClosed(app, Reply(player, { -1 }));
        CheckDelegate(StartTalk(player, actor.actorId), kDftFst, expected.defaultEvent);
        CheckClosed(app, Reply(player));
        CheckDelegate(StartTalk(player, actor.actorId), kDftFst, expected.defaultEvent);
        CheckClosed(app, Reply(player));
    }
}

TEST_CASE("production default dialogues carry their operands and cover every supported placement", "[map][lua][npc][database][npc-interaction]")
{
    static const std::vector<ExpectedDefaultTalk> kDefaults = {
        // Trailing operands the client's default callbacks declare beyond the
        // three plain-string defaults.
        { 155U, "Nonco_Menanco", 1000430U, kDftFst, "defaultTalkWithNoncomananco_001", { 21 } },
        { 150U, "Jajajbygo", 1000669U, kDftFst, "defaultTalkWithJajajbygo_001", { 20 } },
        { 150U, "Pepeli", 1000670U, kDftFst, "defaultTalkWithPepeli_001", { 20 } },
        { 151U, "Gerolt", 1060043U, kDftFst, "defaultTalkWithLegendBsm_001", { 1 } },
        // Explicit two-operand control; Seeing the Seers is completed so the
        // actor offers no quest.
        { 206U, "Kinnison", 1001430U, kDftFst, "defaultTalkWithKinnison_001", { -1, -1 }, 110674U },
        // Public placements that had no default mapping.
        { 129U, "Pack_Chocobo", 1500228U, kDftSea, "defaultTalkCaravanChocoboLim_001", { std::nullopt, std::nullopt, std::nullopt } },
        { 130U, "Pack_Chocobo", 1500228U, kDftSea, "defaultTalkCaravanChocoboLim_001", { std::nullopt, std::nullopt, std::nullopt } },
        { 135U, "Storm_Commander_Alain_Brooks", 1001833U, kDftSea, "defaultTalkWithAlain_001", { std::nullopt, std::nullopt, std::nullopt } },
        { 152U, "Serpent_Commander_Vorsaile", 1001835U, kDftFst, "defaultTalkWithVorsaile_001", { std::nullopt, std::nullopt, std::nullopt } },
    };

    for (const auto& expected : kDefaults)
    {
        CAPTURE(expected.zoneId, expected.name);
        const auto actor = PublicNpc(expected.zoneId, expected.name);
        CHECK(actor.actorClassId == expected.classId);
        TestApplication app{ bahamut::test::ProductionMapStaticData() };
        auto            character = MatureCharacter(expected.zoneId, actor.position);
        if (expected.completedQuest != 0U)
        {
            character.completedQuests.push_back(expected.completedQuest);
        }
        Login(app, std::move(character));
        TestPlayer player(app, kSessionId);
        for (int attempt = 0; attempt < 2; ++attempt)
        {
            const auto talk      = StartTalk(player, actor.actorId);
            const auto arguments = Call(talk, "delegateEvent");
            REQUIRE(arguments.size() == 3U + expected.operands.size());
            CheckActor(arguments[0], kSessionId);
            CheckActor(arguments[1], expected.defaultActor);
            CHECK(arguments[2].type == MapLuaRuntimeActionArgumentType::String);
            CHECK(arguments[2].stringValue == expected.callback);
            for (std::size_t index = 0; index < expected.operands.size(); ++index)
            {
                CAPTURE(index);
                const auto& operand = arguments[3U + index];
                if (expected.operands[index].has_value())
                {
                    CHECK(operand.type == MapLuaRuntimeActionArgumentType::Number);
                    CHECK(operand.numberValue == static_cast<double>(*expected.operands[index]));
                }
                else
                {
                    CHECK(operand.type == MapLuaRuntimeActionArgumentType::Nil);
                }
            }
            CHECK(Session(app).currentEventOwner == actor.actorId);
            CheckClosed(app, Reply(player));
        }
    }
}

TEST_CASE("production South Shroud defaults use streamed actor ownership", "[map][lua][npc][seamless][database][npc-interaction]")
{
    // Plain delegation and Ethelinda's singleton chooser share streamed ownership.
    for (const auto& name : { "Wawaramu", "Ethelinda" })
    {
        CAPTURE(name);
        const auto      actor = PublicNpc(154U, name);
        TestApplication app{ bahamut::test::ProductionMapStaticData() };
        auto            character = MatureCharacter(150U, PublicNpc(150U, "Ayled").position);
        character.completedQuests.push_back(110663U);
        Login(app, std::move(character));
        TestPlayer player(app, kSessionId);
        auto&      session = Session(app);
        REQUIRE(std::find(session.streamedActorIds.begin(), session.streamedActorIds.end(), actor.actorId) == session.streamedActorIds.end());
        CHECK_FALSE(HasCall(StartTalk(player, actor.actorId), "delegateEvent"));
        CHECK(session.currentEventOwner == 0U);

        const auto movement = MoveTo(app, actor.position);
        REQUIRE(session.zoneId == 150U);
        REQUIRE(session.character->EffectiveZoneId() == 150U);
        REQUIRE(session.character->currentPrivateArea.value_or("").empty());
        REQUIRE(std::find(session.streamedActorIds.begin(), session.streamedActorIds.end(), actor.actorId) != session.streamedActorIds.end());
        for (const auto opcode : { bahamut::protocol::MapServerOpcode::AddActor,
                                   bahamut::protocol::MapServerOpcode::ActorInstantiate })
        {
            REQUIRE(std::any_of(movement.clientSends.begin(), movement.clientSends.end(), [actorId = actor.actorId, opcode](const auto& packet)
                                {
                                    return packet.header.sourceId == actorId && fixtures::HasOpcode(packet, opcode);
                                }));
        }

        auto talk = StartTalk(player, actor.actorId);
        if (std::string_view(name) == "Ethelinda")
        {
            CheckChooser(talk, false);
            talk = Reply(player, { 0, 1 });
        }
        CheckDelegate(talk, kDftFst, std::string("defaultTalkWith") + name + "_001");
        CHECK_FALSE(player.HasQuest(kForbiddenLove));
        CheckClosed(app, Reply(player, { -1 }));
        TargetNpc(app, actor.actorId);
        talk = StartTalk(player, actor.actorId);
        if (std::string_view(name) == "Ethelinda")
        {
            CheckChooser(talk, false);
            talk = Reply(player, { 0, 1 });
        }
        CheckDelegate(talk, kDftFst, std::string("defaultTalkWith") + name + "_001");
        CheckClosed(app, Reply(player));
        CHECK(session.zoneId == 150U);
        CHECK(session.character->EffectiveZoneId() == 150U);
    }
}

TEST_CASE("production Ailith name packet preserves the catalog display", "[map][npc][database][npc-interaction]")
{
    const auto      actor = PublicNpc(154U, "Gc_1001628");
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    Login(app, MatureCharacter(154U, PublicNpc(154U, "Wawaramu").position));
    const auto movement = MoveTo(app, actor.position);
    const auto name     = std::find_if(movement.clientSends.begin(), movement.clientSends.end(), [actorId = actor.actorId](const auto& packet)
                                       {
                                       return packet.header.sourceId == actorId &&
                                              fixtures::HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetDisplayName);
                                       });
    REQUIRE(name != movement.clientSends.end());
    REQUIRE(name->payload.size() >= 4U);
    CHECK(fixtures::ReadUInt32At(name->payload, 0U) == 1100167U);
}

// The quest overlay only enables a condition the spawn registered, and the
// client opens no talk for an unregistered name.
TEST_CASE("production Ailith spawn registers her talk condition", "[map][npc][database][npc-interaction]")
{
    const auto actor = PublicNpc(154U, "Gc_1001628");
    REQUIRE(actor.eventConditions.has_value());
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    Login(app, MatureCharacter(154U, PublicNpc(154U, "Wawaramu").position));
    const auto movement = MoveTo(app, actor.position);
    CHECK(std::any_of(movement.clientSends.begin(), movement.clientSends.end(), [actorId = actor.actorId](const auto& packet)
                      {
                          return packet.header.sourceId == actorId &&
                                 fixtures::HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetTalkEventCondition) &&
                                 PayloadMatchesString(packet, 0x02, "talkDefault");
                      }));
}

TEST_CASE("production Ayled reaches and purchases its supported facility", "[map][lua][npc][database][npc-interaction]")
{
    const auto      actor = PublicNpc(150U, "Ayled");
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    auto            character      = MatureCharacter(150U, actor.position);
    character.parameters.mainSkill = bahamut::ClassId::Crp;
    REQUIRE(character.classLevels.SetLevelForClassId(bahamut::ClassId::Crp, 50U));
    AddGil(character, 1000U);
    Login(app, std::move(character));
    TestPlayer player(app, kSessionId);
    const auto welcome = Call(StartTalk(player, actor.actorId), "talkWelcome");
    REQUIRE(welcome.size() == 3U);
    CheckActor(welcome[0], kSessionId);
    CHECK(welcome[1].numberValue == 1.0);
    CHECK_FALSE(welcome[2].boolValue);
    const auto confirmation = Call(Reply(player, { 1 }), "confirmUseFacility");
    REQUIRE(confirmation.size() == 2U);
    CheckActor(confirmation[0], kSessionId);
    CHECK(confirmation[1].numberValue == 200.0);
    REQUIRE(HasCall(Reply(player, { 0 }), "finishTalkTurn"));
    CheckClosed(app, Reply(player));
    CHECK(ItemCount(app, 1000001U) == 1000U);
    REQUIRE(Session(app).character->statusEffects.empty());

    REQUIRE(HasCall(StartTalk(player, actor.actorId), "talkWelcome"));
    REQUIRE(HasCall(Reply(player, { 1 }), "confirmUseFacility"));
    REQUIRE(HasCall(Reply(player, { 1 }), "finishTalkTurn"));
    CHECK(ItemCount(app, 1000001U) == 800U);
    REQUIRE(Session(app).character->statusEffects.size() == 1U);
    CHECK(Session(app).character->statusEffects.front().tier == 1U);
    CHECK(Session(app).character->statusEffects.front().duration ==
          bahamut::map::crafting::kCraftingFacilityDurationSec);
    CheckClosed(app, Reply(player));
}

TEST_CASE("production Garthrite restores repair and retains facility refusal", "[map][lua][npc][database][npc-interaction]")
{
    const auto      actor = PublicNpc(150U, "Garthrite");
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    auto            character = MatureCharacter(150U, actor.position);
    AddGil(character, 500U);
    auto normal = std::find_if(character.itemPackages.begin(), character.itemPackages.end(), [](const auto& entry)
                               {
                                   return entry.packageId == bahamut::map::kCharacterItemPackageNormal;
                               });
    REQUIRE(normal != character.itemPackages.end());
    auto item      = fixtures::MakeInventoryItem(0xC020001U, 8011608U, 1U);
    item.modifiers = bahamut::map::CharacterItemModifiers{ .durability = 500U };
    normal->items.push_back(item);
    character.activeEquipment.entries = { { 8U, item.serverItemId, item.itemId, std::size_t{ 0 } } };
    Login(app, std::move(character));
    TestPlayer player(app, kSessionId);
    const auto welcome = Call(StartTalk(player, actor.actorId), "talkWelcome");
    REQUIRE(welcome.size() == 4U);
    CheckActor(welcome[0], kSessionId);
    CHECK(welcome[1].boolValue);
    CHECK(welcome[2].numberValue == 20.0);
    CHECK_FALSE(welcome[3].boolValue);
    const auto selection = Call(Reply(player, { 1 }), "selectItem");
    REQUIRE(selection.size() == 8U);
    CHECK(selection[0].type == MapLuaRuntimeActionArgumentType::Nil);
    CHECK(selection[1].numberValue == 1.0);
    CHECK(selection[2].numberValue == 4.0);
    const auto confirmation = Call(Reply(player, { 3, 1 }), "confirmRepairItem");
    REQUIRE(confirmation.size() == 4U);
    CheckActor(confirmation[0], kSessionId);
    CHECK(confirmation[1].numberValue == 90.0);
    CHECK(confirmation[2].numberValue == 8011608.0);
    const auto settled = AnswerRepair(player, true);
    REQUIRE(HasCall(settled, "finishTalkTurn"));
    CHECK(ItemCount(app, 1000001U) == 410U);
    CHECK(RepairLines(settled) == std::vector<std::array<double, 3>>{ { 8011608.0, 1.0, RestoredPercent(8011608U) } });
    const auto repaired = std::find_if(Session(app).character->itemPackages.begin(),
                                       Session(app).character->itemPackages.end(),
                                       [](const auto& entry)
                                       {
                                           return entry.packageId == bahamut::map::kCharacterItemPackageNormal;
                                       });
    REQUIRE(repaired != Session(app).character->itemPackages.end());
    REQUIRE(repaired->items.front().modifiers.has_value());
    CHECK(repaired->items.front().modifiers->durability > 500U);
    CheckClosed(app, Reply(player));

    REQUIRE(HasCall(StartTalk(player, actor.actorId), "talkWelcome"));
    const auto refused = Reply(player, { 2 });
    CHECK_FALSE(HasCall(refused, "confirmUseFacility"));
    REQUIRE(HasCall(refused, "finishTalkTurn"));
    CHECK(ItemCount(app, 1000001U) == 410U);
    CHECK(bahamut::map::crafting::CraftingFacilityProviderClass(actor.actorClassId) == -1);
    CheckClosed(app, Reply(player));
}

TEST_CASE("production Gerraldieux reaches catalog buy sell and cancel", "[map][lua][npc][database][npc-interaction]")
{
    const auto      actor = PublicNpc(150U, "Gerraldieux");
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    auto            character = MatureCharacter(150U, actor.position);
    AddGil(character, 100U);
    AddFireShards(character, 5U);
    Login(app, std::move(character));
    TestPlayer player(app, kSessionId);
    const auto welcome = Call(StartTalk(player, actor.actorId), "welcomeTalk");
    REQUIRE(welcome.size() == 2U);
    CHECK(welcome[0].numberValue == 95.0);
    CheckActor(welcome[1], kSessionId);
    const auto modes = Call(Reply(player), "selectMode");
    REQUIRE(modes.size() == 1U);
    CHECK(modes[0].numberValue == -8.0);
    const auto buy = Call(Reply(player, { 1 }), "openShopBuy");
    REQUIRE(buy.size() == 3U);
    CheckActor(buy[0], kSessionId);
    CHECK(buy[1].numberValue == 2009.0);
    REQUIRE(HasCall(Reply(player), "selectShopBuy"));
    REQUIRE(HasCall(Reply(player, { 1, 2 }), "selectShopBuy"));
    CHECK(ItemCount(app, 3920016U) == 2U);
    CHECK(ItemCount(app, 1000001U) == 96U);
    REQUIRE(HasCall(Reply(player, { 0 }), "closeShopBuy"));
    REQUIRE(HasCall(Reply(player), "selectMode"));
    REQUIRE(HasCall(Reply(player, { 2 }), "openShopSell"));
    REQUIRE(HasCall(Reply(player), "selectShopSell"));
    const auto sellPrice = Call(Reply(player, { 1, 1, 1, 1, 1 }), "informSellPrice");
    REQUIRE(sellPrice.size() == 3U);
    CHECK(sellPrice[0].numberValue == 1.0);
    CHECK(sellPrice[2].numberValue == 1.0);
    REQUIRE(HasCall(Reply(player), "selectShopSell"));
    std::vector<std::uint8_t> sellTail;
    fixtures::AppendLuaNumber(sellTail, 1);
    fixtures::AppendLuaNumber(sellTail, 1);
    fixtures::AppendLuaNil(sellTail);
    fixtures::AppendLuaNumber(sellTail, 1);
    fixtures::AppendLuaNumber(sellTail, 1);
    fixtures::AppendLuaEnd(sellTail);
    Call(player.UpdateEvent(0U, std::nullopt, sellTail), "selectShopSell");
    CHECK(ItemCount(app, 3920016U) == 1U);
    CHECK(ItemCount(app, 1000001U) == 97U);
    // Client package 100 is the gil and crystals package: gil is row 1, the shards row 2.
    const auto gilQuote = Reply(player, { 1, 1, 1, 100, 1 });
    CHECK_FALSE(HasCall(gilQuote, "informSellPrice"));
    REQUIRE(HasCall(gilQuote, "selectShopSell"));
    const auto shardPrice = Call(Reply(player, { 1, 1, 1, 100, 2 }), "informSellPrice");
    REQUIRE(shardPrice.size() == 3U);
    CHECK(shardPrice[0].numberValue == 100.0);
    CHECK(shardPrice[1].numberValue == 2.0);
    CHECK(shardPrice[2].numberValue == 8.0);
    REQUIRE(HasCall(Reply(player), "selectShopSell"));
    std::vector<std::uint8_t> shardTail;
    fixtures::AppendLuaNumber(shardTail, 1);
    fixtures::AppendLuaNumber(shardTail, 3);
    fixtures::AppendLuaNil(shardTail);
    fixtures::AppendLuaNumber(shardTail, 100);
    fixtures::AppendLuaNumber(shardTail, 2);
    fixtures::AppendLuaEnd(shardTail);
    Call(player.UpdateEvent(0U, std::nullopt, shardTail), "selectShopSell");
    CHECK(ItemCount(app, 1000003U) == 2U);
    CHECK(ItemCount(app, 1000001U) == 121U);
    REQUIRE(HasCall(Reply(player), "closeShopSell"));
    REQUIRE(HasCall(Reply(player), "selectMode"));
    REQUIRE(HasCall(Reply(player, { -3 }), "finishTalkTurn"));
    CheckClosed(app, Reply(player));
    REQUIRE(HasCall(StartTalk(player, actor.actorId), "welcomeTalk"));
    REQUIRE(HasCall(Reply(player), "selectMode"));
    REQUIRE(HasCall(Reply(player, { -3 }), "finishTalkTurn"));
    CheckClosed(app, Reply(player));
}

TEST_CASE("production Ethelinda separates native quest and normal choices", "[map][lua][npc][quests][database][npc-interaction]")
{
    const auto      actor = PublicNpc(154U, "Ethelinda");
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    auto            character = MatureCharacter(154U, actor.position);
    character.completedQuests.push_back(110663U);
    Login(app, std::move(character));
    TestPlayer player(app, kSessionId);
    CheckChooser(StartTalk(player, actor.actorId), true);
    CheckClosed(app, Reply(player, { -1 }));
    CHECK_FALSE(player.HasQuest(kForbiddenLove));
    CheckChooser(StartTalk(player, actor.actorId), true);
    CheckDelegate(Reply(player, { 0, 2 }), kDftFst, "defaultTalkWithEthelinda_001");
    CheckClosed(app, Reply(player));
    CHECK_FALSE(player.HasQuest(kForbiddenLove));
    CHECK(ItemCount(app, 1000001U) == 0U);
    CheckChooser(StartTalk(player, actor.actorId), true);
    CheckDelegate(Reply(player, { 0, 1 }), kForbiddenLoveActor, "processEventEthelindaStart");
    CheckClosed(app, Reply(player, { 1 }));
    CHECK(player.HasQuest(kForbiddenLove));
    CHECK(player.QuestPhase(kForbiddenLove) == 0U);
    CheckChooser(StartTalk(player, actor.actorId), true);
    CheckDelegate(Reply(player, { 0, 2 }), kDftFst, "defaultTalkWithEthelinda_001");
    CheckClosed(app, Reply(player));
    CHECK(player.QuestPhase(kForbiddenLove) == 0U);
    CHECK(player.GetCharVar("Quest[110664]Prog") == 0);
}

TEST_CASE("production Ethelinda keeps the native singleton after completion", "[map][lua][npc][quests][database][npc-interaction]")
{
    const auto      actor = PublicNpc(154U, "Ethelinda");
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    auto            character = MatureCharacter(154U, actor.position);
    character.completedQuests.insert(character.completedQuests.end(), { 110663U, kForbiddenLove });
    Login(app, std::move(character));
    TestPlayer player(app, kSessionId);
    CheckChooser(StartTalk(player, actor.actorId), false);
    CheckDelegate(Reply(player, { 0, 1 }), kDftFst, "defaultTalkWithEthelinda_001");
    CheckClosed(app, Reply(player));
    CHECK_FALSE(player.HasQuest(kForbiddenLove));
}

TEST_CASE("production Ethelinda preserves then invalidates a parked choice through Journal abandonment", "[map][lua][npc][quests][database][npc-interaction]")
{
    const auto      actor = PublicNpc(154U, "Ethelinda");
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    auto            character = MatureCharacter(154U, actor.position);
    character.completedQuests.push_back(110663U);
    character.scenarioQuests.push_back({ 0U, kForbiddenLove, "{}", 0U, 0U });
    Login(app, std::move(character));
    TestPlayer player(app, kSessionId);
    CheckChooser(StartTalk(player, actor.actorId), true);
    const auto parked = Session(app).eventCoroutineWait;
    REQUIRE(parked.has_value());
    REQUIRE(parked->eventOwner == actor.actorId);
    const auto abandoned = player.StartEvent(
        bahamut::map::kStaticActorIdBase | 24241U, "commandRequest", 2U, 0U, fixtures::LuaNumberTail({ static_cast<std::int32_t>(kForbiddenLove), 0 }));
    INFO(abandoned.errorName);
    REQUIRE(abandoned.succeeded);
    CHECK(std::any_of(abandoned.clientSends.begin(), abandoned.clientSends.end(), [](const auto& packet)
                      {
                          return packet.opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::EndEvent) &&
                                 packet.sourceId == kSessionId && packet.payload.at(0x08U) == 2U &&
                                 FixedString(packet.payload, 0x09U) == "commandRequest";
                      }));
    CHECK(Session(app).currentEventOwner == 0U);
    CHECK(Session(app).currentEventName.empty());
    REQUIRE_FALSE(player.HasQuest(kForbiddenLove));
    REQUIRE(Session(app).eventCoroutineWait.has_value());
    CHECK(Session(app).eventCoroutineWait->coroutineId == parked->coroutineId);
    CHECK(Session(app).eventCoroutineWait->eventOwner == parked->eventOwner);
    CHECK(Session(app).eventCoroutineWait->eventType == parked->eventType);
    CHECK(Session(app).eventCoroutineWait->eventName == parked->eventName);
    const auto stale = Reply(player, { 0, 1 });
    INFO(stale.errorName);
    REQUIRE(stale.succeeded);
    CHECK_FALSE(HasCall(stale, "delegateEvent"));
    CHECK_FALSE(player.HasQuest(kForbiddenLove));
    CHECK_FALSE(Session(app).eventCoroutineWait.has_value());
    CHECK(Session(app).currentEventOwner == 0U);
    CheckChooser(StartTalk(player, actor.actorId), true);
    CheckDelegate(Reply(player, { 0, 2 }), kDftFst, "defaultTalkWithEthelinda_001");
    CheckClosed(app, Reply(player));
    CHECK_FALSE(player.HasQuest(kForbiddenLove));
}

TEST_CASE("production Ethelinda drops a parked choice on session replacement", "[map][lua][npc][quests][database][npc-interaction]")
{
    const auto      actor = PublicNpc(154U, "Ethelinda");
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    auto            character = MatureCharacter(154U, actor.position);
    character.completedQuests.push_back(110663U);
    Login(app, std::move(character));
    TestPlayer player(app, kSessionId);
    CheckChooser(StartTalk(player, actor.actorId), true);
    const auto previousGeneration = Session(app).registrationGeneration;
    const auto login              = player.Login();
    INFO(login.errorName);
    REQUIRE(login.succeeded);
    CompleteZoneIn(app);
    REQUIRE(Session(app).registrationGeneration != previousGeneration);
    const auto stale = Reply(player, { 0, 1 });
    CHECK_FALSE(HasCall(stale, "delegateEvent"));
    CHECK_FALSE(player.HasQuest(kForbiddenLove));
    CHECK(Session(app).currentEventOwner == 0U);
    CHECK_FALSE(Session(app).eventCoroutineWait.has_value());
    CheckChooser(StartTalk(player, actor.actorId), true);
    CheckClosed(app, Reply(player, { -1 }));
}

TEST_CASE("production Keketo preserves Hearing Confession section ownership", "[map][lua][npc][quests][database][npc-interaction]")
{
    const auto      actor = PublicNpc(154U, "Keketo");
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    auto            character = MatureCharacter(154U, actor.position);
    character.scenarioQuests.push_back({ 0U, kHearingConfession, "{}", 0U, 0U });
    Login(app, std::move(character));
    TestPlayer player(app, kSessionId);
    CheckDelegate(StartTalk(player, actor.actorId), kHearingConfessionActor, "processEvent010");
    CheckClosed(app, Reply(player));
    CHECK(player.GetCharVar("Quest[110763]TalkedKeketo") == 1);
    CheckDelegate(StartTalk(player, actor.actorId), kHearingConfessionActor, "processEvent010_2");
    CheckClosed(app, Reply(player));
    CHECK(player.QuestPhase(kHearingConfession) == 0U);
}

TEST_CASE("production Lionnellais reopens declined quest and normal boarding", "[map][lua][npc][quests][database][npc-interaction]")
{
    constexpr std::uint32_t questId = 110737U;
    const auto              actor   = PublicNpc(155U, "Lionnellais");
    TestApplication         app{ bahamut::test::ProductionMapStaticData() };
    auto                    character = MatureCharacter(155U, actor.position);
    character.scenarioQuests.push_back({ 0U, questId, "{}", 0U, 0U });
    Login(app, std::move(character));
    TestPlayer player(app, kSessionId);

    // Etc3g3's processEvent_005 returns its ask choice; its registry has no
    // processEvent_005_01. xivl-client-scripts:lua/registry.json, quest/scenario/etc/etc3g3.
    for (int attempt = 0; attempt < 2; ++attempt)
    {
        CheckDelegate(StartTalk(player, actor.actorId),
                      bahamut::map::kStaticActorIdBase | questId,
                      "processEvent_005");
        CheckClosed(app, Reply(player, { 0 }));
        CHECK(player.QuestPhase(questId) == 0U);
        CHECK(player.GetCharVar("Quest[110737]Prog") == 0);
    }

    CheckDelegate(StartTalk(player, actor.actorId),
                  bahamut::map::kStaticActorIdBase | questId,
                  "processEvent_005");
    CheckClosed(app, Reply(player, { 1 }));
    REQUIRE(player.QuestPhase(questId) == 1U);
    REQUIRE(player.GetCharVar("Quest[110737]Prog") == 1);

    for (int attempt = 0; attempt < 2; ++attempt)
    {
        const auto start = StartTalk(player, actor.actorId);
        CHECK_FALSE(HasCall(start, "delegateEvent"));
        const auto arguments = Call(start, "eventIn");
        REQUIRE(arguments.size() == 4U);
        CheckActor(arguments[0], kSessionId);
        CheckClosed(app, Reply(player));
        CHECK(player.QuestPhase(questId) == 1U);
        CHECK(player.GetCharVar("Quest[110737]Prog") == 1);
        CHECK(Session(app).zoneId == 155U);
    }
}

TEST_CASE("production Gridania story aliases keep their existing quest owner", "[map][lua][npc][quests][database][npc-interaction]")
{
    for (const auto& name : { "Biddy", "Gugula" })
    {
        CAPTURE(name);
        const auto alias  = std::string("Man0g1_") + name + "_Echo";
        const auto actors = bahamut::test::ProductionActorSpawnDefinitions(206U);
        const auto actor  = std::find_if(actors.begin(), actors.end(), [&alias](const auto& entry)
                                         {
                                            return entry.uniqueId == alias && entry.privateAreaName == "PrivateAreaMasterPast" &&
                                                   entry.privateAreaLevel == 0U;
                                         });
        REQUIRE(actor != actors.end());
        REQUIRE(actor->actorId == bahamut::test::ProductionScriptActorId(
                                      206U, alias, "PrivateAreaMasterPast", 0U));
        TestApplication app{ bahamut::test::ProductionMapStaticData() };
        auto            character        = MatureCharacter(206U, actor->position);
        character.currentPrivateArea     = actor->privateAreaName;
        character.currentPrivateAreaType = actor->privateAreaLevel;
        bahamut::map::CharacterScenarioQuest storyQuest;
        storyQuest.questId      = 110006U;
        storyQuest.questFlags   = 0U;
        storyQuest.currentPhase = 15U;
        character.scenarioQuests.push_back(std::move(storyQuest));
        character.vars.push_back({ "Quest[110006]Prog", 15, 0U });
        Login(app, std::move(character));
        TestPlayer player(app, kSessionId);
        REQUIRE(player.QuestPhase(110006U) == 15U);
        REQUIRE(player.GetCharVar("Quest[110006]Prog") == 15);
        CheckDelegate(StartTalk(player, actor->actorId),
                      bahamut::map::kStaticActorIdBase | 110006U,
                      std::string_view(name) == "Biddy" ? "processEvent130_2" : "processEvent130_6");
        CheckClosed(app, Reply(player));
        CHECK(player.QuestPhase(110006U) == 15U);
        CHECK(player.GetCharVar("Quest[110006]Prog") == 15);
    }
}

TEST_CASE("live NPC zone getter uses catalog identity across handle branches", "[map][lua][npc][database][npc-interaction]")
{
    using namespace bahamut::map;
    using bahamut::lua::LuaHandleKey;
    const auto      actor = PublicNpc(154U, "Wawaramu");
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    Login(app, MatureCharacter(150U, PublicNpc(150U, "Ayled").position));
    auto&             session = Session(app);
    QueryScriptActors query;
    const auto        queried = query.GetScriptActors();
    REQUIRE(queried.Succeeded());
    const auto lookup = BuildScriptActorLookup(queried.spawns, app.Runtime().Zones());
    REQUIRE(lookup.Succeeded());
    const auto                   actors  = BuildMapLuaScriptActorEntries(lookup.lookup);
    const auto&                  statics = fixtures::ProjectStaticActors();
    std::vector<MapLuaZoneEntry> zones;
    for (const auto& definition : app.Runtime().Zones().Zones())
    {
        MapLuaZoneEntry zone;
        zone.zoneId   = definition.id;
        zone.zoneName = definition.zoneName;
        zones.push_back(std::move(zone));
    }
    const auto context = [&]()
    {
        return MapLuaDispatchContext{ session, session.zoneId, 0U, 0U, statics, actors, {}, zones, std::nullopt };
    };
    const auto           npcKey     = LuaHandleKey::Entity({ actor.actorId });
    const auto           playerKey  = LuaHandleKey::Entity({ kSessionId });
    const auto           defaultKey = LuaHandleKey::Entity({ kDftFst });
    MapLuaHandleResolver resolver(context());
    REQUIRE(resolver.HasMethod(npcKey, "getZoneId"));
    const auto owner = resolver.CallEntityMethod(npcKey.entity, "getZoneId", {});
    REQUIRE(owner.has_value());
    CHECK(std::get<double>(owner->value) == 154.0);
    const auto playerZone = resolver.CallEntityMethod(playerKey.entity, "getZoneId", {});
    REQUIRE(playerZone.has_value());
    CHECK(std::get<double>(playerZone->value) == 150.0);
    CHECK_FALSE(resolver.HasMethod(defaultKey, "getZoneId"));
    const auto unsupported = resolver.CallEntityMethod(defaultKey.entity, "getZoneId", {});
    REQUIRE(unsupported.has_value());
    CHECK(unsupported->IsNil());

    auto unmappedContext  = context();
    unmappedContext.zones = {};
    MapLuaHandleResolver unmapped(std::move(unmappedContext));
    CHECK_FALSE(unmapped.HasMethod(npcKey, "getZoneId"));
    const auto unknown = unmapped.CallEntityMethod(npcKey.entity, "getZoneId", {});
    REQUIRE(unknown.has_value());
    CHECK(unknown->IsNil());

    auto                     targetContext = context();
    MapLuaCurrentTargetEntry target;
    target.actorId              = actor.actorId;
    target.actorClassId         = actor.actorClassId;
    target.actorName            = actor.uniqueId;
    target.className            = actor.className;
    target.position             = actor.position;
    target.zoneId               = session.zoneId;
    target.sourceIdentity       = 1U;
    targetContext.currentTarget = target;
    MapLuaHandleResolver currentTarget(std::move(targetContext));
    REQUIRE(currentTarget.HasMethod(npcKey, "getZoneId"));
    const auto targetZone = currentTarget.CallEntityMethod(npcKey.entity, "getZoneId", {});
    REQUIRE(targetZone.has_value());
    CHECK(std::get<double>(targetZone->value) == 154.0);
    const auto firstIdentity      = currentTarget.HandleIdentity(npcKey);
    target.sourceIdentity         = 2U;
    auto replacedContext          = context();
    replacedContext.currentTarget = target;
    MapLuaHandleResolver replaced(std::move(replacedContext));
    CHECK(replaced.HandleIdentity(npcKey) != firstIdentity);

    MapContentAreaState area;
    area.contentAreaId          = 1U;
    area.ownerSessionId         = session.sessionId;
    area.parentZoneId           = actor.zoneId;
    area.registrationGeneration = 1U;
    MapContentActorState contentActor;
    contentActor.contentAreaId          = area.contentAreaId;
    contentActor.actorId                = MakeContentSpawnActorId(actor.zoneId, 0U, 0U);
    contentActor.actorClassId           = actor.actorClassId;
    contentActor.uniqueId               = actor.uniqueId;
    contentActor.position               = actor.position;
    contentActor.classPath              = actor.classPath;
    contentActor.className              = actor.className;
    contentActor.registrationGeneration = 1U;
    area.spawnedActorIds.push_back(contentActor.actorId);
    area.spawnedActors.push_back(contentActor);
    session.contentAreas.push_back(std::move(area));
    const auto           contentKey = LuaHandleKey::Entity({ contentActor.actorId });
    MapLuaHandleResolver content(context());
    REQUIRE(content.HasMethod(contentKey, "getZoneId"));
    const auto contentZone = content.CallEntityMethod(contentKey.entity, "getZoneId", {});
    REQUIRE(contentZone.has_value());
    CHECK(std::get<double>(contentZone->value) == 154.0);
    const auto contentIdentity = content.HandleIdentity(contentKey);
    ++session.contentAreas.back().spawnedActors.front().registrationGeneration;
    CHECK(content.HandleIdentity(contentKey) != contentIdentity);
    session.contentAreas.back().isFinished = true;
    CHECK_FALSE(content.ResolveEntity(contentKey.entity).has_value());
    CHECK_FALSE(content.CallEntityMethod(contentKey.entity, "getZoneId", {}).has_value());
}

namespace
{

using namespace bahamut::map;

constexpr std::uint64_t kRepairInstance = 8070451008989298689ULL;
// The seeded sallet is item level 30.
constexpr std::uint32_t kRepairPrice = NpcRepairPrice(30);
constexpr std::uint32_t kRepairGil   = 500U;
constexpr std::uint32_t kGilLeft     = kRepairGil - kRepairPrice;

MapLuaItemEntry RepairCatalog()
{
    QueryItems repository;
    const auto catalog = repository.GetItems();
    REQUIRE(catalog.Succeeded());
    const auto found = std::find_if(catalog.entries.begin(), catalog.entries.end(), [](const auto& item)
                                    {
                                        return item.itemId == 8011608;
                                    });
    REQUIRE(found != catalog.entries.end());
    REQUIRE(found->isRepairable);
    REQUIRE(found->equipmentLevel == 30);
    return *found;
}

CharacterCore RepairSeed(std::optional<std::uint32_t> condition = 500U, std::uint32_t gil = kRepairGil, bool compact = false, std::uint8_t mainSkill = static_cast<std::uint8_t>(bahamut::ClassId::Thm))
{
    const auto actor  = PublicNpc(150U, "Garthrite");
    auto       core   = MatureCharacter(150U, actor.position, mainSkill);
    auto*      normal = FindCharacterItemPackage(core, kCharacterItemPackageNormal);
    REQUIRE(normal);
    normal->items.clear();
    if (compact)
    {
        auto filler      = fixtures::MakeInventoryItem(0U, 8090608U, 1U);
        filler.modifiers = CharacterItemModifiers{ .durability = 500U };
        normal->items.push_back(filler);
    }
    auto item = fixtures::MakeInventoryItem(kRepairInstance, 8011608U, 1U);
    if (condition)
    {
        CharacterItemModifiers modifiers;
        modifiers.durability  = *condition;
        modifiers.mainQuality = 2;
        modifiers.subQuality  = { 3, 4, 5 };
        modifiers.param1      = 123;
        modifiers.param2      = 456;
        modifiers.param3      = 789;
        modifiers.spiritbind  = 17;
        modifiers.materia     = { 0, 0, 0, 0, 0 };
        item.modifiers        = modifiers;
    }
    normal->items.push_back(item);
    core.activeEquipment.classId = core.parameters.mainSkill;
    core.activeEquipment.entries = { { 8U, item.serverItemId, item.itemId, normal->items.size() - 1 } };
    if (gil)
    {
        AddGil(core, gil);
    }
    return core;
}

const CharacterInventoryItem& RepairItem(const CharacterCore& core)
{
    const auto* normal = FindCharacterItemPackage(core, kCharacterItemPackageNormal);
    REQUIRE(normal);
    const auto item = std::find_if(normal->items.begin(), normal->items.end(), [](const auto& entry)
                                   {
                                       return entry.serverItemId == kRepairInstance;
                                   });
    REQUIRE(item != normal->items.end());
    return *item;
}

std::uint64_t RepairGil(const CharacterCore& core)
{
    const auto* currency = FindCharacterItemPackage(core, kCharacterItemPackageCurrencyCrystals);
    REQUIRE(currency);
    std::uint64_t value = 0;
    for (const auto& item : currency->items)
    {
        if (item.itemId == 1000001 && item.quality == 1)
        {
            value += item.quantity;
        }
    }
    return value;
}

void CheckSavedRepair(std::uint32_t condition, std::uint64_t gil)
{
    auto loaded = LoadCharacterCore(kSessionId);
    REQUIRE(loaded.Succeeded());
    REQUIRE(RepairItem(*loaded.character).modifiers);
    CHECK(RepairItem(*loaded.character).modifiers->durability == condition);
    CHECK(RepairGil(*loaded.character) == gil);
    const auto& modifiers = *RepairItem(*loaded.character).modifiers;
    CHECK(modifiers.spiritbind == 17);
    CHECK(modifiers.mainQuality == 2);
    CHECK((modifiers.subQuality == std::array<std::uint8_t, 3>{ 3, 4, 5 }));
    CHECK(modifiers.param1 == 123);
    CHECK(modifiers.param2 == 456);
    CHECK(modifiers.param3 == 789);
}

void BeginRepair(TestApplication& app, TestPlayer& player)
{
    const auto actor = PublicNpc(150U, "Garthrite");
    REQUIRE(std::find(Session(app).streamedActorIds.begin(), Session(app).streamedActorIds.end(), actor.actorId) !=
            Session(app).streamedActorIds.end());
    REQUIRE(HasCall(StartTalk(player, actor.actorId), "talkWelcome"));
    REQUIRE(HasCall(Reply(player, { 1 }), "selectItem"));
    const auto confirmation = Call(Reply(player, { 3, 1 }), "confirmRepairItem");
    REQUIRE(confirmation.size() == 4);
    CheckActor(confirmation[0], kSessionId);
    CHECK(confirmation[1].numberValue == kRepairPrice);
    CHECK(confirmation[2].numberValue == 8011608);
    CHECK(confirmation[3].numberValue == 1);
    REQUIRE(Session(app).eventCoroutineWait);
}

std::size_t RepairOpcodeCount(const EventCallResult& result, bahamut::protocol::MapServerOpcode opcode)
{
    return std::count_if(result.clientSends.begin(), result.clientSends.end(), [&](const auto& packet)
                         {
                             return packet.opcode == static_cast<std::uint16_t>(opcode);
                         });
}

void CheckRepairFailure(TestApplication& app, const EventCallResult& result)
{
    REQUIRE_FALSE(result.succeeded);
    CHECK_FALSE(HasCallPacket(result, "finishTalkTurn"));
    CHECK(RepairOpcodeCount(result, bahamut::protocol::MapServerOpcode::EndEvent) == 1);
    CHECK(Session(app).currentEventOwner == 0);
    CHECK_FALSE(Session(app).eventCoroutineWait);
}

void CheckConditionRecord(std::span<const bahamut::protocol::SubPacket> packets,
                          std::uint64_t                                 instance,
                          std::optional<std::uint32_t>                  expected)
{
    std::size_t matching = 0;
    for (const auto& packet : packets)
    {
        if (packet.GameOpcode() != static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::InventoryListX01))
        {
            continue;
        }
        REQUIRE(packet.payload.size() == bahamut::protocol::map::kInventoryItemRecordSize);
        REQUIRE(packet.payload.size() == 112U);
        bahamut::protocol::ByteReader record(packet.payload);
        const auto                    id = record.ReadUInt64();
        REQUIRE(id);
        if (*id != instance)
        {
            continue;
        }
        ++matching;
        CHECK(packet.payload[41] == (expected ? 1U : 0U));
        if (expected)
        {
            bahamut::protocol::ByteReader condition(std::span(packet.payload).subspan(42));
            CHECK(condition.ReadUInt32() == expected);
        }
    }
    CHECK(matching == 1);
}

MapRuntimeResult RequestRepairPackage(TestApplication& app, std::uint16_t package = kCharacterItemPackageNormal)
{
    bahamut::protocol::ByteWriter payload(8);
    REQUIRE(payload.WriteUInt32(kSessionId));
    REQUIRE(payload.WriteUInt32(package));
    const auto request = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::ItemPackageRequest), kSessionId, payload.Bytes());
    REQUIRE(request);
    auto result = fixtures::ProcessClientSubPacket(app.Runtime(), *request);
    REQUIRE(result.Succeeded());
    return result;
}

// Every catalog, load and write is forwarded to the connector. Faults are
// armed only after normal login and a real NPC confirmation has parked.
class NpcRepairDatabase final : public bahamut::db::Database
{
public:
    explicit NpcRepairDatabase(bahamut::db::Database& production)
    : production_(production)
    {
    }

    std::atomic<bool>                    armed{ false }, failDebit{ false }, lostAck{ false }, readUnavailable{ false };
    std::atomic<unsigned>                writes{ 0 };
    std::vector<bahamut::db::BoundValue> conditionBinds;
    std::function<void()>                afterCommit;

    void GateCommit()
    {
        std::lock_guard lock(mutex_);
        gate_        = true;
        waiting_     = false;
        lockReached_ = false;
        released_    = false;
    }

    bool WaitCommit()
    {
        std::unique_lock lock(mutex_);
        return condition_.wait_for(lock, std::chrono::seconds(5), [&]
                                   {
                                       return waiting_;
                                   });
    }

    bool WaitAdmission()
    {
        std::unique_lock lock(mutex_);
        return condition_.wait_for(lock, std::chrono::seconds(5), [&]
                                   {
                                       return lockReached_;
                                   });
    }

    void Release()
    {
        std::lock_guard lock(mutex_);
        released_ = true;
        condition_.notify_all();
    }

    std::unique_ptr<bahamut::db::ResultSet> Execute(const std::string&                          sql,
                                                    const std::vector<bahamut::db::BoundValue>& params) override
    {
        if (sql.starts_with("UPDATE ") || sql.starts_with("DELETE ") || sql.starts_with("INSERT "))
        {
            ++writes;
        }
        if (sql == kLockCharacterRowSql)
        {
            {
                std::lock_guard lock(mutex_);
                if (waiting_ && params.size() == 1 && bahamut::db::testing::ParamAs<std::uint32_t>(params.front()) == kSessionId)
                {
                    lockReached_ = true;
                    condition_.notify_all();
                }
            }
            if (readUnavailable)
            {
                bahamut::db::detail::SetLastErrorNumber(2013);
                return nullptr;
            }
        }
        if (armed && (sql == kUpdateNpcRepairDurabilitySql || sql == kUpdateItemDurabilitySql))
        {
            conditionBinds    = params;
            conditionApplied_ = true;
        }
        if (armed && conditionApplied_ && (sql == kUpdateServerItemQuantitySql || sql == kDeleteCharacterInventoryItemSql) &&
            failDebit.exchange(false))
        {
            armed             = false;
            conditionApplied_ = false;
            bahamut::db::detail::SetLastErrorNumber(1);
            return nullptr;
        }
        if (sql == "COMMIT" && armed.exchange(false))
        {
            conditionApplied_ = false;
            {
                std::unique_lock lock(mutex_);
                if (gate_)
                {
                    gate_    = false;
                    waiting_ = true;
                    condition_.notify_all();
                    if (!condition_.wait_for(lock, std::chrono::seconds(5), [&]
                                             {
                                                 return released_;
                                             }))
                    {
                        waiting_ = false;
                        bahamut::db::detail::SetLastErrorNumber(2013);
                        return nullptr;
                    }
                    waiting_ = false;
                }
            }
            auto actual = production_.Execute(sql, params);
            if (actual && afterCommit)
            {
                auto callback = std::exchange(afterCommit, {});
                callback();
            }
            if (actual && lostAck.exchange(false))
            {
                bahamut::db::detail::SetLastErrorNumber(2013);
                return nullptr;
            }
            return actual;
        }
        return production_.Execute(sql, params);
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
    bahamut::db::Database&  production_;
    bool                    conditionApplied_ = false;
    std::mutex              mutex_;
    std::condition_variable condition_;
    bool                    gate_ = false, waiting_ = false, lockReached_ = false, released_ = false;
};

class RepairProcessSettingsScope
{
public:
    RepairProcessSettingsScope()
    : previous_(bahamut::settings::settingsMap)
    {
    }

    ~RepairProcessSettingsScope()
    {
        bahamut::settings::settingsMap = std::move(previous_);
        bahamut::settings::detail::generation.fetch_add(1, std::memory_order_release);
    }

private:
    bahamut::settings::SettingsMap previous_;
};

} // namespace

TEST_CASE("CraftCommand self-repair spends normal material and holds uncertain ownership until fenced resync", "[map][lua][repair][database][npc-interaction]")
{
    // Bone Hora (recipe 1199) can be crafted HQ; shop 1005 row 1005013 sells its
    // Grade 1 Dark Matter at quality 1.
    constexpr std::uint32_t kBoneHora = 4020005U;
    QueryItems              repository;
    const auto              items = repository.GetItems();
    REQUIRE(items.Succeeded());
    const auto catalog = std::find_if(items.entries.begin(), items.entries.end(), [](const auto& item)
                                      {
                                          return item.itemId == kBoneHora;
                                      });
    REQUIRE(catalog != items.entries.end());
    REQUIRE(catalog->isRepairable);
    REQUIRE(catalog->repairSkill == 32);
    REQUIRE(catalog->repairItem == 10013001U);
    REQUIRE(catalog->repairItemQuantity == 1U);
    REQUIRE(catalog->durability > 500);
    const std::uint32_t maximum = static_cast<std::uint32_t>(catalog->durability);
    // NQ is the success control; the HQ target also carries each save fault.
    for (const auto [quality, fault] : { std::pair{ 1U, 0U }, std::pair{ 2U, 0U }, std::pair{ 2U, 1U }, std::pair{ 2U, 2U } })
    {
        INFO("quality " << quality << " fault " << fault);
        TestApplication app{ bahamut::test::ProductionMapStaticData() };
        auto            seed   = RepairSeed(500U, 50U, false, static_cast<std::uint8_t>(catalog->repairSkill));
        auto*           normal = FindCharacterItemPackage(seed, kCharacterItemPackageNormal);
        REQUIRE(normal);
        REQUIRE(normal->items.size() == 1U);
        normal->items[0].itemId  = kBoneHora;
        normal->items[0].quality = static_cast<std::uint8_t>(quality);
        seed.activeEquipment.entries.clear();
        normal->items.push_back(fixtures::MakeInventoryItem(0U, catalog->repairItem, 2U));
        Login(app, std::move(seed));
        auto material = [&](const CharacterCore& core)
        {
            const auto* package = FindCharacterItemPackage(core, kCharacterItemPackageNormal);
            REQUIRE(package);
            std::uint64_t total = 0;
            for (const auto& item : package->items)
            {
                if (item.itemId == catalog->repairItem && item.quality == 1)
                {
                    total += item.quantity;
                }
            }
            return total;
        };
        REQUIRE(RepairItem(*Session(app).character).quality == quality);
        NpcRepairDatabase                           backend(bahamut::db::GetDatabase());
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        backend.armed     = true;
        backend.failDebit = fault == 1;
        backend.lostAck   = fault == 2;
        if (fault == 2)
        {
            backend.afterCommit = [&]
            {
                backend.readUnavailable = true;
            };
        }
        std::vector<std::uint8_t> reference;
        bahamut::protocol::game::support::AppendLuaNil(reference);
        bahamut::protocol::game::support::AppendLuaItemRef(reference, kSessionId, 0U, 0U, static_cast<std::uint8_t>(kCharacterItemPackageNormal));
        bahamut::protocol::game::support::AppendLuaNil(reference);
        bahamut::protocol::game::support::AppendLuaEnd(reference);
        TestPlayer player(app, kSessionId);
        const auto command = player.StartEvent(bahamut::map::kStaticActorIdBase | 22013U, "commandForced", 2U, 0U, reference);
        INFO(command.errorName);
        CHECK(RepairOpcodeCount(command, bahamut::protocol::MapServerOpcode::EndEvent) == 1);
        CHECK(Session(app).currentEventOwner == 0);
        CHECK(RepairItem(*Session(app).character).modifiers->durability == (fault == 0 ? maximum : 500U));
        CHECK(material(*Session(app).character) == (fault == 0 ? 1U : 2U));
        CHECK(Session(app).airshipInventoryStatus == (fault == 2 ? AirshipInventoryStatus::CacheResyncRequired : AirshipInventoryStatus::Current));
        if (fault == 2)
        {
            const auto writes = backend.writes.load();
            CHECK_FALSE(app.Runtime().Inventory().ItemPackageRepairItem(kSessionId, kSessionId, 0, 0).Succeeded());
            CHECK_FALSE(app.Runtime().Inventory().ItemPackageAddItem(kSessionId, kSessionId, 99, 1000001, 7, 1).Succeeded());
            CHECK(backend.writes.load() == writes);
            app.Runtime().TickInventoryReload();
            CHECK(Session(app).airshipInventoryStatus == AirshipInventoryStatus::CacheResyncRequired);
            backend.readUnavailable = false;
            app.Runtime().TickInventoryReload();
            REQUIRE(Session(app).airshipInventoryStatus == AirshipInventoryStatus::Current);
            CHECK(RepairItem(*Session(app).character).modifiers->durability == maximum);
            CHECK(material(*Session(app).character) == 1U);
        }
        CheckSavedRepair(fault == 1 ? 500U : maximum, 50);
        const auto loaded = LoadCharacterCore(kSessionId);
        REQUIRE(loaded.Succeeded());
        CHECK(RepairItem(*loaded.character).quality == quality);
        CHECK(material(*loaded.character) == (fault == 1 ? 2U : 1U));
    }
}

TEST_CASE("production self-repair awards crafting EXP once with the repair", "[map][lua][npc][database][npc-interaction]")
{
    constexpr std::uint32_t kBoneHora  = 4020005U;
    constexpr std::uint8_t  kGoldsmith = 32U;
    QueryItems              repository;
    const auto              items = repository.GetItems();
    REQUIRE(items.Succeeded());
    const auto catalog = std::find_if(items.entries.begin(), items.entries.end(), [](const auto& item)
                                      {
                                          return item.itemId == kBoneHora;
                                      });
    REQUIRE(catalog != items.entries.end());
    REQUIRE(catalog->repairSkill == kGoldsmith);
    REQUIRE(catalog->repairLevel == 1);
    REQUIRE(catalog->repairItemQuantity == 1U);
    const std::uint32_t maximum = static_cast<std::uint32_t>(catalog->durability);
    // Fault 0 is the success path, 1 a failed save, 2 a lost save reply, 3 a missing material.
    const std::uint32_t fault = GENERATE(0U, 1U, 2U, 3U);
    INFO("fault " << fault);
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    auto            seed   = RepairSeed(500U, 50U, false, kGoldsmith);
    auto*           normal = FindCharacterItemPackage(seed, kCharacterItemPackageNormal);
    REQUIRE(normal);
    REQUIRE(normal->items.size() == 1U);
    normal->items[0].itemId = kBoneHora;
    seed.activeEquipment.entries.clear();
    if (fault != 3U)
    {
        normal->items.push_back(fixtures::MakeInventoryItem(0U, catalog->repairItem, 2U));
    }
    seed.parameters.mainSkillLevel = 10U;
    REQUIRE(seed.classLevels.SetLevelForClassId(bahamut::ClassIdFromValue(kGoldsmith), 10U));
    REQUIRE(seed.classExperience.SetExperienceForClassId(bahamut::ClassIdFromValue(kGoldsmith), 0U));
    Login(app, std::move(seed));
    auto experience = [](const CharacterCore& core)
    {
        return core.classExperience.GetExperienceForClassId(bahamut::ClassIdFromValue(kGoldsmith));
    };
    REQUIRE(Session(app).character->parameters.mainSkill == bahamut::ClassIdFromValue(kGoldsmith));
    REQUIRE(experience(*Session(app).character) == 0U);
    NpcRepairDatabase                           backend(bahamut::db::GetDatabase());
    bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
    backend.armed     = true;
    backend.failDebit = fault == 1;
    backend.lostAck   = fault == 2;
    if (fault == 2)
    {
        backend.afterCommit = [&]
        {
            backend.readUnavailable = true;
        };
    }
    std::vector<std::uint8_t> reference;
    bahamut::protocol::game::support::AppendLuaNil(reference);
    bahamut::protocol::game::support::AppendLuaItemRef(reference, kSessionId, 0U, 0U, static_cast<std::uint8_t>(kCharacterItemPackageNormal));
    bahamut::protocol::game::support::AppendLuaNil(reference);
    bahamut::protocol::game::support::AppendLuaEnd(reference);
    TestPlayer player(app, kSessionId);
    const auto command = player.StartEvent(bahamut::map::kStaticActorIdBase | 22013U, "commandForced", 2U, 0U, reference);
    INFO(command.errorName);
    const bool repaired = fault == 0U || fault == 2U;
    CHECK(RepairOpcodeCount(command, bahamut::protocol::MapServerOpcode::EndEvent) == 1);
    // Ending a CraftCommand event always sends one neutral X01 latch (SetCraftingOrb); the EXP row is the only other one.
    CHECK(RepairOpcodeCount(command, bahamut::protocol::MapServerOpcode::CommandResultX01) == (fault == 0U ? 2U : 1U));
    CHECK(experience(*Session(app).character) == (fault == 0U ? 100U : 0U));
    if (fault == 2U)
    {
        backend.readUnavailable = false;
        app.Runtime().TickInventoryReload();
        REQUIRE(Session(app).airshipInventoryStatus == AirshipInventoryStatus::Current);
        app.Runtime().TickInventoryReload();
    }
    const auto loaded = LoadCharacterCore(kSessionId);
    REQUIRE(loaded.Succeeded());
    CHECK(RepairItem(*Session(app).character).modifiers->durability == (repaired ? maximum : 500U));
    CHECK(RepairItem(*loaded.character).modifiers->durability == (repaired ? maximum : 500U));
    CHECK(experience(*Session(app).character) == (repaired ? 100U : 0U));
    CHECK(experience(*loaded.character) == (repaired ? 100U : 0U));
}

TEST_CASE("production self-repair requires the caller reference and the active repair class", "[map][lua][repair][npc-interaction]")
{
    constexpr std::uint32_t kBoneHora = 4020005U;
    QueryItems              repository;
    const auto              items = repository.GetItems();
    REQUIRE(items.Succeeded());
    const auto catalog = std::find_if(items.entries.begin(), items.entries.end(), [](const auto& item)
                                      {
                                          return item.itemId == kBoneHora;
                                      });
    REQUIRE(catalog != items.entries.end());
    REQUIRE(catalog->repairSkill == 32);
    const std::uint32_t maximum = static_cast<std::uint32_t>(catalog->durability);
    // Control repairs; each mismatch varies exactly one input.
    for (const std::string_view mode : { "control", "inactive-class", "peer-reference" })
    {
        INFO(mode);
        TestApplication app{ bahamut::test::ProductionMapStaticData() };
        auto            seed   = RepairSeed(500U, 50U, false, static_cast<std::uint8_t>(catalog->repairSkill));
        auto*           normal = FindCharacterItemPackage(seed, kCharacterItemPackageNormal);
        REQUIRE(normal);
        normal->items[0].itemId = kBoneHora;
        seed.activeEquipment.entries.clear();
        normal->items.push_back(fixtures::MakeInventoryItem(0U, catalog->repairItem, 2U));
        Login(app, std::move(seed));
        if (mode == "inactive-class")
        {
            // The stored Goldsmith level stays sufficient; only the active class changes.
            Session(app).character->parameters.mainSkill = bahamut::ClassId::Thm;
        }
        const auto material = [&]
        {
            const auto* package = FindCharacterItemPackage(*Session(app).character, kCharacterItemPackageNormal);
            REQUIRE(package);
            std::uint64_t total = 0;
            for (const auto& item : package->items)
            {
                if (item.itemId == catalog->repairItem && item.quality == 1)
                {
                    total += item.quantity;
                }
            }
            return total;
        };
        REQUIRE(Session(app).character->classLevels.GetLevelForClassId(bahamut::ClassId::Gsm).value_or(0) >= static_cast<std::uint16_t>(catalog->repairLevel));
        const auto                expBefore = Session(app).character->classExperience.GetExperienceForClassId(bahamut::ClassId::Gsm);
        const auto                gilBefore = RepairGil(*Session(app).character);
        std::vector<std::uint8_t> reference;
        bahamut::protocol::game::support::AppendLuaNil(reference);
        bahamut::protocol::game::support::AppendLuaItemRef(
            reference, mode == "peer-reference" ? kSessionId + 1U : kSessionId, 0U, 0U, static_cast<std::uint8_t>(kCharacterItemPackageNormal));
        bahamut::protocol::game::support::AppendLuaNil(reference);
        bahamut::protocol::game::support::AppendLuaEnd(reference);
        TestPlayer player(app, kSessionId);
        const auto command = player.StartEvent(bahamut::map::kStaticActorIdBase | 22013U, "commandForced", 2U, 0U, reference);
        INFO(command.errorName);
        const bool repaired = mode == "control";
        CHECK(RepairOpcodeCount(command, bahamut::protocol::MapServerOpcode::EndEvent) == 1);
        CHECK(Session(app).currentEventOwner == 0);
        CHECK(RepairItem(*Session(app).character).modifiers->durability == (repaired ? maximum : 500U));
        CHECK(material() == (repaired ? 1U : 2U));
        CHECK(RepairGil(*Session(app).character) == gilBefore);
        CHECK(Session(app).character->classExperience.GetExperienceForClassId(bahamut::ClassId::Gsm) == expBefore);
    }
}

TEST_CASE("production Garthrite settles one full gil stack and rejects a late reply", "[map][lua][npc][database][npc-interaction]")
{
    const auto      maximum = RepairCatalog().durability;
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    Login(app, RepairSeed(500U, kRepairPrice));
    REQUIRE(app.Runtime().SetActorHp(kSessionId, 1U).Succeeded());
    const auto floor = Session(app).character->nextGeneratedServerItemIdFloor;
    TestPlayer player(app, kSessionId);
    BeginRepair(app, player);
    app.TrackRuntimeItemIdsForCleanup(kSessionId);
    const auto accepted = AnswerRepair(player, true);
    REQUIRE(accepted.succeeded);
    REQUIRE(HasCall(accepted, "finishTalkTurn"));
    CHECK(RepairOpcodeCount(accepted, bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 1);
    CHECK(RepairOpcodeCount(accepted, bahamut::protocol::MapServerOpcode::InventoryEndChange) == 1);
    CHECK(RepairItem(*Session(app).character).modifiers->durability == maximum);
    CHECK(RepairGil(*Session(app).character) == 0);
    CHECK(Session(app).character->parameters.hp == 1U);
    CHECK(Session(app).character->nextGeneratedServerItemIdFloor == floor);
    CheckSavedRepair(maximum, 0);
    CheckConditionRecord(RequestRepairPackage(app).clientSends, kRepairInstance, maximum);
    CheckClosed(app, Reply(player));
    const auto late = AnswerRepair(player, true);
    CHECK_FALSE(HasCall(late, "confirmRepairItem"));
    CHECK_FALSE(HasCall(late, "finishTalkTurn"));
    CHECK(Session(app).currentEventOwner == 0);
    CHECK_FALSE(Session(app).eventCoroutineWait);
    CheckSavedRepair(maximum, 0);
}

TEST_CASE("production Garthrite refuses the original quote after native target changes", "[map][lua][npc][database][npc-interaction]")
{
    for (const std::string mode : { "condition", "replacement", "unequip", "slot", "funds" })
    {
        INFO(mode);
        TestApplication app{ bahamut::test::ProductionMapStaticData() };
        // Replacing the war-only sallet uses an eligible class; other controls retain their seed.
        Login(app, RepairSeed(500U, kRepairGil, mode == "slot", mode == "replacement" ? static_cast<std::uint8_t>(bahamut::ClassId::Gla) : static_cast<std::uint8_t>(bahamut::ClassId::Thm)));
        TestPlayer player(app, kSessionId);
        BeginRepair(app, player);
        app.TrackRuntimeItemIdsForCleanup(kSessionId);
        std::uint32_t expectedCondition = 500;
        std::uint64_t expectedGil       = kRepairGil;
        if (mode == "condition")
        {
            auto&       core   = *Session(app).character;
            const auto* normal = FindCharacterItemPackage(core, kCharacterItemPackageNormal);
            const auto  at     = std::find_if(normal->items.begin(), normal->items.end(), [](const auto& item)
                                              {
                                             return item.serverItemId == kRepairInstance;
                                              });
            REQUIRE(at != normal->items.end());
            InventoryOperation wear;
            wear.kind               = InventoryOperationKind::UpdateItemWear;
            wear.packageId          = kCharacterItemPackageNormal;
            wear.slot               = static_cast<std::uint16_t>(at - normal->items.begin());
            wear.serverItemId       = at->serverItemId;
            wear.itemId             = at->itemId;
            wear.expectedDurability = 500;
            wear.targetDurability   = 499;
            wear.expectedSpiritbond = 17;
            wear.targetSpiritbond   = 17;
            const auto plan         = ApplyInventoryOperations(core, kSessionId, std::span{ &wear, 1 });
            REQUIRE(plan.Succeeded());
            REQUIRE(bahamut::test::SaveItemChanges(core.id, plan.stateChanges).Succeeded());
            expectedCondition = 499;
        }
        else if (mode == "replacement")
        {
            REQUIRE(app.Runtime().Inventory().ItemPackageAddItem(kSessionId, kSessionId, 0, 8011608, 1, 1).Succeeded());
            app.TrackRuntimeItemIdsForCleanup(kSessionId);
            REQUIRE(FindCharacterItemPackage(*Session(app).character, 0)->items.size() == 2);
            CHECK(RepairItem(*Session(app).character).quantity == 1);
            const std::array<std::uint16_t, 1> equipment{ 8 }, source{ 1 };
            REQUIRE(app.Runtime().Inventory().EquipmentSet(kSessionId, kSessionId, equipment, source, 0).Succeeded());
        }
        else if (mode == "unequip")
        {
            // A live projection refusal control: normal admission/quote is
            // real, but this fixture removes the association directly. The
            // saved association remains to discriminate the early gate.
            std::erase_if(Session(app).character->activeEquipment.entries,
                          [](const auto& entry)
                          {
                              return entry.equipSlot == 8;
                          });
        }
        else if (mode == "slot")
        {
            REQUIRE(app.Runtime().Inventory().ItemPackageRemoveItemAtSlot(kSessionId, kSessionId, 0, 0, 1).Succeeded());
            CHECK(FindCharacterItemPackage(*Session(app).character, 0)->items.front().serverItemId == kRepairInstance);
        }
        else
        {
            REQUIRE(app.Runtime().Inventory().ItemPackageRemoveItem(kSessionId, kSessionId, 99, 1000001, kGilLeft + 1U, 1).Succeeded());
            // One gil short of the quoted price.
            expectedGil = kRepairPrice - 1U;
        }
        const auto refused = AnswerRepair(player, true);
        if (mode == "funds")
        {
            // The normal Lua funds precheck may refuse without recording an
            // intent; generic finish ownership still closes that path.
            REQUIRE(HasCall(refused, "finishTalkTurn"));
            CheckClosed(app, Reply(player));
        }
        else
        {
            CheckRepairFailure(app, refused);
            CHECK(RepairOpcodeCount(refused, bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 0);
        }
        CheckSavedRepair(expectedCondition, expectedGil);
        REQUIRE(HasCall(StartTalk(player, PublicNpc(150U, "Garthrite").actorId), "talkWelcome"));
        REQUIRE(HasCall(Reply(player, { 0 }), "finishTalkTurn"));
        CheckClosed(app, Reply(player));
    }
}

TEST_CASE("production Garthrite distinguishes definite rollback from lost save reply", "[map][lua][npc][database][npc-interaction]")
{
    const auto maximum = RepairCatalog().durability;
    for (const bool lost : { false, true })
    {
        INFO(lost);
        TestApplication app{ bahamut::test::ProductionMapStaticData() };
        Login(app, RepairSeed());
        TestPlayer player(app, kSessionId);
        BeginRepair(app, player);
        NpcRepairDatabase backend(bahamut::db::GetDatabase());
        {
            bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
            backend.armed     = true;
            backend.failDebit = !lost;
            backend.lostAck   = lost;
            const auto failed = AnswerRepair(player, true);
            CheckRepairFailure(app, failed);
            CHECK(Session(app).airshipInventoryStatus == AirshipInventoryStatus::Current);
            CHECK_FALSE(Session(app).pendingAirshipTransaction);
            CheckSavedRepair(lost ? maximum : 500U, lost ? kGilLeft : kRepairGil);
            CHECK(RepairItem(*Session(app).character).modifiers->durability == (lost ? maximum : 500U));
            CHECK(RepairGil(*Session(app).character) == (lost ? kGilLeft : kRepairGil));
            CHECK(RepairOpcodeCount(failed, bahamut::protocol::MapServerOpcode::InventoryBeginChange) == (lost ? 1U : 0U));
            // Lost ACK publishes only the later definite fenced projection,
            // not the discarded purchase plan or a success dialogue.
            REQUIRE(backend.conditionBinds.size() == 12U);
            CHECK(bahamut::db::testing::ParamAs<std::uint32_t>(backend.conditionBinds[0]) == maximum);
            CHECK(bahamut::db::testing::ParamAs<std::uint32_t>(backend.conditionBinds[1]) == kSessionId);
            CHECK(bahamut::db::testing::ParamAs<std::uint16_t>(backend.conditionBinds[2]) == 0U);
            CHECK(bahamut::db::testing::ParamAs<std::uint16_t>(backend.conditionBinds[3]) == 0U);
            CHECK(bahamut::db::testing::ParamAs<std::uint64_t>(backend.conditionBinds[4]) == kRepairInstance);
            CHECK(bahamut::db::testing::ParamAs<std::uint32_t>(backend.conditionBinds[5]) == 8011608U);
            CHECK(bahamut::db::testing::ParamAs<std::uint32_t>(backend.conditionBinds[6]) == 1U);
            CHECK(bahamut::db::testing::ParamAs<std::uint8_t>(backend.conditionBinds[7]) == 1U);
            CHECK(bahamut::db::testing::ParamAs<std::uint16_t>(backend.conditionBinds[8]) == 8U);
            CHECK(bahamut::db::testing::ParamAs<std::uint16_t>(backend.conditionBinds[9]) == 22U);
            CHECK(bahamut::db::testing::ParamAs<std::uint8_t>(backend.conditionBinds[10]) == 22U);
            CHECK(bahamut::db::testing::ParamAs<std::uint32_t>(backend.conditionBinds[11]) == 500U);
            CHECK_FALSE(HasCallPacket(failed, "finishTalkTurn"));
        }
    }
}

TEST_CASE("production Garthrite unknown readback blocks actual operation preparation until fenced resync", "[map][lua][npc][database][npc-interaction]")
{
    const auto      maximum = RepairCatalog().durability;
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    Login(app, RepairSeed());
    TestPlayer player(app, kSessionId);
    BeginRepair(app, player);
    auto peerCore = MatureCharacter(150U, PublicNpc(150U, "Garthrite").position);
    peerCore.id   = 0x101U;
    peerCore.name = "Repair Peer";
    AddGil(peerCore, 50);
    app.RegisterCharacter(std::move(peerCore));
    TestPlayer peer(app, 0x101U);
    REQUIRE(peer.Login().succeeded);
    const auto peerComplete = BuildZoneInCompletePacket(0x101U, 0U);
    REQUIRE(peerComplete);
    REQUIRE(fixtures::ProcessClientSubPacket(app.Runtime(), *peerComplete).Succeeded());
    const auto* peerSession = app.Runtime().Sessions().GetSession(0x101U);
    REQUIRE((peerSession && peerSession->character));
    REQUIRE(peerSession->zoneInComplete);
    const auto        floor = Session(app).character->nextGeneratedServerItemIdFloor;
    NpcRepairDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        backend.armed       = true;
        backend.lostAck     = true;
        backend.afterCommit = [&]
        {
            backend.readUnavailable = true;
        };
        const auto unknown = AnswerRepair(player, true);
        CheckRepairFailure(app, unknown);
        CHECK(RepairOpcodeCount(unknown, bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 0);
        CHECK(Session(app).airshipInventoryStatus == AirshipInventoryStatus::CacheResyncRequired);
        CHECK_FALSE(Session(app).pendingAirshipTransaction);
        CHECK(RepairItem(*Session(app).character).modifiers->durability == 500);
        CHECK(RepairGil(*Session(app).character) == kRepairGil);
        const auto writes = backend.writes.load();
        CHECK_FALSE(app.Runtime().Inventory().ItemPackageAddItem(kSessionId, kSessionId, 99, 1000001, 7, 1).Succeeded());
        CHECK_FALSE(app.Runtime().Inventory().ItemPackageAddItem(kSessionId, kSessionId, 0, 8011608, 1, 1).Succeeded());
        const std::array<std::uint16_t, 1> equipment{ 8 }, source{ 0 };
        CHECK_FALSE(app.Runtime().Inventory().EquipmentSet(kSessionId, kSessionId, equipment, source, 0).Succeeded());
        CHECK_FALSE(app.Runtime().Inventory().ItemPackageRepairItem(kSessionId, kSessionId, 0, 0).Succeeded());
        const auto hostTrade = app.Runtime().Inventory().StartTradeTransaction(1, kSessionId, 0x101U);
        CHECK_FALSE(hostTrade.Succeeded());
        CHECK(hostTrade.characterRepositoryError == CharacterRepositoryError::TransactionFailed);
        const auto peerTrade = app.Runtime().Inventory().StartTradeTransaction(2, 0x101U, kSessionId);
        CHECK_FALSE(peerTrade.Succeeded());
        CHECK(peerTrade.characterRepositoryError == CharacterRepositoryError::TransactionFailed);
        CHECK(backend.writes.load() == writes);
        CHECK(Session(app).character->nextGeneratedServerItemIdFloor == floor);
        backend.readUnavailable = false;
        const auto recovered    = app.Runtime().Movement().EnsureAirshipRecovered(kSessionId);
        REQUIRE(recovered.Succeeded());
        CHECK(Session(app).airshipInventoryStatus == AirshipInventoryStatus::Current);
        CHECK(RepairItem(*Session(app).character).modifiers->durability == maximum);
        CHECK(RepairGil(*Session(app).character) == kGilLeft);
        CheckSavedRepair(maximum, kGilLeft);
        REQUIRE(app.Runtime().Inventory().ItemPackageAddItem(kSessionId, kSessionId, 99, 1000001, 7, 1).Succeeded());
        CheckSavedRepair(maximum, kGilLeft + 7U);
    }
}

TEST_CASE("production Garthrite repair-all asks once and settles every item together", "[map][lua][npc][database][npc-interaction]")
{
    // Bone Hora level 5 HQ, sallet level 30, Sentinel's Gauntlets level 50, belt level 15.
    constexpr std::uint32_t kHora      = 4020005U;
    constexpr std::uint32_t kBelt      = 8090608U;
    constexpr std::uint32_t kSallet    = 8011608U;
    constexpr std::uint32_t kGauntlets = 8070112U;
    constexpr std::array    kPieces{ kHora, kSallet, kGauntlets, kBelt };
    constexpr std::uint32_t kTotal = 3U + 90U + 250U + 23U;
    const std::uint32_t     gil    = GENERATE_COPY(kTotal - 1U, kTotal + 10U);
    const bool              accept = GENERATE(true, false);
    INFO("gil " << gil << " accept " << accept);
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    auto            seed   = RepairSeed(500U, gil);
    auto*           normal = FindCharacterItemPackage(seed, kCharacterItemPackageNormal);
    REQUIRE(normal);
    for (const auto& [itemId, slot] : { std::pair<std::uint32_t, std::uint16_t>{ kBelt, 15U }, { kGauntlets, 13U }, { kHora, 0U } })
    {
        auto piece      = fixtures::MakeInventoryItem(0U, itemId, 1U);
        piece.quality   = itemId == kHora ? 2U : 1U;
        piece.modifiers = CharacterItemModifiers{ .durability = 500U };
        normal->items.push_back(piece);
        seed.activeEquipment.entries.push_back({ slot, piece.serverItemId, itemId, normal->items.size() - 1 });
    }
    Login(app, std::move(seed));
    const auto condition = [](const CharacterCore& core, std::uint32_t itemId)
    {
        const auto* package = FindCharacterItemPackage(core, kCharacterItemPackageNormal);
        REQUIRE(package);
        const auto item = std::find_if(package->items.begin(), package->items.end(), [itemId](const auto& entry)
                                       {
                                           return entry.itemId == itemId;
                                       });
        REQUIRE(item != package->items.end());
        REQUIRE(item->modifiers);
        return item->modifiers->durability;
    };
    TestPlayer player(app, kSessionId);
    REQUIRE(HasCall(StartTalk(player, PublicNpc(150U, "Garthrite").actorId), "talkWelcome"));
    REQUIRE(HasCall(Reply(player, { 1 }), "selectItem"));
    auto result = Reply(player, { -1 });

    if (gil < kTotal)
    {
        CHECK_FALSE(HasCall(result, "confirmRepairItem"));
        REQUIRE(HasCall(result, "finishTalkTurn"));
    }
    else
    {
        CHECK_FALSE(HasCall(result, "confirmRepairItem"));
        const auto question = Call(result, "askRestrictChoices");
        REQUIRE(question.size() == 9);
        // The repairer owns the question's text bank.
        CheckActor(question[0], PublicNpc(150U, "Garthrite").actorId);
        CHECK(question[1].numberValue == 9);
        for (std::size_t flag = 0; flag < 5; ++flag)
        {
            CHECK(question[2 + flag].boolValue == (flag >= 3));
        }
        CHECK(question[7].numberValue == kTotal);
        CHECK(question[8].numberValue == gil);
        result = Reply(player, { accept ? 5 : 4 });
        INFO(result.errorName);
        REQUIRE(result.succeeded);
        CHECK_FALSE(HasCall(result, "askRestrictChoices"));
        CHECK(RepairOpcodeCount(result, bahamut::protocol::MapServerOpcode::InventoryBeginChange) == (accept ? 1U : 0U));
        REQUIRE(HasCall(result, "finishTalkTurn"));
    }
    const bool                         repaired = gil >= kTotal && accept;
    std::vector<std::array<double, 3>> expectedLines;
    if (repaired)
    {
        for (const std::uint32_t itemId : kPieces)
        {
            expectedLines.push_back({ static_cast<double>(itemId), itemId == kHora ? 2.0 : 1.0, RestoredPercent(itemId) });
        }
    }
    CHECK(RepairLines(result) == expectedLines);
    CheckClosed(app, Reply(player));

    const auto loaded = LoadCharacterCore(kSessionId);
    REQUIRE(loaded.Succeeded());
    CHECK(RepairGil(*loaded.character) == (repaired ? gil - kTotal : gil));
    for (const std::uint32_t itemId : kPieces)
    {
        CAPTURE(itemId);
        if (repaired)
        {
            CHECK(condition(*loaded.character, itemId) > 500U);
        }
        else
        {
            CHECK(condition(*loaded.character, itemId) == 500U);
        }
    }
}

TEST_CASE("production Garthrite late save cannot close or apply into a replacement event", "[map][lua][npc][database][npc-interaction]")
{
    const auto      maximum = RepairCatalog().durability;
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    Login(app, RepairSeed());
    TestPlayer player(app, kSessionId);
    BeginRepair(app, player);
    const auto        generation      = Session(app).registrationGeneration;
    std::uint64_t     replacementWait = 0;
    NpcRepairDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        backend.armed       = true;
        backend.afterCommit = [&]
        {
            // Normal admission and Login replace the registration; no direct
            // assignment of generation, event or streamed identity is used.
            REQUIRE(player.Login().succeeded);
            CompleteZoneIn(app);
            REQUIRE(app.Runtime().Inventory().ItemPackageAddItem(kSessionId, kSessionId, 99, 1000001, 7, 1).Succeeded());
            REQUIRE(HasCall(StartTalk(player, PublicNpc(150U, "Garthrite").actorId), "talkWelcome"));
            REQUIRE(Session(app).eventCoroutineWait);
            replacementWait = Session(app).eventCoroutineWait->coroutineId;
        };
        const auto old = AnswerRepair(player, true);
        REQUIRE_FALSE(old.succeeded);
        CHECK_FALSE(HasCallPacket(old, "finishTalkTurn"));
        CHECK(RepairOpcodeCount(old, bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 0);
        CHECK(RepairOpcodeCount(old, bahamut::protocol::MapServerOpcode::EndEvent) == 0);
        REQUIRE(Session(app).registrationGeneration != generation);
        REQUIRE(Session(app).eventCoroutineWait);
        CHECK(Session(app).eventCoroutineWait->coroutineId == replacementWait);
        CHECK(RepairGil(*Session(app).character) == kRepairGil + 7U - kRepairPrice);
        CHECK(Session(app).airshipInventoryStatus == AirshipInventoryStatus::Current);
        CheckSavedRepair(maximum, kRepairGil + 7U - kRepairPrice);
        REQUIRE(HasCall(Reply(player, { 0 }), "finishTalkTurn"));
        CheckClosed(app, Reply(player));
    }
}

TEST_CASE("production Garthrite save and fresh native admission share the character lock", "[map][lua][npc][database][npc-interaction]")
{
    RepairProcessSettingsScope settings;
    bahamut::settings::Init(std::filesystem::current_path());
    const auto      maximum = RepairCatalog().durability;
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    Login(app, RepairSeed());
    TestPlayer player(app, kSessionId);
    BeginRepair(app, player);
    SeededMapRuntime  fresh(app.Runtime().Zones());
    NpcRepairDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        backend.GateCommit();
        backend.armed      = true;
        auto       writer  = std::async(std::launch::async, [&]
                                        {
                                     return AnswerRepair(player, true);
                                        });
        const bool waiting = backend.WaitCommit();
        auto       reader  = std::async(std::launch::async, [&]
                                        {
                                     const auto  begin   = fresh.ProcessSessionBegin({ kSessionId, true });
                                     const auto* session = fresh.Sessions().GetSession(kSessionId);
                                     return std::pair{ begin.Succeeded(), session && session->character ? session->character : std::optional<CharacterCore>{} };
                                        });
        const bool reached = backend.WaitAdmission();
        const bool blocked = reader.wait_for(std::chrono::milliseconds(100)) == std::future_status::timeout;
        backend.Release();
        const auto saved    = writer.get();
        const auto admitted = reader.get();
        // Both worker connections have completed before process settings restore.
        REQUIRE(waiting);
        REQUIRE(reached);
        REQUIRE(blocked);
        REQUIRE(saved.succeeded);
        REQUIRE(admitted.first);
        REQUIRE(admitted.second);
        CHECK(RepairItem(*admitted.second).modifiers->durability == maximum);
        CHECK(RepairGil(*admitted.second) == kGilLeft);
        CHECK(RepairItem(*Session(app).character).modifiers->durability == maximum);
        CheckSavedRepair(maximum, kGilLeft);
    }
    CheckClosed(app, Reply(player));
}

TEST_CASE("production Garthrite E09 raw absence and stored zero retain native load menu and wire meaning", "[map][lua][npc][database][npc-interaction]")
{
    const auto maximum = RepairCatalog().durability;
    for (const std::optional<std::uint32_t> condition : { std::optional<std::uint32_t>{}, std::optional<std::uint32_t>{ 0 }, std::optional<std::uint32_t>{ 42 } })
    {
        INFO(condition.value_or(maximum));
        TestApplication app{ bahamut::test::ProductionMapStaticData() };
        Login(app, RepairSeed(condition));
        TestPlayer player(app, kSessionId);
        auto       raw = bahamut::db::PreparedStmt("SELECT COUNT(*) AS n FROM item_instance_modifiers WHERE item_instance_id=?", kRepairInstance);
        REQUIRE(raw);
        REQUIRE(raw->Next());
        CHECK(raw->Get<std::uint32_t>("n") == (condition ? 1U : 0U));
        CHECK(RepairItem(*Session(app).character).modifiers->durability == condition.value_or(maximum));
        CheckConditionRecord(RequestRepairPackage(app).clientSends, kRepairInstance, condition.value_or(maximum));
        const auto* currency = FindCharacterItemPackage(*Session(app).character, kCharacterItemPackageCurrencyCrystals);
        REQUIRE(currency);
        REQUIRE(currency->items.size() == 1);
        CHECK_FALSE(currency->items.front().modifiers);
        CheckConditionRecord(RequestRepairPackage(app, kCharacterItemPackageCurrencyCrystals).clientSends,
                             currency->items.front().serverItemId,
                             std::nullopt);
        REQUIRE(HasCall(StartTalk(player, PublicNpc(150U, "Garthrite").actorId), "talkWelcome"));
        REQUIRE(HasCall(Reply(player, { 1 }), "selectItem"));
        const auto choice = Reply(player, { 3, 1 });
        if (!condition)
        {
            CHECK_FALSE(HasCall(choice, "confirmRepairItem"));
            REQUIRE(HasCall(choice, "say"));
            REQUIRE(HasCall(Reply(player, {}), "finishTalkTurn"));
            CHECK(RepairGil(*Session(app).character) == kRepairGil);
            auto loaded = LoadCharacterCore(kSessionId);
            REQUIRE(loaded.Succeeded());
            CHECK(RepairItem(*loaded.character).modifiers->durability == maximum);
            auto stillAbsent = bahamut::db::PreparedStmt("SELECT COUNT(*) AS n FROM item_instance_modifiers WHERE item_instance_id=?", kRepairInstance);
            REQUIRE(stillAbsent);
            REQUIRE(stillAbsent->Next());
            CHECK(stillAbsent->Get<std::uint32_t>("n") == 0);
        }
        else
        {
            const auto quote = Call(choice, "confirmRepairItem");
            REQUIRE(quote.size() == 4);
            CHECK(quote[1].numberValue == kRepairPrice);
            CHECK(quote[3].numberValue == 1);
            REQUIRE(HasCall(AnswerRepair(player, true), "finishTalkTurn"));
            CheckSavedRepair(maximum, kGilLeft);
            CheckConditionRecord(RequestRepairPackage(app).clientSends, kRepairInstance, maximum);
        }
        CheckClosed(app, Reply(player));
    }
}

TEST_CASE("production Garthrite decline leaves condition and gil unchanged", "[map][lua][npc][database][npc-interaction]")
{
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    Login(app, RepairSeed());
    TestPlayer player(app, kSessionId);
    BeginRepair(app, player);
    const auto declined = AnswerRepair(player, false);
    REQUIRE(declined.succeeded);
    REQUIRE(HasCall(declined, "finishTalkTurn"));
    CHECK(RepairOpcodeCount(declined, bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 0);
    CHECK(RepairItem(*Session(app).character).modifiers->durability == 500);
    CHECK(RepairGil(*Session(app).character) == kRepairGil);
    CheckSavedRepair(500, kRepairGil);
    CheckClosed(app, Reply(player));
}

TEST_CASE("production Guildleve publisher exposes only saved first-visit allowances", "[map][lua][npc][database][npc-interaction]")
{
    using bahamut::db::testing::ParamAs;
    using bahamut::db::testing::Row;
    constexpr const char* lock   = "SELECT id FROM chara WHERE id = ? FOR UPDATE";
    constexpr const char* read   = "SELECT allowance, last_boundary_utc FROM chara_guildleve_allowance WHERE character_id = ? FOR UPDATE";
    constexpr const char* insert = "INSERT INTO chara_guildleve_allowance (character_id, allowance, last_boundary_utc) VALUES (?, ?, ?)";
    for (const bool refuseCommit : { false, true })
    {
        INFO(refuseCommit);
        TestApplication app{ bahamut::test::ProductionMapStaticData() };
        const auto      publisher = PublicNpc(155U, "Gontrant");
        REQUIRE(publisher.classPath.ends_with("/PopulaceGuildlevePublisher"));
        Login(app, MatureCharacter(publisher.zoneId, publisher.position));
        TestPlayer player(app, kSessionId);
        const auto characterId = Session(app).character->id;
        // Keep production setup on its connector; inject only this visit's transaction.
        bahamut::db::testing::KeyedFakeDatabase database;
        database.onSelect(lock, { "id" }, { Row{ static_cast<std::int64_t>(characterId) } });
        database.onSelect(read, { "allowance", "last_boundary_utc" });
        database.onUpdate(insert, 1);
        database.onSelect(std::string(bahamut::map::kReadPublisherRegionalSql), { "slot", "guildleve_id", "attempt_state", "attempt_count", "reward_gil", "reward_exp", "difficulty", "completion_time", "reward_claimed" });
        database.onSelect(std::string(bahamut::map::kReadPublisherOffersSql), { "pack_id", "slot", "guildleve_id", "generation" });
        database.onSelect(std::string(bahamut::map::kReadPublisherCycleSql), { "last_boundary_utc", "last_generation" });
        database.onSelect(std::string(bahamut::map::kReadPublisherHistorySql), { "guildleve_id" });
        database.onSelect(std::string(bahamut::map::kReadFactionCreditsSql), { "faction_id", "credits" });
        database.onUpdate(std::string(bahamut::map::kSavePublisherOfferSql), 1);
        database.onUpdate("INSERT INTO chara_guildleve_offer_cycle (character_id, publisher_id, category, last_boundary_utc, last_generation) VALUES (?, ?, 0, ?, ?)", 1);
        if (refuseCommit)
        {
            database.onFailure("COMMIT", 1);
        }
        bahamut::db::testing::ScopedDatabaseInstall install(&database);
        const auto                                  before  = static_cast<std::int64_t>(std::time(nullptr));
        const auto                                  started = StartTalk(player, publisher.actorId);
        const auto                                  after   = static_cast<std::int64_t>(std::time(nullptr));
        INFO(started.errorName);
        REQUIRE(started.succeeded);
        const auto offerWrites = static_cast<std::size_t>(std::count_if(database.calls.begin(), database.calls.end(), [](const auto& call)
                                                                        {
                                                                            return call.query == std::string(bahamut::map::kSavePublisherOfferSql);
                                                                        }));
        REQUIRE(offerWrites != 0U);
        REQUIRE(database.calls.size() == 11U + offerWrites + (refuseCommit ? 1U : 0U));
        CHECK(database.calls[0].query == "START TRANSACTION");
        CHECK(database.calls[1].query == lock);
        CHECK(database.calls[2].query == read);
        CHECK(database.calls[3].query == insert);
        CHECK(database.calls[10U + offerWrites].query == "COMMIT");
        REQUIRE(database.calls[3].params.size() == 3U);
        CHECK(ParamAs<std::uint32_t>(database.calls[3].params[0]) == characterId);
        CHECK(ParamAs<std::uint16_t>(database.calls[3].params[1]) == 8U);
        std::vector<std::string> messages;
        for (const auto& packet : started.clientSends)
        {
            if (packet.opcode != static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SendMessage))
            {
                continue;
            }
            REQUIRE(packet.payload.size() > bahamut::protocol::map::kSendMessageTextOffset);
            const auto first = packet.payload.begin() + bahamut::protocol::map::kSendMessageTextOffset;
            const auto last  = std::find(first, packet.payload.end(), std::uint8_t{ 0 });
            REQUIRE(last != packet.payload.end());
            messages.emplace_back(first, last);
        }
        REQUIRE(messages.size() == 1U);
        if (refuseCommit)
        {
            CHECK(database.calls[11U + offerWrites].query == "ROLLBACK");
            CHECK(messages[0] == "The guildleve allowance service is unavailable.");
            CHECK_FALSE(HasCall(started, "eventTalkType"));
            CheckClosed(app, started);
        }
        else
        {
            const std::string prefix = "Guildleve allowances: 8. Next reset in ";
            const std::string suffix = " seconds.";
            REQUIRE(messages[0].starts_with(prefix));
            REQUIRE(messages[0].ends_with(suffix));
            const auto*  first   = messages[0].data() + prefix.size();
            const auto*  last    = messages[0].data() + messages[0].size() - suffix.size();
            std::int64_t seconds = 0;
            const auto   parsed  = std::from_chars(first, last, seconds);
            REQUIRE(parsed.ec == std::errc{});
            REQUIRE(parsed.ptr == last);
            const auto nextBoundary = ParamAs<std::int64_t>(database.calls[3].params[2]) + bahamut::map::kGuildleveBoundarySeconds;
            // The real resolver samples time during StartTalk; bound its displayed result by those samples.
            CHECK(seconds >= std::max(std::int64_t{ 0 }, nextBoundary - after));
            CHECK(seconds <= std::max(std::int64_t{ 0 }, nextBoundary - before));
            REQUIRE(HasCall(started, "eventTalkType"));
            CHECK(Session(app).currentEventOwner == publisher.actorId);
            CHECK(Session(app).eventCoroutineWait.has_value());
            CheckClosed(app, Reply(player, { 0 }));
        }
    }
}

TEST_CASE("production Guildleve publisher never offers a held back leve", "[map][lua][npc][database][npc-interaction]")
{
    using bahamut::db::testing::ParamAs;
    using bahamut::db::testing::Row;
    constexpr const char* lock   = "SELECT id FROM chara WHERE id = ? FOR UPDATE";
    constexpr const char* read   = "SELECT allowance, last_boundary_utc FROM chara_guildleve_allowance WHERE character_id = ? FOR UPDATE";
    constexpr const char* insert = "INSERT INTO chara_guildleve_allowance (character_id, allowance, last_boundary_utc) VALUES (?, ?, ?)";
    // 11661 is marked held back for this run only; the rest of pack 103 stays on offer.
    constexpr std::uint16_t kHeld = 11661, kPack = 103;
    TestApplication         app{ bahamut::test::MapStaticDataWithHeldBackGuildleve(kHeld) };
    const auto              publisher = PublicNpc(175U, "Totonawa");
    REQUIRE(publisher.classPath.ends_with("/PopulaceGuildlevePublisher"));
    Login(app, MatureCharacter(publisher.zoneId, publisher.position));
    TestPlayer                              player(app, kSessionId);
    const auto                              characterId = Session(app).character->id;
    bahamut::db::testing::KeyedFakeDatabase database;
    database.onSelect(lock, { "id" }, { Row{ static_cast<std::int64_t>(characterId) } });
    database.onSelect(read, { "allowance", "last_boundary_utc" });
    database.onUpdate(insert, 1);
    database.onSelect(std::string(bahamut::map::kReadPublisherRegionalSql), { "slot", "guildleve_id", "attempt_state", "attempt_count", "reward_gil", "reward_exp", "difficulty", "completion_time", "reward_claimed" });
    database.onSelect(std::string(bahamut::map::kReadPublisherOffersSql), { "pack_id", "slot", "guildleve_id", "generation" });
    database.onSelect(std::string(bahamut::map::kReadPublisherCycleSql), { "last_boundary_utc", "last_generation" });
    database.onSelect(std::string(bahamut::map::kReadPublisherHistorySql), { "guildleve_id" });
    database.onSelect(std::string(bahamut::map::kReadFactionCreditsSql), { "faction_id", "credits" });
    database.onUpdate(std::string(bahamut::map::kSavePublisherOfferSql), 1);
    database.onUpdate("INSERT INTO chara_guildleve_offer_cycle (character_id, publisher_id, category, last_boundary_utc, last_generation) VALUES (?, ?, 0, ?, ?)", 1);
    bahamut::db::testing::ScopedDatabaseInstall install(&database);
    const auto                                  started = StartTalk(player, publisher.actorId);
    REQUIRE(started.succeeded);
    std::set<std::uint16_t> offered;
    for (const auto& call : database.calls)
    {
        if (call.query == std::string(bahamut::map::kSavePublisherOfferSql) && ParamAs<std::uint16_t>(call.params[2]) == kPack)
        {
            offered.insert(ParamAs<std::uint16_t>(call.params[4]));
        }
    }
    CHECK(offered.contains(11662));
    CHECK_FALSE(offered.contains(kHeld));
}

TEST_CASE("every placed Guildleve outside the held list is offered by a placed publisher pack", "[map][guildleve][npc-interaction]")
{
    using namespace bahamut::map;
    std::set<std::uint32_t> placed;
    for (const auto zoneId : { 133U, 155U, 175U })
    {
        for (const auto& actor : bahamut::test::ProductionActorSpawnDefinitions(zoneId))
        {
            if (actor.classPath.ends_with("/PopulaceGuildlevePublisher"))
            {
                placed.insert(actor.actorClassId);
            }
        }
    }
    std::set<std::uint32_t> withPlacement;
    for (const auto& entry : bahamut::test::ProductionMapStaticData()->guildleves)
    {
        if (entry.placement != nullptr)
        {
            withPlacement.insert(entry.guildleveId);
        }
    }
    REQUIRE(withPlacement.size() == 482);

    std::set<std::uint32_t> offered;
    for (const auto& pack : kGuildlevePublisherPacks)
    {
        INFO(pack.packId);
        CHECK(placed.contains(pack.publisherId));
        CHECK(pack.count >= 1);
        std::set<std::uint16_t> seen;
        for (std::size_t index = 0; index < pack.guildleveIds.size(); ++index)
        {
            const auto id = pack.guildleveIds[index];
            if (index >= pack.count)
            {
                CHECK(id == 0);
                continue;
            }
            CHECK(id != 0);
            CHECK(seen.insert(id).second);
            CHECK(FindGuildlevePublisherReward(id) != nullptr);
            offered.insert(id);
            // A battle pack can list a leve without a placement, which the camp refuses.
            if (pack.menu != GuildlevePublisherMenu::Battlecraft)
            {
                CHECK(withPlacement.contains(id));
            }
        }
    }

    const auto& drybone = *FindGuildlevePublisherPack(1001371, 102);
    CHECK(std::find(drybone.guildleveIds.begin(), drybone.guildleveIds.end(), 11643) != drybone.guildleveIds.end());

    // These camp and legacy leves have no publisher route yet.
    // A new one must not join them silently.
    std::set<std::uint32_t> unrouted = { 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 10802, 11602, 12402 };
    for (const std::uint32_t first : { 10829U, 10869U, 10889U, 11629U, 11649U, 11669U, 12429U, 12449U, 12469U })
    {
        for (std::uint32_t id = first; id < first + 7; ++id)
        {
            unrouted.insert(id);
        }
    }
    // These leves have no spawn rows either, so a run of one would spawn nothing.
    for (const std::uint32_t id : { 10849U, 10850U, 10851U, 10852U, 10853U, 10854U, 10855U, 10910U, 10911U, 10912U, 10913U, 10914U, 10915U, 10930U, 10931U, 10932U, 10933U, 10934U, 10935U, 10941U, 10942U, 10943U, 10945U, 10946U, 10947U, 10948U, 10961U, 10962U, 10963U, 10965U, 10966U, 10967U, 10968U, 10981U, 10982U, 10983U, 10984U, 10985U, 10986U, 10987U, 10988U, 11001U, 11002U, 11003U, 11005U, 11006U, 11007U, 11008U, 11021U, 11022U, 11023U, 11024U, 11025U, 11026U, 11027U, 11028U, 11041U, 11042U, 11043U, 11044U, 11045U, 11046U, 11047U, 11048U, 11441U, 11442U, 11443U, 11444U, 11445U, 11446U, 11447U, 11448U, 11449U, 11450U, 11451U, 11452U, 11453U, 11454U, 11455U, 11730U, 11731U, 11732U, 11733U, 11734U, 11735U, 12510U, 12511U, 12512U, 12513U, 12514U, 12515U })
    {
        unrouted.insert(id);
    }
    std::set<std::uint32_t> missing;
    for (const auto id : withPlacement)
    {
        if (!offered.contains(id))
        {
            missing.insert(id);
        }
    }
    CHECK(missing == unrouted);
}

TEST_CASE("production passive Guildleve publishers keep the local gate inert", "[map][lua][npc][database][local-publisher][npc-interaction]")
{
    for (const auto& [zoneId, name] : std::array{ std::pair{ 133U, "Tmokkri" }, std::pair{ 155U, "Tierney" }, std::pair{ 175U, "Eustace" } })
    {
        INFO(name);
        auto data = std::make_shared<bahamut::map::MapStaticData>(*bahamut::test::ProductionMapStaticData());
        data->localGuildleves.clear(); // Deliberate disabled/readiness interface, with production scripts and event dispatch.
        TestApplication app{ data };
        const auto      publisher = PublicNpc(zoneId, name);
        REQUIRE(publisher.classPath.ends_with("/PopulacePassiveGLPublisher"));
        auto character = MatureCharacter(publisher.zoneId, publisher.position);
        character.localGuildleves.push_back({ 0, 120005, false, false });
        Login(app, std::move(character));
        TestPlayer                                  player(app, kSessionId);
        bahamut::db::testing::KeyedFakeDatabase     database;
        bahamut::db::testing::ScopedDatabaseInstall install(&database);
        const auto                                  started = StartTalk(player, publisher.actorId);
        INFO(started.errorName);
        REQUIRE(started.succeeded);
        const auto welcome = Call(started, "talkOfferWelcome");
        REQUIRE(welcome.size() == 2);
        CheckActor(welcome[0], kSessionId);
        CHECK(welcome[1].numberValue == 0);
        CHECK_FALSE(HasCall(started, "talkOfferMaxOver"));
        CHECK_FALSE(HasCall(started, "finishTalkTurn"));
        REQUIRE(Session(app).eventCoroutineWait);
        const auto refused = Reply(player);
        REQUIRE(HasCall(refused, "talkOfferMaxOver"));
        CHECK_FALSE(HasCall(refused, "talkOfferWelcome"));
        CHECK_FALSE(HasCall(refused, "finishTalkTurn"));
        REQUIRE(Session(app).eventCoroutineWait);
        const auto finished = Reply(player);
        REQUIRE(HasCall(finished, "finishTalkTurn"));
        CHECK_FALSE(HasCall(finished, "talkOfferWelcome"));
        CHECK_FALSE(HasCall(finished, "talkOfferMaxOver"));
        REQUIRE(Session(app).eventCoroutineWait);
        for (const auto* turn : { &started, &refused, &finished })
        {
            CHECK_FALSE(HasCall(*turn, "askOfferPack"));
            CHECK_FALSE(HasCall(*turn, "eventTalkCard"));
            CHECK_FALSE(HasCall(*turn, "eventTalkDetail"));
        }
        CHECK(database.calls.empty());
        REQUIRE(Session(app).character->localGuildleves.size() == 1);
        CHECK(Session(app).character->localGuildleves.front().questId == 120005);
        CHECK_FALSE(Session(app).character->localGuildleves.front().abandoned);
        CHECK_FALSE(Session(app).character->localGuildleves.front().completed);
        CheckClosed(app, Reply(player));
        CHECK(database.calls.empty());
    }
}

namespace
{

constexpr const char* kLocalAllowanceRead = "SELECT allowance, last_boundary_utc FROM chara_guildleve_allowance WHERE character_id = ? FOR UPDATE";

// The last value a packet list writes to one named property, little-endian.
template <typename Packets>
std::optional<std::uint32_t> LastPropertyValue(const Packets& packets, std::string_view name)
{
    std::optional<std::uint32_t> last;
    for (const auto& packet : packets)
    {
        bahamut::protocol::SubPacket view;
        view.payload        = packet.payload;
        const auto property = FindProperty(view, name);
        if (!property)
        {
            continue;
        }
        std::uint32_t value = 0;
        for (std::size_t byte = 0; byte < property->size; ++byte)
        {
            value |= static_cast<std::uint32_t>(view.payload[property->valueOffset + byte]) << (8U * byte);
        }
        last = value;
    }
    return last;
}

constexpr const char*          kLocalAllowanceDebit = "UPDATE chara_guildleve_allowance SET allowance = ? WHERE character_id = ?";
const std::vector<std::string> kLocalAttemptColumns = { "slot", "quest_id", "abandoned", "completed", "variant", "attempt_generation", "attempt_state", "attempts_remaining" };
const std::vector<std::string> kLocalOfferColumns   = { "pack_id", "slot", "guildleve_id", "generation" };

void LoginLocalPublisherCharacter(TestApplication& app, bahamut::map::CharacterCore character)
{
    const auto expected = character.localGuildleves;
    Login(app, std::move(character));
    auto& journal = Session(app).character->localGuildleves;
    REQUIRE(journal.size() == expected.size());
    for (auto& row : journal)
    {
        const auto source = std::find_if(expected.begin(), expected.end(), [&](const auto& entry)
                                         {
                                             return entry.slot == row.slot && entry.questId == row.questId;
                                         });
        REQUIRE(source != expected.end());
        CHECK(row.abandoned == source->abandoned);
        CHECK(row.completed == source->completed);
        // TestChar persists legacy local fields only; install typed attempts at the publisher interface.
        row.attempt = source->attempt;
    }
}

std::int64_t ConfigureLocalPublisherDatabase(bahamut::db::testing::KeyedFakeDatabase& database, std::uint32_t characterId, std::uint16_t allowance = 8)
{
    using namespace bahamut::map;
    using bahamut::db::testing::Row;
    const auto boundary = AdvanceGuildleveBoundary(static_cast<std::int64_t>(std::time(nullptr)), 0, ActiveMapSettings().guildleveResetUtcOffsetSeconds);
    REQUIRE(boundary);
    database.onSelect("SELECT id FROM chara WHERE id = ? FOR UPDATE", { "id" }, { Row{ static_cast<std::int64_t>(characterId) } });
    database.onSelect(kLocalAllowanceRead, { "allowance", "last_boundary_utc" }, { Row{ static_cast<std::int64_t>(allowance), boundary->lastBoundaryUtc } });
    database.onUpdate("UPDATE chara_guildleve_allowance SET allowance = ?, last_boundary_utc = ? WHERE character_id = ?", 1);
    database.onSelect(std::string(kReadLocalPublisherOffersSql), kLocalOfferColumns);
    database.onSelect(std::string(kReadLocalPublisherJournalSql), { "slot", "quest_id", "abandoned", "completed" });
    database.onSelect(std::string(kReadLocalPublisherCycleSql), { "last_boundary_utc", "last_generation" }, { Row{ boundary->lastBoundaryUtc, 9007199254740992LL } });
    database.onUpdate(std::string(kSaveLocalPublisherOfferSql), 1);
    database.onUpdate("UPDATE chara_guildleve_offer_cycle SET last_boundary_utc = ?, last_generation = ? WHERE character_id = ? AND publisher_id = ? AND category = 2", 1);
    database.onSelect(std::string(kReadLocalGuildleveAttemptsSql), kLocalAttemptColumns);
    database.onSelect(std::string(kReadLocalGuildleveTerminalsSql), { "commission_id", "slot", "quest_id", "abandoned", "completed", "variant", "first_attempt_generation", "attempt_generation", "attempt_state", "attempts_remaining", "terminal_outcome", "reward_item_id", "reward_quantity" });
    database.onSelect(std::string(kReadLocalGuildleveCraftGenerationsSql), { "attempt_generation" });
    database.onUpdate(std::string(kInsertLocalGuildleveAttemptSql), 1);
    database.onUpdate(std::string(kRetryLocalGuildleveAttemptSql), 1);
    database.onUpdate(std::string(kCloseOldLocalGuildleveCraftsSql), 1);
    database.onUpdate(kLocalAllowanceDebit, 1);
    return boundary->lastBoundaryUtc;
}

std::size_t LocalAcceptanceWrites(const bahamut::db::testing::KeyedFakeDatabase& database)
{
    return static_cast<std::size_t>(std::count_if(database.calls.begin(), database.calls.end(), [](const auto& call)
                                                  {
                                                      return call.query == bahamut::map::kInsertLocalGuildleveAttemptSql || call.query == bahamut::map::kRetryLocalGuildleveAttemptSql || call.query == kLocalAllowanceDebit;
                                                  }));
}

constexpr const char*          kLocalFailedClose      = "UPDATE chara_quest_guildleve_local SET attempt_state=3 WHERE character_id=? AND quest_id=? AND variant=? AND attempt_generation=? AND attempt_state=1 AND attempts_remaining=0";
constexpr const char*          kLocalHistoryInsert    = "INSERT INTO chara_quest_guildleve_history (character_id,guildleve_id,time_completed) SELECT ?,?,CURRENT_TIMESTAMP WHERE NOT EXISTS (SELECT 1 FROM chara_quest_guildleve_history WHERE character_id=? AND guildleve_id=?)";
const std::vector<std::string> kLocalReceiptColumns   = { "guildleve_id", "variant", "attempt_generation", "craft_sequence", "recipe_id", "token", "outcome", "output_quantity", "final_quality" };
const std::vector<std::string> kLocalAppraisalColumns = { "guildleve_id", "variant", "attempt_generation", "craft_sequence", "appraisal_increment", "reward_item_id", "reward_quantity", "extra_reward_selected" };
const std::vector<std::string> kLocalTerminalColumns  = { "commission_id", "slot", "quest_id", "abandoned", "completed", "variant", "first_attempt_generation", "attempt_generation", "attempt_state", "attempts_remaining", "terminal_outcome", "reward_item_id", "reward_quantity" };

void ConfigureLocalCraftDatabase(bahamut::db::testing::KeyedFakeDatabase& database)
{
    using namespace bahamut::map;
    using bahamut::db::testing::Row;
    database.onSelect(std::string(kReadLocalGuildleveCraftsSql), kLocalReceiptColumns);
    database.onSelect(std::string(kReadLocalGuildleveAppraisalsSql), kLocalAppraisalColumns);
    database.onSelect(std::string(kReadLocalGuildleveCommissionSql), { "id" }, { Row{ 500 } });
    database.onUpdate(std::string(kSpendLocalGuildleveCraftSql), 1);
    database.onUpdate(std::string(kInsertLocalGuildleveCraftSql), 1);
    database.onUpdate(std::string(kFinishLocalGuildleveCraftSql), 1);
    database.onUpdate(std::string(kCloseLocalGuildleveCraftSql), 1);
    database.onUpdate(std::string(kSetLocalGuildleveCraftStateSql), 1);
    database.onUpdate(std::string(kInsertLocalGuildleveAppraisalSql), 1);
    database.onUpdate(kLocalFailedClose, 1);
    database.onUpdate(std::string(kArchiveLocalGuildleveTerminalSql), 1);
    database.onUpdate(std::string(kDeleteLocalGuildleveTerminalSql), 1);
    database.onUpdate(kLocalHistoryInsert, 1);
}

std::size_t LocalQueryCount(const bahamut::db::testing::KeyedFakeDatabase& database, std::string_view query)
{
    return static_cast<std::size_t>(std::count_if(database.calls.begin(), database.calls.end(), [&](const auto& call)
                                                  {
                                                      return call.query == query;
                                                  }));
}

bahamut::db::testing::Row LocalAttemptRow(std::uint16_t slot, std::uint32_t questId, std::uint8_t variant, std::uint64_t generation, std::uint8_t state, std::uint32_t remaining, bool abandoned = false)
{
    return bahamut::db::testing::Row{ static_cast<std::int64_t>(slot), static_cast<std::int64_t>(questId), static_cast<std::int64_t>(abandoned ? 1 : 0), 0, static_cast<std::int64_t>(variant), generation, static_cast<std::int64_t>(state), static_cast<std::int64_t>(remaining) };
}

// Reserved (0) and Closed (2) receipts carry no output.
bahamut::db::testing::Row LocalOpenReceiptRow(std::uint32_t questId, std::uint8_t variant, std::uint64_t generation, std::uint32_t sequence, std::uint32_t recipeId, const std::string& token, std::uint8_t outcome)
{
    return bahamut::db::testing::Row{ static_cast<std::int64_t>(questId), static_cast<std::int64_t>(variant), generation, static_cast<std::int64_t>(sequence), static_cast<std::int64_t>(recipeId), token, static_cast<std::int64_t>(outcome), {}, {} };
}

bahamut::db::testing::Row LocalSucceededReceiptRow(std::uint32_t questId, std::uint8_t variant, std::uint64_t generation, std::uint32_t sequence, std::uint32_t recipeId, const std::string& token, std::uint32_t output, double quality)
{
    return bahamut::db::testing::Row{ static_cast<std::int64_t>(questId), static_cast<std::int64_t>(variant), generation, static_cast<std::int64_t>(sequence), static_cast<std::int64_t>(recipeId), token, 1, static_cast<std::int64_t>(output), quality };
}

struct LocalPublishedCommission
{
    const bahamut::map::MapLuaLocalGuildleveEntry* definition = nullptr;
    std::uint8_t                                   variant    = 0;
};

// Drives the passive publisher menu to the first non-empty card of the class and accepts it.
LocalPublishedCommission AcceptFirstPublishedLocalCommission(TestApplication&                                            app,
                                                             TestPlayer&                                                 player,
                                                             bahamut::db::testing::KeyedFakeDatabase&                    database,
                                                             const std::vector<bahamut::map::MapLuaLocalGuildleveEntry>& definitions,
                                                             std::uint32_t                                               classId,
                                                             const ScriptActorSpawnDefinition&                           publisher)
{
    using namespace bahamut::map;
    using bahamut::db::testing::ParamAs;
    using bahamut::db::testing::Row;
    REQUIRE(HasCall(StartTalk(player, publisher.actorId), "talkOfferWelcome"));
    REQUIRE(HasCall(Reply(player), "askOfferPack"));
    REQUIRE(HasCall(Reply(player, { static_cast<std::int32_t>(classId) - 28 }), "askOfferRank"));
    std::int32_t band     = 1;
    auto         cards    = Call(Reply(player, { band }), "askOfferQuest");
    std::size_t  selected = 0;
    for (;;)
    {
        for (std::size_t slot = 1; slot <= 8 && selected == 0; ++slot)
        {
            if (cards[slot + 1].numberValue != 0)
            {
                selected = slot;
            }
        }
        if (selected != 0 || band == 3)
        {
            break;
        }
        REQUIRE(HasCall(Reply(player), "askOfferRank"));
        cards = Call(Reply(player, { ++band }), "askOfferQuest");
    }
    REQUIRE(selected != 0);
    const auto id         = static_cast<std::uint32_t>(cards[selected + 1].numberValue);
    const auto variant    = static_cast<std::uint8_t>((selected - 1) % 4 + 1);
    const auto definition = std::find_if(definitions.begin(), definitions.end(), [&](const auto& row)
                                         {
                                             return row.guildleveId == id;
                                         });
    REQUIRE(definition != definitions.end());
    CHECK(definition->recommendedClass == classId);
    const auto packId = (classId << 8U) | definition->variants[variant - 1].recommendedLevel;
    const auto saved  = std::find_if(database.calls.rbegin(), database.calls.rend(), [&](const auto& call)
                                     {
                                        return call.query == kSaveLocalPublisherOfferSql && ParamAs<std::uint16_t>(call.params[2]) == packId &&
                                               ParamAs<std::uint8_t>(call.params[3]) == variant - 1 && ParamAs<std::uint32_t>(call.params[4]) == id;
                                     });
    REQUIRE(saved != database.calls.rend());
    const auto generation = ParamAs<std::uint64_t>(saved->params[5]);
    database.onSelect(std::string(kReadLocalPublisherOffersSql), kLocalOfferColumns, { Row{ static_cast<std::int64_t>(packId), static_cast<std::int64_t>(variant - 1), static_cast<std::int64_t>(id), generation } });
    REQUIRE(HasCall(Reply(player, { static_cast<std::int32_t>(selected) }), "talkOfferDecide"));
    CHECK(LocalAcceptanceWrites(database) == 2);
    REQUIRE(Session(app).character->localGuildleves.size() == 1);
    return { &*definition, variant };
}

// A public delivery NPC whose display name matches the commission contact, across production zones.
const ScriptActorSpawnDefinition* FindLocalDeliveryContact(std::uint32_t displayNameId)
{
    static const std::vector<ScriptActorSpawnDefinition> contacts = []()
    {
        std::vector<ScriptActorSpawnDefinition> found;
        for (const auto& zone : bahamut::test::ProductionZoneRegistry().Zones())
        {
            std::vector<ScriptActorSpawnDefinition> actors;
            try
            {
                actors = bahamut::test::ProductionActorSpawnDefinitions(zone.id);
            }
            catch (const std::exception&)
            {
                continue;
            }
            for (auto& actor : actors)
            {
                const std::string_view path = actor.classPath;
                if (actor.privateAreaName.empty() && !actor.isPrivateArea && !actor.customDisplayName && actor.requiredQuestIds.empty() &&
                    actor.displayNameId != 0 && actor.displayNameId != 0xFFFFFFFFU &&
                    (path.ends_with("/PopulaceStandard") || path.ends_with("/PopulaceCampMaster") || path.ends_with("/PopulaceCampSubMaster")))
                {
                    found.push_back(std::move(actor));
                }
            }
        }
        return found;
    }();
    const auto contact = std::find_if(contacts.begin(), contacts.end(), [&](const auto& actor)
                                      {
                                          return actor.displayNameId == displayNameId;
                                      });
    return contact == contacts.end() ? nullptr : &*contact;
}

bool HasInventoryItem(const bahamut::map::CharacterCore& character, std::uint32_t itemId)
{
    return std::any_of(character.itemPackages.begin(), character.itemPackages.end(), [&](const auto& package)
                       {
                           return std::any_of(package.items.begin(), package.items.end(), [&](const auto& item)
                                              {
                                                  return item.itemId == itemId;
                                              });
                       });
}

constexpr std::uint32_t kCraftCommandOwner = bahamut::map::kStaticActorIdBase | 22001U;
constexpr std::uint32_t kHastyHandCommand  = 29502U;
// Main-hand tools of classes 29-36; each is a Normal/ToolItem whose main_skill is its class.
constexpr std::array<std::uint32_t, 8> kLocalClassTools = { 6010001U, 6020001U, 6030001U, 6040001U, 6050001U, 6060001U, 6070001U, 6080001U };

// Registered statements are answered by `overrides`; every other statement, including transaction
// control, inventory persistence and zone changes, reaches the connector the character was seeded in.
class LocalFlowDatabase final : public bahamut::db::Database
{
public:
    explicit LocalFlowDatabase(bahamut::db::Database& production)
    : production_(production)
    {
    }

    bahamut::db::testing::KeyedFakeDatabase overrides;
    // Runs once after the next real COMMIT, so saved reads see a result only after it is committed.
    std::function<void()> afterCommit;

    std::unique_ptr<bahamut::db::ResultSet> Execute(const std::string&                          sql,
                                                    const std::vector<bahamut::db::BoundValue>& params) override
    {
        if (overrides.HasRegisteredResponse(sql))
        {
            return overrides.Execute(sql, params);
        }
        auto result = production_.Execute(sql, params);
        if (sql == "COMMIT" && result && afterCommit)
        {
            auto callback = std::exchange(afterCommit, {});
            callback();
        }
        return result;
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
};

// Saved rows of one commission; every craft and result keeps them in step with what the native owners wrote.
struct LocalLedger
{
    std::uint16_t                            slot        = 0;
    std::uint32_t                            guildleveId = 0;
    std::uint8_t                             variant     = 0;
    std::uint64_t                            generation  = 1;
    std::uint8_t                             state       = 0;
    std::uint32_t                            remaining   = 0;
    std::vector<bahamut::db::testing::Row>   receipts;
    std::vector<bahamut::db::testing::Row>   appraisals;
    std::optional<bahamut::db::testing::Row> reserved;
    std::uint32_t                            rating = 0;
};

void PublishLocalLedger(bahamut::db::testing::KeyedFakeDatabase& database, const LocalLedger& ledger)
{
    auto receipts = ledger.receipts;
    if (ledger.reserved)
    {
        receipts.push_back(*ledger.reserved);
    }
    const std::vector<bahamut::db::testing::Row> attempt = { LocalAttemptRow(ledger.slot, ledger.guildleveId, ledger.variant, ledger.generation, ledger.state, ledger.remaining) };
    database.onSelect(std::string(bahamut::map::kReadLocalGuildleveAttemptsSql), kLocalAttemptColumns, attempt);
    database.onSelect(std::string(bahamut::map::kGetCharacterLocalGuildlevesSql), kLocalAttemptColumns, attempt);
    database.onSelect(std::string(bahamut::map::kReadLocalGuildleveCraftsSql), kLocalReceiptColumns, std::move(receipts));
    database.onSelect(std::string(bahamut::map::kReadLocalGuildleveAppraisalsSql), kLocalAppraisalColumns, ledger.appraisals);
}

// The recipes CraftCommand lists for a class and leve variant, derived from the production catalog.
std::vector<const bahamut::map::MapLuaRecipeEntry*> LocalListedRecipes(const bahamut::map::MapStaticData& data, std::uint32_t classId, const auto& variant)
{
    std::vector<const bahamut::map::MapLuaRecipeEntry*> listed;
    for (const auto& recipe : data.recipes)
    {
        const auto crafters = bahamut::map::crafting::RecipeCraftersForJob(recipe.job);
        if (recipe.resultItemId == variant.objectiveItemId &&
            (crafters.empty() || std::find(crafters.begin(), crafters.end(), static_cast<std::uint8_t>(classId)) != crafters.end()))
        {
            listed.push_back(&recipe);
        }
    }
    // The catalog query stops at eight recipes.
    if (listed.size() > 8U)
    {
        listed.resize(8U);
    }
    // Recipes that leave two spare attempts stand alone when any does.
    auto fitting = listed;
    std::erase_if(fitting, [&](const auto* recipe)
                  {
                      return (variant.objectiveQuantity + recipe->resultQuantity - 1U) / recipe->resultQuantity + 2U != variant.numberOfAttempts;
                  });
    return fitting.empty() ? listed : fitting;
}

// One retained application: a crafter with a class tool and the Hasty Hand ability, the publisher
// database interface installed, and the commission ledger that the craft driver keeps current.
struct LocalClassFlow
{
    std::shared_ptr<const bahamut::map::MapStaticData>         data;
    std::uint32_t                                              classId;
    TestApplication                                            app;
    LocalFlowDatabase                                          backend;
    std::optional<bahamut::db::testing::ScopedDatabaseInstall> install;
    TestPlayer                                                 player;
    ScriptActorSpawnDefinition                                 publisher;
    LocalLedger                                                ledger;

    LocalClassFlow(std::shared_ptr<const bahamut::map::MapStaticData> source, std::uint32_t crafterClass, std::optional<bahamut::map::CharacterLocalGuildleve> held = std::nullopt)
    : data(std::move(source))
    , classId(crafterClass)
    , app(data)
    , backend(bahamut::db::GetDatabase())
    , player(app, kSessionId)
    , publisher(PublicNpc(133U, "Tmokkri"))
    {
        using namespace bahamut::map;
        REQUIRE(classId >= 29U);
        REQUIRE(classId <= 36U);
        const auto toolItemId             = kLocalClassTools[classId - 29U];
        auto       character              = MatureCharacter(publisher.zoneId, publisher.position, static_cast<std::uint8_t>(classId));
        character.activeEquipment.classId = bahamut::ClassIdFromValue(static_cast<std::uint16_t>(classId));
        const auto normal                 = std::find_if(character.itemPackages.begin(), character.itemPackages.end(), [](const auto& package)
                                                         {
                                             return package.packageId == kCharacterItemPackageNormal;
                                                         });
        REQUIRE(normal != character.itemPackages.end());
        // The fixture assigns the server item id and resolves the equipment row through the package index.
        CharacterEquipmentEntry equipped;
        equipped.equipSlot       = 0;
        equipped.itemId          = toolItemId;
        equipped.normalItemIndex = normal->items.size();
        auto tool                = fixtures::MakeInventoryItem(0U, toolItemId, 1, 1);
        tool.modifiers           = CharacterItemModifiers{ .durability = 97600 };
        normal->items.push_back(tool);
        character.activeEquipment.entries = { equipped };
        if (held)
        {
            character.localGuildleves.push_back(*held);
        }
        LoginLocalPublisherCharacter(app, std::move(character));
        auto&                core = *Session(app).character;
        CharacterHotbarEntry hastyHand;
        hastyHand.hotbarSlot       = 0;
        hastyHand.commandId        = kHastyHandCommand;
        hastyHand.maxRecastSeconds = 1;
        core.hotbar.classId        = static_cast<decltype(core.hotbar.classId)>(classId);
        core.hotbar.entries        = { hastyHand };

        install.emplace(&backend);
        ConfigureLocalPublisherDatabase(backend.overrides, core.id);
        ConfigureLocalCraftDatabase(backend.overrides);
    }

    LocalClassFlow(const LocalClassFlow&)            = delete;
    LocalClassFlow& operator=(const LocalClassFlow&) = delete;

    ~LocalClassFlow()
    {
        app.TrackRuntimeItemIdsForCleanup(kSessionId);
    }

    // The first published commission of the class, accepted through the passive publisher menu.
    LocalPublishedCommission Accept()
    {
        using namespace bahamut::map;
        const auto published = AcceptFirstPublishedLocalCommission(app, player, backend.overrides, data->localGuildleves, classId, publisher);
        CHECK(published.definition->issuingLocation == 1051);
        const auto& variant = published.definition->variants[published.variant - 1];
        const auto& held    = Session(app).character->localGuildleves;
        REQUIRE(held[0].attempt);
        CHECK(held[0].attempt->variant == published.variant);
        CHECK(held[0].attempt->generation == 1);
        CHECK(held[0].attempt->state == CharacterLocalGuildleveAttempt::State::Accepted);
        CHECK(held[0].attempt->attemptsRemaining == variant.numberOfAttempts);
        CHECK(LocalQueryCount(backend.overrides, kLocalAllowanceDebit) == 1);
        ledger             = {};
        ledger.slot        = held[0].slot;
        ledger.guildleveId = published.definition->guildleveId;
        ledger.variant     = published.variant;
        ledger.generation  = held[0].attempt->generation;
        ledger.state       = static_cast<std::uint8_t>(held[0].attempt->state);
        ledger.remaining   = held[0].attempt->attemptsRemaining;
        PublishLocalLedger(backend.overrides, ledger);
        REQUIRE(HasCall(Reply(player), "askOfferQuest"));
        REQUIRE(HasCall(Reply(player), "askOfferRank"));
        REQUIRE(HasCall(Reply(player), "askOfferPack"));
        REQUIRE(HasCall(Reply(player), "finishTalkTurn"));
        CheckClosed(app, Reply(player));
        return published;
    }
};

// The client side of CraftCommand's Requested Items entry and synthesis, one reply per server request.
class LocalCraftClient
{
public:
    explicit LocalCraftClient(LocalClassFlow& flow)
    : app_(flow.app)
    , player_(flow.player)
    , backend_(flow.backend)
    , ledger_(flow.ledger)
    , data_(*flow.data)
    {
    }

    // Every send the replies returned, followed by what is still queued.
    std::vector<bahamut::protocol::SubPacket> Sent()
    {
        for (auto& packet : app_.Runtime().DrainPendingSessionSends(kSessionId))
        {
            answered_.push_back(std::move(packet));
        }
        return answered_;
    }

    // Leaves the continue prompt unanswered after a credited craft so a test can reply itself.
    void KeepAsk()
    {
        keepAsk_ = true;
    }

    // Answers the pending continue prompt and reports whether a named call came back.
    bool AnswerAsk(std::int32_t reply, std::string_view call)
    {
        REQUIRE(pendingAsk_);
        pendingAsk_      = false;
        const auto reset = Answer(fixtures::LuaNumberTail({ reply }));
        REQUIRE(reset.Succeeded());
        return FindDelegate(reset, call).has_value();
    }

    void Open()
    {
        replies_         = 0;
        done_            = 0;
        pendingAsk_      = false;
        const auto start = fixtures::BuildEventStartPacket(kSessionId, kSessionId, kCraftCommandOwner, 0x410, 0x510, 2, "commandForced", { 0x0F });
        REQUIRE(start.has_value());
        REQUIRE(fixtures::ProcessClientSubPacket(app_.Runtime(), *start).Succeeded());
        REQUIRE(Answer({ 0x0F }).Succeeded());
    }

    // Requested Items, the held commission, an empty material selection, then the chosen listed recipe.
    // Returns the receipt the native owner reserved for the confirmed recipe.
    bahamut::map::LocalGuildleveCraftReceipt Reserve(const std::vector<const bahamut::map::MapLuaRecipeEntry*>& listed, std::size_t chosen)
    {
        using namespace bahamut::map;
        REQUIRE(chosen < listed.size());
        PublishLocalLedger(backend_.overrides, ledger_);
        REQUIRE(Answer(fixtures::LuaNumberTail({ 3 })).Succeeded());
        // Closing the start widget waits for its own acknowledgement.
        REQUIRE(Answer({ 0x0F }).Succeeded());
        std::vector<std::uint8_t> selection;
        bahamut::protocol::game::support::AppendLuaActor(selection, 0xA0F00000U + ledger_.guildleveId);
        fixtures::AppendLuaEnd(selection);
        const auto confirmLeve = FindDelegate(Answer(selection), "confirmLeve");
        REQUIRE(confirmLeve.has_value());
        REQUIRE(confirmLeve->size() == 10U);
        // xivl-captures:studies/local-guildleve-dialogue/README.md, confirmLeve row (tuple shape). Argument 4 is the produced count.
        CHECK((*confirmLeve)[3].numberValue == static_cast<double>(ledger_.guildleveId));
        CHECK((*confirmLeve)[4].numberValue == static_cast<double>(ledger_.variant));
        CHECK((*confirmLeve)[5].numberValue == static_cast<double>(listed[chosen]->resultItemId));
        CHECK((*confirmLeve)[6].numberValue == static_cast<double>(done_));
        CHECK((*confirmLeve)[7].numberValue == static_cast<double>(ledger_.remaining));
        CHECK((*confirmLeve)[8].numberValue == 1.0);
        CHECK((*confirmLeve)[9].numberValue == 0.0);
        std::vector<std::uint8_t> accepted;
        fixtures::AppendLuaBoolean(accepted, true);
        fixtures::AppendLuaEnd(accepted);
        // The start widget follows the confirmation reply and nothing else comes between.
        const auto startAfterConfirm = FindDelegate(Answer(accepted), "start");
        REQUIRE(startAfterConfirm.has_value());
        CHECK((*startAfterConfirm)[4].boolValue);
        // Only a unique eligible recipe names the supplied materials.
        REQUIRE(startAfterConfirm->size() == 13U);
        for (std::size_t slot = 0; slot < 8U; ++slot)
        {
            INFO("supply slot " << slot);
            CHECK((*startAfterConfirm)[5U + slot].numberValue == (listed.size() == 1U ? static_cast<double>(listed.front()->materials[slot]) : 0.0));
        }
        // Supplied local recipes take no inventory materials, so every slot stays empty.
        std::vector<std::uint8_t> materials;
        fixtures::AppendLuaNumber(materials, 1);
        fixtures::AppendLuaNumber(materials, 0);
        for (int slot = 0; slot < 8; ++slot)
        {
            fixtures::AppendLuaNumber(materials, 0);
        }
        fixtures::AppendLuaEnd(materials);
        const auto menu = Answer(materials);
        REQUIRE(menu.Succeeded());
        const auto offered = FindDelegate(menu, "selectRcp");
        REQUIRE(offered.has_value());
        REQUIRE(offered->size() == 3U + listed.size());
        for (std::size_t slot = 0; slot < listed.size(); ++slot)
        {
            INFO("listed slot " << slot);
            CHECK((*offered)[3U + slot].numberValue == static_cast<double>(listed[slot]->resultItemId));
        }
        const auto confirmation = FindDelegate(Answer(fixtures::LuaNumberTail({ static_cast<std::int32_t>(chosen + 1U) })), "confirmRcp");
        REQUIRE(confirmation.has_value());
        CHECK((*confirmation)[3].numberValue == static_cast<double>(listed[chosen]->resultItemId));
        CHECK((*confirmation)[4].numberValue == static_cast<double>(listed[chosen]->resultQuantity));

        spends_  = LocalQueryCount(backend_.overrides, kSpendLocalGuildleveCraftSql);
        inserts_ = LocalQueryCount(backend_.overrides, kInsertLocalGuildleveCraftSql);
        std::vector<std::uint8_t> confirmed;
        fixtures::AppendLuaBoolean(confirmed, true);
        fixtures::AppendLuaEnd(confirmed);
        REQUIRE(Answer(confirmed).Succeeded());
        REQUIRE(Answer({ 0x0F }).Succeeded());
        return Reserved(listed, chosen);
    }

    // The player answers the continue prompt with 1: the next attempt reserves with no new pick or confirm.
    bahamut::map::LocalGuildleveCraftReceipt ContinueReserve(const std::vector<const bahamut::map::MapLuaRecipeEntry*>& listed, std::size_t chosen)
    {
        spends_  = LocalQueryCount(backend_.overrides, bahamut::map::kSpendLocalGuildleveCraftSql);
        inserts_ = LocalQueryCount(backend_.overrides, bahamut::map::kInsertLocalGuildleveCraftSql);
        REQUIRE(pendingAsk_);
        pendingAsk_      = false;
        const auto reply = Answer(fixtures::LuaNumberTail({ 1 }));
        REQUIRE(reply.Succeeded());
        CHECK(FindDelegate(reply, "closeCraftStartWidget").has_value());
        for (const auto* unwanted : { "start", "selectCraftQuest", "confirmLeve", "selectRcp", "confirmRcp" })
        {
            INFO(unwanted);
            CHECK_FALSE(FindDelegate(reply, unwanted).has_value());
        }
        REQUIRE(Answer({ 0x0F }).Succeeded());
        return Reserved(listed, chosen);
    }

    bahamut::map::LocalGuildleveCraftReceipt Reserved(const std::vector<const bahamut::map::MapLuaRecipeEntry*>& listed, std::size_t chosen)
    {
        using namespace bahamut::map;
        const auto spends  = spends_;
        const auto inserts = inserts_;
        yield_             = listed[chosen]->resultQuantity;
        CHECK(LocalQueryCount(backend_.overrides, kSpendLocalGuildleveCraftSql) == spends + 1U);
        CHECK(LocalQueryCount(backend_.overrides, kInsertLocalGuildleveCraftSql) == inserts + 1U);

        auto& session = Session(app_);
        REQUIRE(session.synthesisTransaction.has_value());
        REQUIRE(session.synthesisTransaction->localCraft.has_value());
        const auto receipt = session.synthesisTransaction->localCraft->receipt;
        CHECK(receipt.guildleveId == ledger_.guildleveId);
        CHECK(receipt.variant == ledger_.variant);
        CHECK(receipt.generation == ledger_.generation);
        CHECK(receipt.sequence == ledger_.receipts.size() + 1U);
        CHECK(receipt.recipeId == listed[chosen]->id);
        REQUIRE(session.character->localGuildleves.size() == 1);
        REQUIRE(session.character->localGuildleves.front().attempt.has_value());
        CHECK(session.character->localGuildleves.front().attempt->state == CharacterLocalGuildleveAttempt::State::Active);
        CHECK(session.character->localGuildleves.front().attempt->attemptsRemaining == ledger_.remaining - 1U);
        ledger_.state     = 1;
        ledger_.remaining = ledger_.remaining - 1U;
        ledger_.reserved  = LocalOpenReceiptRow(receipt.guildleveId, receipt.variant, receipt.generation, receipt.sequence, receipt.recipeId, receipt.token, 0);
        PublishLocalLedger(backend_.overrides, ledger_);
        return receipt;
    }

    // Hasty Hand finishes a recipe at or below the class level, so the result carries no quality and no
    // appraisal increment; the saved rows come from what the result owner wrote.
    std::vector<bahamut::protocol::SubPacket> Succeed(const bahamut::map::LocalGuildleveCraftReceipt& receipt)
    {
        using namespace bahamut::map;
        const auto menu = Answer({ 0x0F });
        REQUIRE(menu.Succeeded());
        REQUIRE(FindDelegate(menu, "craftCommandUI").has_value());
        REQUIRE(Answer(fixtures::LuaNumberTail({ static_cast<std::int32_t>(kHastyHandCommand) })).Succeeded());
        // The animation waits 80/30 seconds; the first tick only stamps the park time.
        player_.TickEventCoroutines(1000U);
        player_.TickEventCoroutines(2666U);
        CHECK(Session(app_).backgroundCoroutineWait.has_value());
        player_.TickEventCoroutines(1U);

        ArmCommit(receipt, LocalQueryCount(backend_.overrides, kFinishLocalGuildleveCraftSql), LocalQueryCount(backend_.overrides, kSetLocalGuildleveCraftStateSql));
        const auto refreshed = Answer({ 0x0F });
        const auto closed    = Answer({ 0x0F });
        REQUIRE(refreshed.Succeeded());
        REQUIRE(closed.Succeeded());
        CHECK_FALSE(static_cast<bool>(backend_.afterCommit));
        auto sends = refreshed.clientSends;
        sends.insert(sends.end(), closed.clientSends.begin(), closed.clientSends.end());
        for (auto& packet : app_.Runtime().DrainPendingSessionSends(kSessionId))
        {
            sends.push_back(std::move(packet));
        }

        // Toast 40132 carries the increment and the running total as tagged big-endian integers.
        CHECK(std::count_if(sends.begin(), sends.end(), [&](const auto& packet)
                            {
                                return fixtures::HasOpcode(packet, bahamut::protocol::MapServerOpcode::UserData) && fixtures::PayloadContainsString(packet, "attention") &&
                                       ::ReadBigEndianUInt32At(packet.payload, 19) == 40132U &&
                                       ::ReadBigEndianUInt32At(packet.payload, 29) == ledger_.rating;
                            }) == 1);
        auto& session = Session(app_);
        REQUIRE(session.character->localGuildleves.size() == 1);
        REQUIRE(session.character->localGuildleves.front().attempt.has_value());
        CHECK(session.character->localGuildleves.front().attempt->state == (ledger_.state == 2 ? CharacterLocalGuildleveAttempt::State::Completed : CharacterLocalGuildleveAttempt::State::Active));
        CHECK(session.character->localGuildleves.front().attempt->attemptsRemaining == ledger_.remaining);

        // The success presentation holds the start menu until its 4.5 second wait expires.
        player_.TickEventCoroutines(6333U);
        player_.TickEventCoroutines(4499U);
        CHECK(Session(app_).backgroundCoroutineWait.has_value());
        player_.TickEventCoroutines(1U);
        CHECK(Session(app_).eventCoroutineWait.has_value());
        CHECK_FALSE(Session(app_).synthesisTransaction.has_value());
        done_ += yield_;
        // The prompt follows the credited craft, also with no attempts left, and names the live counters.
        const auto tail = app_.Runtime().DrainPendingSessionSends(kSessionId);
        const auto ask  = FindDelegateIn(tail, "askContinueLocalleve");
        REQUIRE(ask.has_value());
        REQUIRE(ask->size() == 8U);
        const auto source = std::find_if(data_.localGuildleves.begin(), data_.localGuildleves.end(), [&](const auto& row)
                                         {
                                             return row.guildleveId == ledger_.guildleveId;
                                         });
        REQUIRE(source != data_.localGuildleves.end());
        const auto& variant = source->variants[ledger_.variant - 1U];
        CHECK((*ask)[3].numberValue == static_cast<double>(ledger_.guildleveId));
        CHECK((*ask)[4].numberValue == static_cast<double>(variant.objectiveItemId));
        CHECK((*ask)[5].numberValue == static_cast<double>(done_));
        CHECK((*ask)[6].numberValue == static_cast<double>(variant.objectiveQuantity));
        CHECK((*ask)[7].numberValue == static_cast<double>(ledger_.remaining));
        pendingAsk_ = true;
        if (!keepAsk_)
        {
            // Answer 2 falls back to the ordinary start widget.
            const auto stop = Answer(fixtures::LuaNumberTail({ 2 }));
            REQUIRE(stop.Succeeded());
            CHECK(FindDelegate(stop, "start").has_value());
            CHECK_FALSE(FindDelegate(stop, "openCraftProgressWidget").has_value());
            pendingAsk_ = false;
        }
        return sends;
    }

    // Waits until durability breaks, then lets the timed failure presentation close the issued receipt.
    // Returns the sends that followed the failure.
    std::vector<bahamut::protocol::SubPacket> Exhaust(const bahamut::map::LocalGuildleveCraftReceipt& receipt)
    {
        using namespace bahamut::map;
        const auto closesBefore    = LocalQueryCount(backend_.overrides, kCloseLocalGuildleveCraftSql);
        const auto timedWaitParked = [&]()
        {
            const auto* current = app_.Runtime().Sessions().GetSession(kSessionId);
            return current != nullptr && current->backgroundCoroutineWait.has_value() && current->backgroundCoroutineWait->waitKind == MapCoroutineWaitKind::Time;
        };
        auto last = Answer({ 0x0F });
        for (int index = 0; index < 400 && !timedWaitParked(); ++index)
        {
            REQUIRE(last.Succeeded());
            last = FindDelegate(last, "craftCommandUI").has_value() ? Answer(fixtures::LuaNumberTail({ 22506 })) : Answer({ 0x0F });
        }
        REQUIRE(timedWaitParked());
        CHECK(std::abs(Session(app_).backgroundCoroutineWait->waitSeconds - 8.0) < 1e-9);
        // The presentation wait is not a synthesis timeout: the issued craft stays open under it.
        CHECK(Session(app_).synthesisTransaction.has_value());
        CHECK(LocalQueryCount(backend_.overrides, kCloseLocalGuildleveCraftSql) == closesBefore);
        player_.TickEventCoroutines(1000U);
        player_.TickEventCoroutines(7999U);
        CHECK(Session(app_).synthesisTransaction.has_value());
        CHECK(LocalQueryCount(backend_.overrides, kCloseLocalGuildleveCraftSql) == closesBefore);
        player_.TickEventCoroutines(1U);

        CHECK_FALSE(Session(app_).synthesisTransaction.has_value());
        REQUIRE(LocalQueryCount(backend_.overrides, kCloseLocalGuildleveCraftSql) == closesBefore + 1U);
        CheckClose(receipt);
        CHECK(LocalQueryCount(backend_.overrides, kFinishLocalGuildleveCraftSql) == 0);
        const auto tail = app_.Runtime().DrainPendingSessionSends(kSessionId);
        FinishClosed(receipt);
        DeclineOrReturn(receipt, last.clientSends, tail);
        return tail;
    }

    // The player leaves the synthesis menu, which cancels the issued craft.
    void Abort(const bahamut::map::LocalGuildleveCraftReceipt& receipt)
    {
        const auto closesBefore = LocalQueryCount(backend_.overrides, bahamut::map::kCloseLocalGuildleveCraftSql);
        const auto menu         = Answer({ 0x0F });
        REQUIRE(menu.Succeeded());
        REQUIRE(FindDelegate(menu, "craftCommandUI").has_value());
        REQUIRE(Answer(fixtures::LuaNumberTail({ 22507 })).Succeeded());
        const auto closed = Answer({ 0x0F });
        REQUIRE(closed.Succeeded());
        CHECK_FALSE(Session(app_).synthesisTransaction.has_value());
        REQUIRE(LocalQueryCount(backend_.overrides, bahamut::map::kCloseLocalGuildleveCraftSql) == closesBefore + 1U);
        CheckClose(receipt);
        const auto tail = app_.Runtime().DrainPendingSessionSends(kSessionId);
        FinishClosed(receipt);
        DeclineOrReturn(receipt, closed.clientSends, tail);
    }

    // Leaves CraftCommand from its start menu.
    void Close()
    {
        REQUIRE(Answer(fixtures::LuaNumberTail({ 0 })).Succeeded());
        REQUIRE(Answer({ 0x0F }).Succeeded());
        CHECK(Session(app_).currentEventOwner == 0U);
        CHECK_FALSE(Session(app_).eventCoroutineWait.has_value());
    }

private:
    bahamut::map::MapRuntimeResult Answer(const std::vector<std::uint8_t>& tail)
    {
        const std::uint32_t code   = 0x411U + replies_++;
        const auto          packet = fixtures::BuildEventUpdatePacket(kSessionId, kCraftCommandOwner, code, code + 0x100U, code + 0x200U, 2, tail);
        REQUIRE(packet.has_value());
        auto result = fixtures::ProcessClientSubPacket(app_.Runtime(), *packet);
        answered_.insert(answered_.end(), result.clientSends.begin(), result.clientSends.end());
        return result;
    }

    // A failed synthesis still asks. With attempts left the player declines, else answers yes.
    void DeclineOrReturn(const bahamut::map::LocalGuildleveCraftReceipt& receipt, const std::vector<bahamut::protocol::SubPacket>& sends, const std::vector<bahamut::protocol::SubPacket>& tail)
    {
        auto ask = FindDelegateIn(sends, "askContinueLocalleve");
        if (!ask)
        {
            ask = FindDelegateIn(tail, "askContinueLocalleve");
        }
        INFO("closed receipt " << receipt.sequence);
        REQUIRE(ask.has_value());
        REQUIRE(ask->size() == 8U);
        CHECK((*ask)[5].numberValue == static_cast<double>(done_));
        CHECK((*ask)[7].numberValue == static_cast<double>(ledger_.remaining));
        const auto answer = Answer(fixtures::LuaNumberTail({ ledger_.remaining == 0U ? 1 : 2 }));
        REQUIRE(answer.Succeeded());
        CHECK(FindDelegate(answer, "start").has_value());
        CHECK_FALSE(FindDelegate(answer, "openCraftProgressWidget").has_value());
    }

    static std::optional<std::vector<MapLuaRuntimeActionArgument>> FindDelegate(const bahamut::map::MapRuntimeResult& result, std::string_view name)
    {
        return FindDelegateIn(result.clientSends, name);
    }

    static std::optional<std::vector<MapLuaRuntimeActionArgument>> FindDelegateIn(const std::vector<bahamut::protocol::SubPacket>& sends, std::string_view name)
    {
        constexpr std::size_t      kFunctionOffset = 0x29U;
        constexpr std::size_t      kParamsOffset   = 0x49U;
        constexpr std::string_view kFunctionName   = "delegateCommand";
        for (const auto& packet : sends)
        {
            if (!fixtures::HasOpcode(packet, bahamut::protocol::MapServerOpcode::RunEventFunction) || packet.payload.size() <= kParamsOffset ||
                !std::equal(kFunctionName.begin(), kFunctionName.end(), packet.payload.begin() + kFunctionOffset))
            {
                continue;
            }
            auto decoded = bahamut::map::DecodeLuaParams(std::span<const std::uint8_t>(packet.payload).subspan(kParamsOffset));
            if (decoded.Succeeded() && decoded.arguments.size() > 2U && decoded.arguments[1].stringValue == name)
            {
                return std::move(decoded.arguments);
            }
        }
        return std::nullopt;
    }

    // The result transaction's COMMIT is the first one after the finish write; an earlier COMMIT re-arms the hook.
    void ArmCommit(const bahamut::map::LocalGuildleveCraftReceipt& receipt, std::size_t finishesBefore, std::size_t stateWritesBefore)
    {
        backend_.afterCommit = [this, receipt, finishesBefore, stateWritesBefore]()
        {
            if (LocalQueryCount(backend_.overrides, bahamut::map::kFinishLocalGuildleveCraftSql) <= finishesBefore)
            {
                ArmCommit(receipt, finishesBefore, stateWritesBefore);
                return;
            }
            Commit(receipt, stateWritesBefore);
        };
    }

    // Rows after the COMMIT derive from the result owner's own writes.
    void Commit(const bahamut::map::LocalGuildleveCraftReceipt& receipt, std::size_t stateWritesBefore)
    {
        using namespace bahamut::map;
        using bahamut::db::testing::ParamAs;
        using bahamut::db::testing::Row;
        const auto& calls    = backend_.overrides.calls;
        const auto  lastCall = [&](std::string_view query) -> const bahamut::db::testing::KeyedFakeDatabase::RecordedCall*
        {
            const auto found = std::find_if(calls.rbegin(), calls.rend(), [&](const auto& call)
                                            {
                                                return call.query == query;
                                            });
            return found == calls.rend() ? nullptr : &*found;
        };
        const auto* finish    = lastCall(kFinishLocalGuildleveCraftSql);
        const auto* appraisal = lastCall(kInsertLocalGuildleveAppraisalSql);
        if (finish == nullptr || appraisal == nullptr)
        {
            // Runs inside the commit; a non-throwing failure keeps the native transaction unwinding intact.
            FAIL_CHECK("result owner committed without a finish or appraisal write");
            return;
        }
        const auto sqlInt = [](const auto value)
        {
            return static_cast<std::int64_t>(value);
        };
        const auto increment = ParamAs<std::uint32_t>(appraisal->params[6]);
        const auto selection = ParamAs<std::uint8_t>(appraisal->params[9]);
        ledger_.receipts.push_back(LocalSucceededReceiptRow(receipt.guildleveId, receipt.variant, receipt.generation, receipt.sequence, receipt.recipeId, receipt.token, ParamAs<std::uint32_t>(finish->params[0]), ParamAs<double>(finish->params[1])));
        Row appraisalRow{ sqlInt(receipt.guildleveId), sqlInt(receipt.variant), receipt.generation, sqlInt(receipt.sequence), sqlInt(increment), sqlInt(ParamAs<std::uint32_t>(appraisal->params[7])), sqlInt(ParamAs<std::uint32_t>(appraisal->params[8])), {} };
        if (selection != 2)
        {
            appraisalRow.back() = sqlInt(selection);
        }
        ledger_.appraisals.push_back(std::move(appraisalRow));
        ledger_.reserved.reset();
        ledger_.rating += increment;
        ledger_.state = 1;
        if (LocalQueryCount(backend_.overrides, kSetLocalGuildleveCraftStateSql) > stateWritesBefore)
        {
            ledger_.state = ParamAs<std::uint8_t>(lastCall(kSetLocalGuildleveCraftStateSql)->params[0]);
        }
        PublishLocalLedger(backend_.overrides, ledger_);
    }

    void CheckClose(const bahamut::map::LocalGuildleveCraftReceipt& receipt)
    {
        using bahamut::db::testing::ParamAs;
        const auto& calls = backend_.overrides.calls;
        const auto  close = std::find_if(calls.rbegin(), calls.rend(), [](const auto& call)
                                         {
                                            return call.query == bahamut::map::kCloseLocalGuildleveCraftSql;
                                         });
        REQUIRE(close != calls.rend());
        CHECK(ParamAs<std::uint32_t>(close->params[1]) == receipt.guildleveId);
        CHECK(ParamAs<std::uint8_t>(close->params[2]) == receipt.variant);
        CHECK(ParamAs<std::uint64_t>(close->params[3]) == receipt.generation);
        CHECK(ParamAs<std::uint32_t>(close->params[4]) == receipt.sequence);
        CHECK(ParamAs<std::uint32_t>(close->params[5]) == receipt.recipeId);
        CHECK(ParamAs<std::string>(close->params[6]) == receipt.token);
    }

    // A closed receipt neither refunds nor produces: the last attempt flips the commission to Failed.
    void FinishClosed(const bahamut::map::LocalGuildleveCraftReceipt& receipt)
    {
        using namespace bahamut::map;
        ledger_.reserved.reset();
        ledger_.receipts.push_back(LocalOpenReceiptRow(receipt.guildleveId, receipt.variant, receipt.generation, receipt.sequence, receipt.recipeId, receipt.token, 2));
        ledger_.state = ledger_.remaining == 0 ? 3 : 1;
        PublishLocalLedger(backend_.overrides, ledger_);
        auto& session = Session(app_);
        REQUIRE(session.character->localGuildleves.size() == 1);
        REQUIRE(session.character->localGuildleves.front().attempt.has_value());
        CHECK(session.character->localGuildleves.front().attempt->attemptsRemaining == ledger_.remaining);
        CHECK(session.character->localGuildleves.front().attempt->state == (ledger_.remaining == 0 ? CharacterLocalGuildleveAttempt::State::Failed : CharacterLocalGuildleveAttempt::State::Active));
        CHECK(LocalQueryCount(backend_.overrides, kInsertLocalGuildleveAppraisalSql) == ledger_.appraisals.size());
    }

    TestApplication&                          app_;
    TestPlayer&                               player_;
    LocalFlowDatabase&                        backend_;
    LocalLedger&                              ledger_;
    const bahamut::map::MapStaticData&        data_;
    std::uint32_t                             replies_    = 0;
    std::size_t                               spends_     = 0;
    std::size_t                               inserts_    = 0;
    std::uint32_t                             yield_      = 0;
    std::uint32_t                             done_       = 0;
    bool                                      pendingAsk_ = false;
    std::vector<bahamut::protocol::SubPacket> answered_;
    bool                                      keepAsk_ = false;
};

} // namespace

TEST_CASE("production passive publishers map every class and rank band", "[map][lua][npc][database][local-publisher][npc-interaction]")
{
    using namespace bahamut::map;
    const auto            data = bahamut::test::ProductionMapStaticData();
    bahamut::lua::LuaHost host(std::filesystem::path("scripts"));
    REQUIRE(host.StartupSucceeded());
    LuaHostMapRuntime runtime(host, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, data->localGuildleves);
    const auto        definitions = runtime.LocalGuildleveDefinitions();
    REQUIRE_FALSE(definitions.empty());
    sol::state_view state(host.RawState());

    struct ExpectedPublisher
    {
        std::uint32_t zoneId;
        const char*   name;
        std::uint32_t classId;
        std::uint32_t location;
    };

    constexpr std::array publishers = {
        ExpectedPublisher{ 133U, "Tmokkri", 1000455U, 1051U },
        ExpectedPublisher{ 155U, "Tierney", 1000456U, 2001U },
        ExpectedPublisher{ 175U, "Eustace", 1001372U, 3051U }
    };
    constexpr std::array classes = { 29U, 30U, 31U, 32U, 33U, 34U, 35U, 36U };
    constexpr std::array bounds  = { 1U, 20U, 40U, 256U };
    for (const auto& expected : publishers)
    {
        CAPTURE(expected.name);
        const auto publisher = PublicNpc(expected.zoneId, expected.name);
        REQUIRE(publisher.actorClassId == expected.classId);
        REQUIRE(publisher.classPath.ends_with("/PopulacePassiveGLPublisher"));
        const auto* issuer = FindLocalGuildlevePublisher(publisher.actorClassId);
        REQUIRE(issuer != nullptr);
        CHECK(issuer->zoneId == expected.zoneId);
        CHECK(issuer->issuingLocation == expected.location);
        MapSession session;
        session.sessionId = kSessionId;
        session.zoneId    = expected.zoneId;
        session.character = MatureCharacter(expected.zoneId, publisher.position);
        for (const auto classId : classes)
        {
            REQUIRE(session.character->classLevels.SetLevelForClassId(bahamut::ClassIdFromValue(static_cast<std::uint8_t>(classId)), 50));
        }
        MapLuaStaticActorEntry owner;
        owner.actorId             = publisher.actorId;
        owner.actorName           = expected.name;
        owner.actorClassId        = publisher.actorClassId;
        owner.classPath           = publisher.classPath;
        const std::array actors   = { owner };
        session.currentEventOwner = owner.actorId;
        MapLuaDispatchContext context{ session, session.zoneId, 1, 0, actors, actors, {}, {}, std::nullopt };
        context.localGuildlevePublisherDefinitions = [&definitions]()
        {
            return definitions;
        };
        auto resolver = std::make_shared<MapLuaHandleResolver>(std::move(context));
        host.SetHandleResolver(resolver);
        host.Handles().PushHandle(host.RawState(), bahamut::lua::LuaHandleKey::Entity({ session.character->id }));
        lua_setglobal(host.RawState(), "publisherPlayer");
        bahamut::db::testing::KeyedFakeDatabase database;
        ConfigureLocalPublisherDatabase(database, session.character->id);
        bahamut::db::testing::ScopedDatabaseInstall install(&database);
        const auto                                  result = state.safe_script(R"lua(
            local pack, band = 0, 0
            publisherRows = {}
            callClientFunction = function(player, name, ...)
                local args = { ... }
                assert(player == publisherPlayer)
                if name == 'talkOfferWelcome' then
                    assert(args[1] == player and args[2] == 8)
                elseif name == 'askOfferPack' then
                    pack, band = pack + 1, 0
                    if pack <= 8 then
                        return pack
                    end
                elseif name == 'askOfferRank' then
                    band = band + 1
                    if band <= 3 then
                        return band
                    end
                elseif name == 'askOfferQuest' then
                    assert(args[1] == player and args[2] == 2 and #args == 10)
                    publisherRows[#publisherRows + 1] = { pack = pack, band = band, args = args }
                else
                    assert(name == 'finishTalkTurn')
                end
            end
            dofile('scripts/actor_templates/populace/PopulacePassiveGLPublisher.lua')
                .onEventStarted(publisherPlayer, {})
        )lua",
                                                                               sol::script_pass_on_error);
        if (!result.valid())
        {
            const sol::error error = result;
            FAIL(error.what());
        }
        const sol::table rows = state["publisherRows"];
        REQUIRE(rows.size() == 24U);
        for (std::size_t index = 0; index < rows.size(); ++index)
        {
            const auto pack = index / 3;
            const auto band = index % 3;
            CAPTURE(pack, band);
            const sol::table row = rows[index + 1];
            CHECK(row["pack"].get<std::size_t>() == pack + 1);
            CHECK(row["band"].get<std::size_t>() == band + 1);
            const sol::table cards = row["args"];
            for (std::size_t slot = 0; slot < 8; ++slot)
            {
                const auto id = cards[slot + 3].get<std::uint32_t>();
                if (id == 0)
                {
                    continue;
                }
                const auto source = std::find_if(data->localGuildleves.begin(), data->localGuildleves.end(), [id](const auto& entry)
                                                 {
                                                     return entry.guildleveId == id;
                                                 });
                REQUIRE(source != data->localGuildleves.end());
                CHECK(source->issuingLocation == expected.location);
                CHECK(source->recommendedClass == classes[pack]);
                const auto level = source->variants[slot % 4].recommendedLevel;
                CHECK(level >= bounds[band]);
                CHECK(level < bounds[band + 1]);
            }
        }
        CHECK(LocalAcceptanceWrites(database) == 0);
        CHECK(session.character->localGuildleves.empty());
    }
}

TEST_CASE("production passive publisher dispatches and reopens menus", "[map][lua][npc][database][local-publisher][npc-interaction]")
{
    // Tmokkri covers the shared publisher menu; every class and band is joined above.
    const auto      publisher = PublicNpc(133U, "Tmokkri");
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    auto            character = MatureCharacter(publisher.zoneId, publisher.position);
    REQUIRE(character.classLevels.SetLevelForClassId(bahamut::ClassId::Crp, 50U));
    Login(app, std::move(character));
    TestPlayer                              player(app, kSessionId);
    bahamut::db::testing::KeyedFakeDatabase database;
    ConfigureLocalPublisherDatabase(database, Session(app).character->id);
    bahamut::db::testing::ScopedDatabaseInstall install(&database);
    const auto                                  welcome = Call(StartTalk(player, publisher.actorId), "talkOfferWelcome");
    REQUIRE(welcome.size() == 2);
    CheckActor(welcome[0], kSessionId);
    CHECK(welcome[1].numberValue == 8);
    REQUIRE(HasCall(Reply(player), "askOfferPack"));
    REQUIRE(HasCall(Reply(player, { 1 }), "askOfferRank"));
    const auto cards = Call(Reply(player, { 1 }), "askOfferQuest");
    REQUIRE(cards.size() == 10);
    CheckActor(cards[0], kSessionId);
    CHECK(cards[1].numberValue == 2);
    const auto count = database.calls.size();
    REQUIRE(HasCall(Reply(player, { -1 }), "askOfferQuest"));
    REQUIRE(HasCall(Reply(player, { 9 }), "askOfferQuest"));
    CHECK(database.calls.size() == count);
    REQUIRE(HasCall(Reply(player), "askOfferRank"));
    REQUIRE(HasCall(Reply(player), "askOfferPack"));
    REQUIRE(HasCall(Reply(player), "finishTalkTurn"));
    CheckClosed(app, Reply(player));
    CHECK(LocalAcceptanceWrites(database) == 0);
    CHECK(Session(app).character->localGuildleves.empty());
    REQUIRE(HasCall(StartTalk(player, publisher.actorId), "talkOfferWelcome"));
    REQUIRE(HasCall(Reply(player), "askOfferPack"));
    REQUIRE(HasCall(Reply(player), "finishTalkTurn"));
    CheckClosed(app, Reply(player));
}

TEST_CASE("production passive publishers rotate offers beside held Retries", "[map][lua][npc][database][local-publisher][npc-interaction]")
{
    using namespace bahamut::map;
    using bahamut::db::testing::Row;
    const auto  data      = bahamut::test::ProductionMapStaticData();
    const auto  publisher = PublicNpc(133U, "Tmokkri");
    const auto* issuer    = FindLocalGuildlevePublisher(publisher.actorClassId);
    REQUIRE(issuer);
    std::map<std::uint32_t, const MapLuaLocalGuildleveEntry*>     candidates;
    std::map<std::pair<std::uint32_t, std::uint8_t>, std::size_t> offerGroupSizes;
    std::size_t                                                   dwell = 1;
    for (const auto& definition : data->localGuildleves)
    {
        if (definition.recommendedClass != 34 || definition.issuingLocation != issuer->issuingLocation)
        {
            continue;
        }
        for (const auto& variant : definition.variants)
        {
            dwell = std::max(dwell, ++offerGroupSizes[{ variant.recommendedLevel, variant.variant }]);
        }
        if (definition.variants[0].recommendedLevel < 20)
        {
            candidates.try_emplace(definition.variants[0].recommendedLevel, &definition);
        }
    }
    REQUIRE(candidates.size() >= 3);
    for (const std::size_t retryCount : { 1U, 3U })
    {
        INFO(retryCount);
        TestApplication            app{ data };
        auto                       character = MatureCharacter(publisher.zoneId, publisher.position, 34);
        std::vector<Row>           offers;
        std::vector<Row>           held;
        std::vector<std::uint32_t> expected;
        for (const auto& [level, definition] : candidates)
        {
            const auto id   = definition->guildleveId;
            const auto slot = expected.size();
            expected.push_back(id);
            offers.push_back({ static_cast<std::int64_t>((34U << 8U) | level), 0, static_cast<std::int64_t>(id), 42 });
            if (slot < retryCount)
            {
                character.localGuildleves.push_back({ static_cast<std::uint16_t>(slot), id, true, false, CharacterLocalGuildleveAttempt{ 1, 9007199254740993ULL + slot, CharacterLocalGuildleveAttempt::State::Failed, 0 } });
                held.push_back({ static_cast<std::int64_t>(slot), static_cast<std::int64_t>(id), 1, 0 });
            }
        }
        LoginLocalPublisherCharacter(app, std::move(character));
        TestPlayer                              player(app, kSessionId);
        bahamut::db::testing::KeyedFakeDatabase database;
        const auto                              boundary = ConfigureLocalPublisherDatabase(database, Session(app).character->id);
        database.onSelect(std::string(kReadLocalPublisherOffersSql), kLocalOfferColumns, offers);
        database.onSelect(std::string(kReadLocalPublisherJournalSql), { "slot", "quest_id", "abandoned", "completed" }, held);
        bahamut::db::testing::ScopedDatabaseInstall install(&database);
        std::vector<std::uint32_t>                  reached;
        std::vector<std::uint32_t>                  retried;
        for (std::size_t step = 0; step < candidates.size(); ++step)
        {
            // A future persisted cursor advances presentation deterministically without a wall-clock wait.
            const auto cursor = boundary + static_cast<std::int64_t>((step + 1) * dwell) * kGuildleveBoundarySeconds;
            database.onSelect(kLocalAllowanceRead, { "allowance", "last_boundary_utc" }, { Row{ 8, cursor } });
            database.onSelect(std::string(kReadLocalPublisherCycleSql), { "last_boundary_utc", "last_generation" }, { Row{ cursor, 42 } });
            REQUIRE(HasCall(StartTalk(player, publisher.actorId), "talkOfferWelcome"));
            REQUIRE(HasCall(Reply(player), "askOfferPack"));
            REQUIRE(HasCall(Reply(player, { 6 }), "askOfferRank"));
            const auto cards = Call(Reply(player, { 1 }), "askOfferQuest");
            REQUIRE(cards.size() == 10);
            CHECK(cards[2].numberValue == expected.front());
            CHECK(cards[6].numberValue != cards[2].numberValue);
            for (const std::int32_t slot : { 1, 5 })
            {
                const auto id = static_cast<std::uint32_t>(cards[slot + 1].numberValue);
                REQUIRE(std::find(expected.begin(), expected.end(), id) != expected.end());
                reached.push_back(id);
                if (std::find(expected.begin(), expected.begin() + retryCount, id) != expected.begin() + retryCount)
                {
                    const auto prompt = Call(Reply(player, { slot }), "askRetryRegionalleve");
                    REQUIRE(prompt.size() == 2);
                    CHECK(prompt[0].numberValue == id);
                    CHECK(prompt[1].numberValue == 8);
                    retried.push_back(id);
                    REQUIRE(HasCall(Reply(player, { 0 }), "askOfferQuest"));
                }
            }
            REQUIRE(HasCall(Reply(player), "askOfferRank"));
            REQUIRE(HasCall(Reply(player), "askOfferPack"));
            REQUIRE(HasCall(Reply(player), "finishTalkTurn"));
            CheckClosed(app, Reply(player));
        }
        for (std::size_t index = 0; index < expected.size(); ++index)
        {
            INFO(expected[index]);
            CHECK(std::find(reached.begin(), reached.end(), expected[index]) != reached.end());
            if (index < retryCount)
            {
                CHECK(std::find(retried.begin(), retried.end(), expected[index]) != retried.end());
            }
        }
        CHECK(LocalAcceptanceWrites(database) == 0);
    }
}

TEST_CASE("production passive publishers report native exception text", "[map][lua][npc][database][local-publisher][npc-interaction]")
{
    using namespace bahamut::map;
    using bahamut::db::testing::Row;
    using Catch::Matchers::ContainsSubstring;
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    const auto      publisher = PublicNpc(133U, "Tmokkri");
    Login(app, MatureCharacter(publisher.zoneId, publisher.position, 34));
    TestPlayer                                  player(app, kSessionId);
    bahamut::db::testing::KeyedFakeDatabase     database;
    bahamut::db::testing::ScopedDatabaseInstall install(&database);
    SECTION("visit preserves the unregistered accrual query")
    {
        const auto characterId = Session(app).character->id;
        const auto boundary    = AdvanceGuildleveBoundary(static_cast<std::int64_t>(std::time(nullptr)), 0, ActiveMapSettings().guildleveResetUtcOffsetSeconds);
        REQUIRE(boundary);
        database.onSelect("SELECT id FROM chara WHERE id = ? FOR UPDATE", { "id" }, { Row{ static_cast<std::int64_t>(characterId) } });
        database.onSelect(kLocalAllowanceRead, { "allowance", "last_boundary_utc" }, { Row{ 8, boundary->lastBoundaryUtc } });
        const auto result = StartTalk(player, publisher.actorId);
        INFO(result.errorName);
        REQUIRE_FALSE(result.succeeded);
        CHECK_THAT(result.errorName, ContainsSubstring("visitLocalGuildlevePublisher: KeyedFakeDatabase::Execute: unregistered query"));
        CHECK_THAT(result.errorName, ContainsSubstring("UPDATE chara_guildleve_allowance SET allowance = ?, last_boundary_utc = ? WHERE character_id = ?"));
    }
    SECTION("acceptance preserves the native result column error")
    {
        ConfigureLocalPublisherDatabase(database, Session(app).character->id);
        REQUIRE(HasCall(StartTalk(player, publisher.actorId), "talkOfferWelcome"));
        REQUIRE(HasCall(Reply(player), "askOfferPack"));
        REQUIRE(HasCall(Reply(player, { 6 }), "askOfferRank"));
        const auto cards = Call(Reply(player, { 1 }), "askOfferQuest");
        REQUIRE(cards.size() == 10);
        const auto card = std::find_if(cards.begin() + 2, cards.end(), [](const auto& entry)
                                       {
                                           return entry.numberValue != 0;
                                       });
        REQUIRE(card != cards.end());
        database.onSelectOnce(std::string(kReadLocalPublisherOffersSql), {}, { Row{} });
        const auto result = Reply(player, { static_cast<std::int32_t>(card - cards.begin() - 1) });
        INFO(result.errorName);
        REQUIRE_FALSE(result.succeeded);
        CHECK_THAT(result.errorName, ContainsSubstring("acceptLocalGuildlevePublisherOffer: InMemoryResultSet: unknown column 'pack_id'"));
        CHECK(LocalAcceptanceWrites(database) == 0);
    }
}

TEST_CASE("production passive publishers save original offers and paid Retry", "[map][lua][npc][database][local-publisher][npc-interaction]")
{
    using namespace bahamut::map;
    using bahamut::db::testing::ParamAs;
    using bahamut::db::testing::Row;
    const auto data = bahamut::test::ProductionMapStaticData();
    for (const auto& [zoneId, name] : std::array{ std::pair{ 133U, "Tmokkri" }, std::pair{ 155U, "Tierney" }, std::pair{ 175U, "Eustace" } })
    {
        for (const bool retry : { false, true })
        {
            INFO(name);
            INFO(retry);
            TestApplication app{ data };
            const auto      publisher = PublicNpc(zoneId, name);
            const auto      targetId  = zoneId == 133 ? 120006U : zoneId == 155 ? 120202U
                                                                                : 120402U;
            const auto      source    = std::find_if(data->localGuildleves.begin(), data->localGuildleves.end(), [&](const auto& row)
                                                     {
                                                 return row.guildleveId == targetId;
                                                     });
            REQUIRE(source != data->localGuildleves.end());
            auto                    character     = MatureCharacter(publisher.zoneId, publisher.position, 34);
            constexpr std::uint64_t oldGeneration = 9007199254740993ULL;
            if (retry)
            {
                character.localGuildleves.push_back({ 3, targetId, true, false, CharacterLocalGuildleveAttempt{ 4, oldGeneration, CharacterLocalGuildleveAttempt::State::Failed, 0 } });
            }
            LoginLocalPublisherCharacter(app, std::move(character));
            if (retry)
            {
                const auto& journal = Session(app).character->localGuildleves;
                REQUIRE(journal.size() == 1);
                REQUIRE(journal[0].attempt);
                REQUIRE(journal[0].attempt->variant == 4);
                REQUIRE(journal[0].attempt->generation == oldGeneration);
                REQUIRE(journal[0].attempt->state == CharacterLocalGuildleveAttempt::State::Failed);
            }
            TestPlayer                              player(app, kSessionId);
            bahamut::db::testing::KeyedFakeDatabase database;
            ConfigureLocalPublisherDatabase(database, Session(app).character->id);
            const auto targetPack = (34U << 8U) | source->variants[3].recommendedLevel;
            if (retry)
            {
                database.onSelect(std::string(kReadLocalPublisherJournalSql), { "slot", "quest_id", "abandoned", "completed" }, { Row{ 3, static_cast<std::int64_t>(targetId), 1, 0 } });
                database.onSelect(std::string(kReadLocalPublisherOffersSql), kLocalOfferColumns, { Row{ static_cast<std::int64_t>(targetPack), 3, static_cast<std::int64_t>(targetId), 42 } });
                database.onSelect(std::string(kReadLocalGuildleveAttemptsSql), kLocalAttemptColumns, { Row{ 3, static_cast<std::int64_t>(targetId), 1, 0, 4, oldGeneration, 3, 0 } });
            }
            bahamut::db::testing::ScopedDatabaseInstall install(&database);
            REQUIRE(HasCall(StartTalk(player, publisher.actorId), "talkOfferWelcome"));
            REQUIRE(HasCall(Reply(player), "askOfferPack"));
            REQUIRE(HasCall(Reply(player, { 6 }), "askOfferRank"));
            const auto  cards    = Call(Reply(player, { 1 }), "askOfferQuest");
            std::size_t selected = 0;
            for (std::size_t slot = 1; slot <= 8; ++slot)
            {
                if ((retry && cards[slot + 1].numberValue == targetId && slot % 4 == 0) || (!retry && cards[slot + 1].numberValue != 0))
                {
                    selected = slot;
                }
            }
            REQUIRE(selected != 0);
            const auto id         = static_cast<std::uint32_t>(cards[selected + 1].numberValue);
            const auto variant    = static_cast<std::uint8_t>((selected - 1) % 4 + 1);
            const auto definition = std::find_if(data->localGuildleves.begin(), data->localGuildleves.end(), [&](const auto& row)
                                                 {
                                                     return row.guildleveId == id;
                                                 });
            REQUIRE(definition != data->localGuildleves.end());
            const auto    packId     = (34U << 8U) | definition->variants[variant - 1].recommendedLevel;
            std::uint64_t generation = 42;
            if (!retry)
            {
                const auto saved = std::find_if(database.calls.rbegin(), database.calls.rend(), [&](const auto& call)
                                                {
                                                    return call.query == kSaveLocalPublisherOfferSql && ParamAs<std::uint16_t>(call.params[2]) == packId &&
                                                           ParamAs<std::uint8_t>(call.params[3]) == variant - 1 && ParamAs<std::uint32_t>(call.params[4]) == id;
                                                });
                REQUIRE(saved != database.calls.rend());
                generation = ParamAs<std::uint64_t>(saved->params[5]);
                CHECK(generation > 9007199254740992ULL);
            }
            database.onSelect(std::string(kReadLocalPublisherOffersSql), kLocalOfferColumns, { Row{ static_cast<std::int64_t>(packId), variant - 1, static_cast<std::int64_t>(id), generation - 1 } });
            if (retry)
            {
                const auto prompt = Call(Reply(player, { static_cast<std::int32_t>(selected) }), "askRetryRegionalleve");
                REQUIRE(prompt.size() == 2);
                CHECK(prompt[0].numberValue == targetId);
                CHECK(prompt[1].numberValue == 8);
                REQUIRE(HasCall(Reply(player, { 0 }), "askOfferQuest"));
            }
            auto attempt = Reply(player, { static_cast<std::int32_t>(selected) });
            if (retry)
            {
                REQUIRE(HasCall(attempt, "askRetryRegionalleve"));
                attempt = Reply(player, { 1 });
            }
            REQUIRE(HasCall(attempt, "talkOfferMaxOver"));
            CHECK(LocalAcceptanceWrites(database) == 0);
            REQUIRE(HasCall(Reply(player), "askOfferQuest"));
            database.onSelect(std::string(kReadLocalPublisherOffersSql), kLocalOfferColumns, { Row{ static_cast<std::int64_t>(packId), variant - 1, static_cast<std::int64_t>(id), generation } });
            auto accepted = Reply(player, { static_cast<std::int32_t>(selected) });
            if (retry)
            {
                REQUIRE(HasCall(accepted, "askRetryRegionalleve"));
                accepted = Reply(player, { 1 });
            }
            REQUIRE(HasCall(accepted, "talkOfferDecide"));
            CHECK(LocalAcceptanceWrites(database) == 2);
            const auto& journal = Session(app).character->localGuildleves;
            REQUIRE(journal.size() == 1);
            CHECK(journal[0].questId == id);
            CHECK(journal[0].slot == (retry ? 3 : 0));
            REQUIRE(journal[0].attempt);
            CHECK(journal[0].attempt->variant == variant);
            CHECK(journal[0].attempt->generation == (retry ? oldGeneration + 1 : 1));
            CHECK(journal[0].attempt->attemptsRemaining == definition->variants[variant - 1].numberOfAttempts);
            const auto debit = std::find_if(database.calls.begin(), database.calls.end(), [](const auto& call)
                                            {
                                                return call.query == kLocalAllowanceDebit;
                                            });
            REQUIRE(debit != database.calls.end());
            CHECK(ParamAs<std::uint16_t>(debit->params[0]) == 7);
            const auto remaining = Call(Reply(player), "askOfferQuest");
            CHECK(remaining[selected + 1].numberValue == 0);
            REQUIRE(HasCall(Reply(player), "askOfferRank"));
            REQUIRE(HasCall(Reply(player), "askOfferPack"));
            REQUIRE(HasCall(Reply(player), "finishTalkTurn"));
            CheckClosed(app, Reply(player));
        }
    }
}

TEST_CASE("production passive publishers refuse local issuance limits", "[map][lua][npc][database][local-publisher][npc-interaction]")
{
    using namespace bahamut::map;
    using bahamut::db::testing::Row;
    const auto data = bahamut::test::ProductionMapStaticData();
    for (const std::string reason : { "zero allowance", "unheld class", "full journal", "already held" })
    {
        INFO(reason);
        const auto      publisher = PublicNpc(133U, "Tmokkri");
        TestApplication app{ data };
        auto            character = MatureCharacter(publisher.zoneId, publisher.position);
        REQUIRE(character.classLevels.SetLevelForClassId(bahamut::ClassId::Wvr, reason == "unheld class" ? 0 : reason == "already held" ? 1
                                                                                                                                        : 50));
        const auto source = std::find_if(data->localGuildleves.begin(), data->localGuildleves.end(), [](const auto& row)
                                         {
                                             return row.guildleveId == 120006;
                                         });
        REQUIRE(source != data->localGuildleves.end());
        if (reason == "already held")
        {
            character.localGuildleves.push_back({ 3, 120006, false, false, CharacterLocalGuildleveAttempt{ 4, 1, CharacterLocalGuildleveAttempt::State::Accepted, source->variants[3].numberOfAttempts } });
        }
        if (reason == "full journal")
        {
            for (const auto& entry : data->localGuildleves)
            {
                if (entry.recommendedClass == 1 || entry.recommendedClass == 34)
                {
                    continue;
                }
                character.localGuildleves.push_back({ static_cast<std::uint16_t>(character.localGuildleves.size()), entry.guildleveId, false, false, CharacterLocalGuildleveAttempt{ 1, 1, CharacterLocalGuildleveAttempt::State::Accepted, entry.variants[0].numberOfAttempts } });
                if (character.localGuildleves.size() == 8)
                {
                    break;
                }
            }
        }
        LoginLocalPublisherCharacter(app, std::move(character));
        if (reason == "full journal")
        {
            const auto& journal = Session(app).character->localGuildleves;
            REQUIRE(journal.size() == 8);
            for (const auto& row : journal)
            {
                REQUIRE(row.attempt);
                REQUIRE(row.attempt->state == CharacterLocalGuildleveAttempt::State::Accepted);
            }
        }
        TestPlayer                              player(app, kSessionId);
        bahamut::db::testing::KeyedFakeDatabase database;
        ConfigureLocalPublisherDatabase(database, Session(app).character->id, reason == "zero allowance" ? 0 : 8);
        std::vector<Row> heldRows;
        for (const auto& row : Session(app).character->localGuildleves)
        {
            heldRows.push_back({ static_cast<std::int64_t>(row.slot), static_cast<std::int64_t>(row.questId), 0, 0 });
        }
        database.onSelect(std::string(kReadLocalPublisherJournalSql), { "slot", "quest_id", "abandoned", "completed" }, heldRows);
        if (reason == "already held")
        {
            database.onSelect(std::string(kReadLocalPublisherOffersSql), kLocalOfferColumns, { Row{ static_cast<std::int64_t>((34U << 8U) | 1U), 3, 120006, 42 } });
        }
        const auto                                  journalBefore = Session(app).character->localGuildleves;
        bahamut::db::testing::ScopedDatabaseInstall install(&database);
        REQUIRE(HasCall(StartTalk(player, publisher.actorId), "talkOfferWelcome"));
        REQUIRE(HasCall(Reply(player), "askOfferPack"));
        if (reason == "unheld class")
        {
            const auto count = database.calls.size();
            REQUIRE(HasCall(Reply(player, { 6 }), "talkOfferMaxOver"));
            CHECK(database.calls.size() == count);
            REQUIRE(HasCall(Reply(player), "askOfferPack"));
        }
        else
        {
            REQUIRE(HasCall(Reply(player, { 6 }), "askOfferRank"));
            const auto  cards    = Call(Reply(player, { 1 }), "askOfferQuest");
            std::size_t selected = 0;
            for (std::size_t slot = 1; slot <= 8; ++slot)
            {
                if (cards[slot + 1].numberValue != 0 && (reason != "already held" || cards[slot + 1].numberValue == 120006))
                {
                    selected = slot;
                }
            }
            REQUIRE(selected != 0);
            const auto count = database.calls.size();
            REQUIRE(HasCall(Reply(player, { static_cast<std::int32_t>(selected) }), "talkOfferMaxOver"));
            CHECK(database.calls.size() == count);
            REQUIRE(HasCall(Reply(player), "askOfferQuest"));
            REQUIRE(HasCall(Reply(player), "askOfferRank"));
            REQUIRE(HasCall(Reply(player), "askOfferPack"));
        }
        REQUIRE(HasCall(Reply(player), "finishTalkTurn"));
        CheckClosed(app, Reply(player));
        CHECK(LocalAcceptanceWrites(database) == 0);
        const auto& journal = Session(app).character->localGuildleves;
        REQUIRE(journal.size() == journalBefore.size());
        for (std::size_t slot = 0; slot < journal.size(); ++slot)
        {
            CHECK(journal[slot].questId == journalBefore[slot].questId);
            REQUIRE(journal[slot].attempt);
            CHECK(journal[slot].attempt->generation == journalBefore[slot].attempt->generation);
            CHECK(journal[slot].attempt->attemptsRemaining == journalBefore[slot].attempt->attemptsRemaining);
        }
    }
}

TEST_CASE("local Guildleve continue prompt repeats the held recipe without a new pick", "[map][lua][npc][database][local-publisher][npc-interaction]")
{
    using namespace bahamut::map;
    const auto data      = bahamut::test::ProductionMapStaticData();
    bool       exercised = false;
    // Some first commissions complete in one craft and so never continue.
    for (std::uint32_t classId = 29U; classId <= 36U && !exercised; ++classId)
    {
        INFO(classId);
        LocalClassFlow flow(data, classId);
        const auto     published = flow.Accept();
        const auto&    variant   = published.definition->variants[published.variant - 1];
        const auto     listed    = LocalListedRecipes(*data, classId, variant);
        REQUIRE_FALSE(listed.empty());
        std::size_t chosen = 0;
        for (std::size_t index = 1; index < listed.size(); ++index)
        {
            if (listed[index]->resultQuantity > listed[chosen]->resultQuantity)
            {
                chosen = index;
            }
        }
        const auto crafts = (variant.objectiveQuantity + listed[chosen]->resultQuantity - 1U) / listed[chosen]->resultQuantity;
        REQUIRE(crafts <= variant.numberOfAttempts);
        if (crafts < 2U)
        {
            continue;
        }
        exercised = true;

        auto&            db = flow.backend.overrides;
        LocalCraftClient craft(flow);
        craft.KeepAsk();
        craft.Open();
        craft.Succeed(craft.Reserve(listed, chosen));
        for (std::uint32_t index = 1; index < crafts; ++index)
        {
            INFO("continued craft " << index);
            craft.Succeed(craft.ContinueReserve(listed, chosen));
        }
        // A completed objective ends the loop: the ordinary start widget returns and nothing reserves again.
        CHECK(craft.AnswerAsk(1, "start"));
        craft.Close();
        CHECK(LocalQueryCount(db, kSpendLocalGuildleveCraftSql) == crafts);
        CHECK(Session(flow.app).character->localGuildleves[0].attempt->state == CharacterLocalGuildleveAttempt::State::Completed);
    }
    CHECK(exercised);
}

TEST_CASE("production local Guildleve classes compose publisher offer and craft and runtime turn-in", "[map][lua][npc][database][local-publisher][npc-interaction]")
{
    using namespace bahamut::map;
    using bahamut::db::testing::ParamAs;
    const auto classId = GENERATE(29U, 30U, 31U, 32U, 33U, 34U, 35U, 36U);
    INFO(classId);
    const auto     data = bahamut::test::ProductionMapStaticData();
    LocalClassFlow flow(data, classId);
    auto&          db         = flow.backend.overrides;
    const auto     published  = flow.Accept();
    const auto&    definition = *published.definition;
    const auto&    variant    = definition.variants[published.variant - 1];
    REQUIRE(variant.objectiveQuantity >= 1);
    const auto listed = LocalListedRecipes(*data, classId, variant);
    REQUIRE_FALSE(listed.empty());
    std::size_t chosen = 0;
    for (std::size_t index = 1; index < listed.size(); ++index)
    {
        if (listed[index]->resultQuantity > listed[chosen]->resultQuantity)
        {
            chosen = index;
        }
    }
    const auto yield = listed[chosen]->resultQuantity;
    REQUIRE(yield >= 1);
    const auto crafts = (variant.objectiveQuantity + yield - 1U) / yield;
    REQUIRE(crafts <= variant.numberOfAttempts);

    SECTION("delivery claims through the real delivery NPC talk")
    {
        const auto* contact = FindLocalDeliveryContact(definition.deliveryDisplayName);
        REQUIRE(contact != nullptr);
        LocalCraftClient craft(flow);
        craft.Open();
        for (std::uint32_t index = 0; index < crafts; ++index)
        {
            INFO("craft " << index);
            craft.Succeed(craft.Reserve(listed, chosen));
        }
        craft.Close();
        CHECK(LocalQueryCount(db, kSpendLocalGuildleveCraftSql) == crafts);
        CHECK(LocalQueryCount(db, kInsertLocalGuildleveCraftSql) == crafts);
        CHECK(LocalQueryCount(db, kFinishLocalGuildleveCraftSql) == crafts);
        CHECK(LocalQueryCount(db, kInsertLocalGuildleveAppraisalSql) == crafts);
        CHECK(LocalQueryCount(db, kSetLocalGuildleveCraftStateSql) == 1);
        CHECK(LocalQueryCount(db, kCloseLocalGuildleveCraftSql) == 0);
        CHECK(LocalQueryCount(db, kLocalFailedClose) == 0);
        CHECK(LocalQueryCount(db, kLocalAllowanceDebit) == 1);
        const auto& journal = Session(flow.app).character->localGuildleves;
        REQUIRE(journal.size() == 1);
        REQUIRE(journal[0].attempt);
        CHECK(journal[0].attempt->state == CharacterLocalGuildleveAttempt::State::Completed);
        CHECK(ItemCount(flow.app, variant.objectiveItemId) == 0);

        // The delivery claim counts one local levequest, and any gil it pays.
        flow.app.Runtime().EnableAchievementLookup();
        db.onSelect("SELECT achievement_points FROM chara WHERE id = ?", { "achievement_points" }, { { std::uint64_t{ 0 } } });
        db.onSelect("SELECT achievement.reward_points, state.completed_at, "
                    "COALESCE(state.progress, 0) AS progress, COALESCE(state.progress_flags, 0) AS progress_flags, "
                    "EXISTS (SELECT 1 FROM chara_achievements WHERE character_id = ? AND achievement_id = ? AND completed_at IS NOT NULL) AS unlocked "
                    "FROM achievement LEFT JOIN chara_achievements AS state "
                    "ON state.achievement_id = achievement.achievement_id AND state.character_id = ? "
                    "WHERE achievement.achievement_id = ?",
                    { "reward_points", "completed_at", "progress", "progress_flags", "unlocked" },
                    { { std::uint64_t{ 5 }, std::monostate{}, std::uint64_t{ 0 }, std::uint64_t{ 0 }, std::uint64_t{ 1 } } });
        const std::string progressInsert =
            "INSERT INTO chara_achievements (character_id, achievement_id, progress, progress_flags, completed_at) "
            "VALUES (?, ?, ?, ?, IF(?, UNIX_TIMESTAMP(), NULL)) ON DUPLICATE KEY UPDATE "
            "progress = VALUES(progress), progress_flags = VALUES(progress_flags), completed_at = VALUES(completed_at)";
        db.onUpdate(progressInsert, 1);

        const auto rewardBefore = ItemCount(flow.app, variant.rewardItemId);
        if (contact->zoneId != Session(flow.app).zoneId)
        {
            REQUIRE(flow.player.GotoZone(contact->zoneId, contact->position.x, contact->position.y, contact->position.z));
            CompleteZoneIn(flow.app);
        }
        else
        {
            MoveTo(flow.app, contact->position);
        }
        const auto& streamed = Session(flow.app).streamedActorIds;
        if (std::find(streamed.begin(), streamed.end(), contact->actorId) == streamed.end())
        {
            flow.player.SeedStreamedActor(contact->actorId);
        }
        REQUIRE(HasCall(StartTalk(flow.player, contact->actorId), "switchEvent"));
        Reply(flow.player, { 0, 1 });
        for (int turn = 0; turn < 6 && Session(flow.app).currentEventOwner != 0; ++turn)
        {
            Reply(flow.player);
        }
        CHECK(Session(flow.app).currentEventOwner == 0);

        std::vector<std::uint32_t> counted;
        for (const auto& call : db.calls)
        {
            if (call.query == progressInsert)
            {
                const auto achievementId = ParamAs<std::uint32_t>(call.params[1]);
                if (achievementId >= 1000)
                {
                    counted.push_back(achievementId);
                }
            }
        }
        CHECK(counted == std::vector<std::uint32_t>{ 1021, 1022, 1023, 1024, 1025, 1026, 1027 });

        const auto archive = std::find_if(db.calls.begin(), db.calls.end(), [](const auto& call)
                                          {
                                              return call.query == kArchiveLocalGuildleveTerminalSql;
                                          });
        REQUIRE(archive != db.calls.end());
        CHECK(LocalQueryCount(db, kArchiveLocalGuildleveTerminalSql) == 1);
        CHECK(ParamAs<std::uint8_t>(archive->params[1]) == 0);
        CHECK(ParamAs<std::uint32_t>(archive->params[2]) == variant.rewardItemId);
        CHECK(ParamAs<std::uint64_t>(archive->params[3]) == variant.rewardQuantity);
        CHECK(LocalQueryCount(db, kDeleteLocalGuildleveTerminalSql) == 1);
        CHECK(LocalQueryCount(db, kLocalHistoryInsert) == 1);
        CHECK(LocalQueryCount(db, kLocalAllowanceDebit) == 1);
        CHECK(Session(flow.app).character->localGuildleves.empty());
        if (variant.rewardItemId != 0)
        {
            CHECK(HasInventoryItem(*Session(flow.app).character, variant.rewardItemId));
            if (variant.rewardItemId != variant.objectiveItemId)
            {
                CHECK(ItemCount(flow.app, variant.rewardItemId) == rewardBefore + variant.rewardQuantity);
            }
        }
    }

    SECTION("abandon after reserve ends the commission through the Journal command")
    {
        LocalCraftClient craft(flow);
        craft.Open();
        craft.Abort(craft.Reserve(listed, chosen));
        craft.Close();
        CHECK(LocalQueryCount(db, kCloseLocalGuildleveCraftSql) == 1);
        const auto rewardBefore = ItemCount(flow.app, variant.rewardItemId);

        // The Journal command only abandons once no reservation is pending.
        const auto result = flow.player.StartEvent(
            bahamut::map::kStaticActorIdBase | 24241U, "commandRequest", 2U, 0U, fixtures::LuaNumberTail({ static_cast<std::int32_t>(definition.guildleveId), 3 }));
        INFO(result.errorName);
        REQUIRE(result.succeeded);
        const auto archive = std::find_if(db.calls.begin(), db.calls.end(), [](const auto& call)
                                          {
                                              return call.query == kArchiveLocalGuildleveTerminalSql;
                                          });
        REQUIRE(archive != db.calls.end());
        CHECK(ParamAs<std::uint8_t>(archive->params[1]) == 1);
        CHECK(ParamAs<std::uint32_t>(archive->params[2]) == 0);
        CHECK(ParamAs<std::uint64_t>(archive->params[3]) == 0);
        CHECK(LocalQueryCount(db, kDeleteLocalGuildleveTerminalSql) == 1);
        CHECK(LastPropertyValue(result.clientSends, "work.guildleveId[" + std::to_string(8U + flow.ledger.slot) + "]") == 0U);
        CHECK(LocalQueryCount(db, kLocalHistoryInsert) == 0);
        // The spent attempt is never refunded or recharged by abandonment.
        CHECK(LocalQueryCount(db, kLocalAllowanceDebit) == 1);
        CHECK(Session(flow.app).character->localGuildleves.empty());
        CHECK(ItemCount(flow.app, variant.objectiveItemId) == 0);
        CHECK(ItemCount(flow.app, variant.rewardItemId) == rewardBefore);
    }
}

TEST_CASE("production local Guildleve synthesis credits the commission without minting its output", "[map][lua][npc][database][local-publisher][npc-interaction]")
{
    using namespace bahamut::map;
    using bahamut::db::testing::ParamAs;
    // Tin Ore: no local commission rewards or asks for it, so the stack never merges with a delivery.
    constexpr std::uint32_t kUnrelatedItem = 10001001U;
    constexpr std::uint64_t kUnrelatedId   = 0xCAFE01U;
    const auto              data           = bahamut::test::ProductionMapStaticData();
    // The commission rotates with the Guildleve cycle, so a collision must fail every run.
    for (const auto& entry : data->localGuildleves)
    {
        for (const auto& candidate : entry.variants)
        {
            INFO("guildleve " << entry.guildleveId << " variant " << static_cast<unsigned>(candidate.variant));
            CHECK(candidate.rewardItemId != kUnrelatedItem);
            CHECK(candidate.objectiveItemId != kUnrelatedItem);
        }
    }
    LocalClassFlow flow(data, 29U);
    auto&          db         = flow.backend.overrides;
    const auto     published  = flow.Accept();
    const auto&    definition = *published.definition;
    const auto&    variant    = definition.variants[published.variant - 1];
    const auto     listed     = LocalListedRecipes(*data, 29U, variant);
    REQUIRE_FALSE(listed.empty());
    // The highest-yield listed recipe; every local recipe minted its output the same way.
    std::size_t chosen = 0;
    for (std::size_t index = 1; index < listed.size(); ++index)
    {
        if (listed[index]->resultQuantity > listed[chosen]->resultQuantity)
        {
            chosen = index;
        }
    }
    const auto yield = listed[chosen]->resultQuantity;
    REQUIRE(yield >= 1);
    const auto crafts = (variant.objectiveQuantity + yield - 1U) / yield;
    REQUIRE(crafts <= variant.numberOfAttempts);

    // An unrelated stack must survive the settlement untouched.
    auto& character = *Session(flow.app).character;
    auto  normal    = std::find_if(character.itemPackages.begin(), character.itemPackages.end(), [](const auto& package)
                                   {
                                   return package.packageId == kCharacterItemPackageNormal;
                                   });
    REQUIRE(normal != character.itemPackages.end());
    normal->items.push_back(fixtures::MakeInventoryItem(kUnrelatedId, kUnrelatedItem, 5, 1));
    const auto unrelatedBefore = ItemCount(flow.app, kUnrelatedItem);
    // Saves replace the package vector, so every read looks the package up again.
    const auto normalItems = [&]() -> const std::vector<CharacterInventoryItem>&
    {
        for (const auto& package : Session(flow.app).character->itemPackages)
        {
            if (package.packageId == kCharacterItemPackageNormal)
            {
                return package.items;
            }
        }
        FAIL("normal package missing");
        throw std::logic_error("normal package missing");
    };
    const auto slotsBefore = normalItems().size();
    const auto toolStateOf = [&]()
    {
        std::uint32_t total = 0;
        for (const auto& item : normalItems())
        {
            total += item.modifiers ? item.modifiers->durability + item.modifiers->spiritbind : 0U;
        }
        return total;
    };
    const auto toolStateBefore = toolStateOf();

    LocalCraftClient craft(flow);
    craft.Open();
    std::vector<bahamut::protocol::SubPacket> sends;
    const std::string                         suffix = "[" + std::to_string(8U + flow.ledger.slot) + "]";
    for (std::uint32_t index = 0; index < crafts; ++index)
    {
        INFO("craft " << index);
        const auto receipt = craft.Reserve(listed, chosen);
        if (index == 0)
        {
            // The first reservation starts the attempt: not done, checked.
            const auto reserved = craft.Sent();
            CHECK(LastPropertyValue(reserved, "work.guildleveDone" + suffix) == 0U);
            CHECK(LastPropertyValue(reserved, "work.guildleveChecked" + suffix) == 1U);
        }
        auto craftSends = craft.Succeed(receipt);
        sends.insert(sends.end(), craftSends.begin(), craftSends.end());
    }
    craft.Close();
    CHECK(LastPropertyValue(sends, "work.guildleveDone" + suffix) == 1U);
    CHECK(LastPropertyValue(sends, "work.guildleveChecked" + suffix) == 1U);

    CHECK(LocalQueryCount(db, kFinishLocalGuildleveCraftSql) == crafts);
    CHECK(LocalQueryCount(db, kInsertLocalGuildleveAppraisalSql) == crafts);
    CHECK(LocalQueryCount(db, kSetLocalGuildleveCraftStateSql) == 1);
    const auto& journal = Session(flow.app).character->localGuildleves;
    REQUIRE(journal.size() == 1);
    REQUIRE(journal[0].attempt);
    CHECK(journal[0].attempt->state == CharacterLocalGuildleveAttempt::State::Completed);
    CHECK(ItemCount(flow.app, variant.objectiveItemId) == 0);
    CHECK(ItemCount(flow.app, kUnrelatedItem) == unrelatedBefore);
    CHECK(normalItems().size() == slotsBefore);
    // Only tool wear or spiritbond may touch the inventory; without either no inventory packet is sent.
    if (toolStateOf() == toolStateBefore)
    {
        CHECK(std::none_of(sends.begin(), sends.end(), [](const auto& packet)
                           {
                               return fixtures::HasOpcode(packet, bahamut::protocol::MapServerOpcode::InventoryBeginChange);
                           }));
    }

    const auto* contact = FindLocalDeliveryContact(definition.deliveryDisplayName);
    REQUIRE(contact != nullptr);
    const auto rewardBefore = ItemCount(flow.app, variant.rewardItemId);
    if (contact->zoneId != Session(flow.app).zoneId)
    {
        REQUIRE(flow.player.GotoZone(contact->zoneId, contact->position.x, contact->position.y, contact->position.z));
        CompleteZoneIn(flow.app);
    }
    else
    {
        MoveTo(flow.app, contact->position);
    }
    const auto& streamed = Session(flow.app).streamedActorIds;
    if (std::find(streamed.begin(), streamed.end(), contact->actorId) == streamed.end())
    {
        flow.player.SeedStreamedActor(contact->actorId);
    }
    REQUIRE(HasCall(StartTalk(flow.player, contact->actorId), "switchEvent"));
    Reply(flow.player, { 0, 1 });
    for (int turn = 0; turn < 6 && Session(flow.app).currentEventOwner != 0; ++turn)
    {
        Reply(flow.player);
    }
    CHECK(Session(flow.app).currentEventOwner == 0);

    // Exactly one frozen reward, no objective item before or after delivery, and no replay.
    CHECK(LocalQueryCount(db, kArchiveLocalGuildleveTerminalSql) == 1);
    CHECK(Session(flow.app).character->localGuildleves.empty());
    CHECK(ItemCount(flow.app, variant.rewardItemId) == rewardBefore + variant.rewardQuantity);
    CHECK(ItemCount(flow.app, variant.objectiveItemId) == (variant.objectiveItemId == variant.rewardItemId ? variant.rewardQuantity : 0U));
    CHECK(ItemCount(flow.app, kUnrelatedItem) == unrelatedBefore);
}

TEST_CASE("full regional journal does not block local acceptance", "[map][lua][npc][database][local-publisher][npc-interaction]")
{
    using namespace bahamut::map;
    const auto      data      = bahamut::test::ProductionMapStaticData();
    const auto      publisher = PublicNpc(133U, "Tmokkri");
    TestApplication app{ data };
    auto            character = MatureCharacter(publisher.zoneId, publisher.position);
    REQUIRE(character.classLevels.SetLevelForClassId(bahamut::ClassId::Wvr, 50U));
    LoginLocalPublisherCharacter(app, std::move(character));
    for (std::uint16_t slot = 0; slot < 8; ++slot)
    {
        CharacterRegionalGuildleve regional;
        regional.slot        = slot;
        regional.guildleveId = static_cast<std::uint16_t>(100U + slot);
        Session(app).character->regionalGuildleves.push_back(regional);
    }
    TestPlayer                              player(app, kSessionId);
    bahamut::db::testing::KeyedFakeDatabase database;
    ConfigureLocalPublisherDatabase(database, Session(app).character->id);
    bahamut::db::testing::ScopedDatabaseInstall install(&database);
    // The regional and local journals hold eight slots each, independently.
    const auto published = AcceptFirstPublishedLocalCommission(app, player, database, data->localGuildleves, 34U, publisher);
    CHECK(published.definition->recommendedClass == 34);
    CHECK(Session(app).character->regionalGuildleves.size() == 8);
    CHECK(Session(app).character->localGuildleves.size() == 1);
}

TEST_CASE("production local Guildleve failed attempt composes with paid Retry", "[map][lua][npc][database][local-publisher][npc-interaction]")
{
    using namespace bahamut::map;
    using bahamut::db::testing::ParamAs;
    using bahamut::db::testing::Row;
    const auto              data          = bahamut::test::ProductionMapStaticData();
    constexpr std::uint32_t targetId      = 120006U;
    constexpr std::uint64_t oldGeneration = 9007199254740993ULL;
    const auto              source        = std::find_if(data->localGuildleves.begin(), data->localGuildleves.end(), [](const auto& row)
                                                         {
                                         return row.guildleveId == targetId;
                                                         });
    REQUIRE(source != data->localGuildleves.end());
    REQUIRE(source->recommendedClass == 34);
    const auto& variant = source->variants[3];
    const auto  maximum = variant.numberOfAttempts;
    REQUIRE(maximum >= 1);
    const auto listed = LocalListedRecipes(*data, 34U, variant);
    REQUIRE_FALSE(listed.empty());

    // The held commission is on its final attempt: every earlier attempt is already spent and closed.
    LocalClassFlow flow(data, 34U, CharacterLocalGuildleve{ 3, targetId, false, false, CharacterLocalGuildleveAttempt{ 4, oldGeneration, CharacterLocalGuildleveAttempt::State::Active, 1 } });
    auto&          db       = flow.backend.overrides;
    flow.ledger.slot        = 3;
    flow.ledger.guildleveId = targetId;
    flow.ledger.variant     = 4;
    flow.ledger.generation  = oldGeneration;
    flow.ledger.state       = 1;
    flow.ledger.remaining   = 1;
    for (std::uint32_t sequence = 1; sequence < maximum; ++sequence)
    {
        flow.ledger.receipts.push_back(LocalOpenReceiptRow(targetId, 4, oldGeneration, sequence, listed[0]->id, std::to_string(100U + sequence), 2));
    }
    PublishLocalLedger(db, flow.ledger);

    LocalCraftClient craft(flow);
    craft.Open();
    auto failedSends = craft.Exhaust(craft.Reserve(listed, 0));
    craft.Close();
    // The Failed row is projected into the client's work array at index 8 + slot.
    for (auto& packet : flow.app.Runtime().DrainPendingSessionSends(kSessionId))
    {
        failedSends.push_back(std::move(packet));
    }
    CHECK(LastPropertyValue(failedSends, "work.guildleveId[11]") == 6U);
    CHECK(LastPropertyValue(failedSends, "work.guildleveDone[11]") == 1U);
    CHECK(LastPropertyValue(failedSends, "work.guildleveChecked[11]") == 0U);
    CHECK(LocalQueryCount(db, kSpendLocalGuildleveCraftSql) == 1);
    CHECK(LocalQueryCount(db, kCloseLocalGuildleveCraftSql) == 1);
    const auto failedClose = std::find_if(db.calls.begin(), db.calls.end(), [](const auto& call)
                                          {
                                              return call.query == kLocalFailedClose;
                                          });
    REQUIRE(failedClose != db.calls.end());
    CHECK(ParamAs<std::uint32_t>(failedClose->params[1]) == targetId);
    CHECK(ParamAs<std::uint64_t>(failedClose->params[3]) == oldGeneration);
    CHECK(LocalQueryCount(db, kLocalAllowanceDebit) == 0);

    const auto targetPack = (34U << 8U) | variant.recommendedLevel;
    db.onSelect(std::string(kReadLocalPublisherJournalSql), { "slot", "quest_id", "abandoned", "completed" }, { Row{ 3, static_cast<std::int64_t>(targetId), 0, 0 } });
    db.onSelect(std::string(kReadLocalPublisherOffersSql), kLocalOfferColumns, { Row{ static_cast<std::int64_t>(targetPack), 3, static_cast<std::int64_t>(targetId), 42 } });
    REQUIRE(HasCall(StartTalk(flow.player, flow.publisher.actorId), "talkOfferWelcome"));
    REQUIRE(HasCall(Reply(flow.player), "askOfferPack"));
    REQUIRE(HasCall(Reply(flow.player, { 6 }), "askOfferRank"));
    const auto  cards    = Call(Reply(flow.player, { 1 }), "askOfferQuest");
    std::size_t selected = 0;
    for (std::size_t slot = 1; slot <= 8; ++slot)
    {
        if (cards[slot + 1].numberValue == targetId && slot % 4 == 0)
        {
            selected = slot;
        }
    }
    REQUIRE(selected != 0);
    REQUIRE(HasCall(Reply(flow.player, { static_cast<std::int32_t>(selected) }), "askRetryRegionalleve"));
    const auto decided = Reply(flow.player, { 1 });
    REQUIRE(HasCall(decided, "talkOfferDecide"));
    CHECK(LastPropertyValue(decided.clientSends, "work.guildleveId[11]") == 6U);
    CHECK(LastPropertyValue(decided.clientSends, "work.guildleveDone[11]") == 0U);
    CHECK(LastPropertyValue(decided.clientSends, "work.guildleveChecked[11]") == 0U);

    CHECK(LocalAcceptanceWrites(db) == 2);
    const auto closeOld = std::find_if(db.calls.begin(), db.calls.end(), [](const auto& call)
                                       {
                                           return call.query == kCloseOldLocalGuildleveCraftsSql;
                                       });
    const auto retry    = std::find_if(db.calls.begin(), db.calls.end(), [](const auto& call)
                                       {
                                        return call.query == kRetryLocalGuildleveAttemptSql;
                                       });
    REQUIRE(LocalQueryCount(db, kCloseOldLocalGuildleveCraftsSql) == 1);
    REQUIRE(closeOld != db.calls.end());
    REQUIRE(retry != db.calls.end());
    CHECK(closeOld < retry);
    CHECK(ParamAs<std::uint32_t>(closeOld->params[1]) == targetId);
    CHECK(ParamAs<std::uint8_t>(closeOld->params[2]) == 4);
    CHECK(ParamAs<std::uint64_t>(closeOld->params[3]) == oldGeneration);
    CHECK(ParamAs<std::uint64_t>(retry->params[0]) == oldGeneration + 1);
    const auto debit = std::find_if(db.calls.begin(), db.calls.end(), [](const auto& call)
                                    {
                                        return call.query == kLocalAllowanceDebit;
                                    });
    REQUIRE(debit != db.calls.end());
    CHECK(LocalQueryCount(db, kLocalAllowanceDebit) == 1);
    CHECK(ParamAs<std::uint16_t>(debit->params[0]) == 7);
    const auto& journal = Session(flow.app).character->localGuildleves;
    REQUIRE(journal.size() == 1);
    REQUIRE(journal[0].attempt);
    CHECK(journal[0].slot == 3);
    CHECK(journal[0].attempt->generation == oldGeneration + 1);
    CHECK(journal[0].attempt->state == CharacterLocalGuildleveAttempt::State::Accepted);
    CHECK(journal[0].attempt->attemptsRemaining == maximum);
    REQUIRE(HasCall(Reply(flow.player), "askOfferQuest"));
    REQUIRE(HasCall(Reply(flow.player), "askOfferRank"));
    REQUIRE(HasCall(Reply(flow.player), "askOfferPack"));
    REQUIRE(HasCall(Reply(flow.player), "finishTalkTurn"));
    CheckClosed(flow.app, Reply(flow.player));

    // The new generation reserves from sequence 1 through CraftCommand; the old generation is refused with no spend.
    flow.ledger             = {};
    flow.ledger.slot        = 3;
    flow.ledger.guildleveId = targetId;
    flow.ledger.variant     = 4;
    flow.ledger.generation  = oldGeneration + 1;
    flow.ledger.state       = 0;
    flow.ledger.remaining   = maximum;
    PublishLocalLedger(db, flow.ledger);
    CHECK_FALSE(ReserveLocalGuildleveCraft(Session(flow.app).character->id, targetId, 4, oldGeneration, *listed[0], "5001", data->localGuildleves).applied);
    CHECK(LocalQueryCount(db, kSpendLocalGuildleveCraftSql) == 1);
    craft.Open();
    const auto fresh = craft.Reserve(listed, 0);
    CHECK(fresh.generation == oldGeneration + 1);
    CHECK(fresh.sequence == 1);
    CHECK(LocalQueryCount(db, kSpendLocalGuildleveCraftSql) == 2);
    CHECK(LocalQueryCount(db, kLocalAllowanceDebit) == 1);
    craft.Abort(fresh);
    craft.Close();
}

TEST_CASE("production Journal Retry restarts only a Failed local Guildleve for one allowance", "[map][lua][npc][database][local-publisher][npc-interaction]")
{
    using namespace bahamut::map;
    using bahamut::db::testing::ParamAs;
    using State                              = CharacterLocalGuildleveAttempt::State;
    const auto                 data          = bahamut::test::ProductionMapStaticData();
    constexpr std::uint32_t    targetId      = 120006U;
    constexpr std::uint64_t    oldGeneration = 9007199254740993ULL;
    constexpr std::string_view kRetryRefusal = "The guildleve could not be retried.";
    const auto                 source        = std::find_if(data->localGuildleves.begin(), data->localGuildleves.end(), [](const auto& row)
                                                            {
                                         return row.guildleveId == targetId;
                                                            });
    REQUIRE(source != data->localGuildleves.end());
    const auto maximum = source->variants[3].numberOfAttempts;
    REQUIRE(maximum >= 1);

    struct RetryCase
    {
        const char*   name;
        State         session;
        std::uint64_t storedGeneration;
        State         stored;
        std::uint16_t balance;
        bool          retried;
        bool          charged;
    };

    const std::array<RetryCase, 8> cases{ {
        { "Failed", State::Failed, oldGeneration, State::Failed, 8, true, true },
        { "Failed with no allowance", State::Failed, oldGeneration, State::Failed, 0, false, false },
        { "committed retry whose reply was lost", State::Failed, oldGeneration + 1, State::Accepted, 8, true, false },
        { "stored row is not the next generation", State::Failed, oldGeneration + 2, State::Accepted, 8, false, false },
        { "Accepted", State::Accepted, oldGeneration, State::Accepted, 8, false, false },
        { "Active", State::Active, oldGeneration, State::Active, 8, false, false },
        { "Completed", State::Completed, oldGeneration, State::Completed, 8, false, false },
        { "stored row Active", State::Failed, oldGeneration, State::Active, 8, false, false },
    } };
    for (const auto& entry : cases)
    {
        INFO(entry.name);
        const auto remaining = [&](State state)
        {
            return state == State::Accepted ? maximum : (state == State::Failed ? 0U : 1U);
        };
        LocalClassFlow flow(data, 34U, CharacterLocalGuildleve{ 3, targetId, false, false, CharacterLocalGuildleveAttempt{ 4, oldGeneration, entry.session, remaining(entry.session) } });
        auto&          db = flow.backend.overrides;
        ConfigureLocalPublisherDatabase(db, Session(flow.app).character->id, entry.balance);
        flow.ledger.slot        = 3;
        flow.ledger.guildleveId = targetId;
        flow.ledger.variant     = 4;
        flow.ledger.generation  = entry.storedGeneration;
        flow.ledger.state       = static_cast<std::uint8_t>(entry.stored);
        flow.ledger.remaining   = remaining(entry.stored);
        PublishLocalLedger(db, flow.ledger);

        const auto retryLeve = [&]()
        {
            return flow.player.StartEvent(kStaticActorIdBase | 24241U, "commandRequest", 2U, 0U, fixtures::LuaNumberTail({ static_cast<std::int32_t>(targetId), 5 }));
        };
        const auto result = retryLeve();
        INFO(result.errorName);
        REQUIRE(result.succeeded);
        CHECK(Session(flow.app).currentEventOwner == 0U);
        CHECK(LocalQueryCount(db, kRetryLocalGuildleveAttemptSql) == (entry.charged ? 1U : 0U));
        CHECK(LocalQueryCount(db, kCloseOldLocalGuildleveCraftsSql) == (entry.charged ? 1U : 0U));
        CHECK(LocalQueryCount(db, kLocalAllowanceDebit) == (entry.charged ? 1U : 0U));
        const auto& rows = Session(flow.app).character->localGuildleves;
        REQUIRE(rows.size() == 1);
        REQUIRE(rows[0].attempt);
        if (entry.retried)
        {
            CHECK(rows[0].attempt->generation == oldGeneration + 1);
            CHECK(rows[0].attempt->state == State::Accepted);
            CHECK(rows[0].attempt->attemptsRemaining == maximum);
            CHECK(rows[0].attempt->variant == 4);
            CHECK(LastPropertyValue(result.clientSends, "work.guildleveId[11]") == 6U);
            CHECK(LastPropertyValue(result.clientSends, "work.guildleveDone[11]") == 0U);
            CHECK(LastPropertyValue(result.clientSends, "work.guildleveChecked[11]") == 0U);
        }
        else
        {
            CHECK(rows[0].attempt->generation == oldGeneration);
            CHECK(rows[0].attempt->state == entry.session);
            CHECK_FALSE(LastPropertyValue(result.clientSends, "work.guildleveId[11]").has_value());
        }
        if (entry.charged)
        {
            const auto closeOld = std::find_if(db.calls.begin(), db.calls.end(), [](const auto& call)
                                               {
                                                   return call.query == kCloseOldLocalGuildleveCraftsSql;
                                               });
            const auto reset    = std::find_if(db.calls.begin(), db.calls.end(), [](const auto& call)
                                               {
                                                return call.query == kRetryLocalGuildleveAttemptSql;
                                               });
            const auto spent    = std::find_if(db.calls.begin(), db.calls.end(), [](const auto& call)
                                               {
                                                return call.query == kLocalAllowanceDebit;
                                               });
            REQUIRE(closeOld != db.calls.end());
            REQUIRE(reset != db.calls.end());
            REQUIRE(spent != db.calls.end());
            CHECK(closeOld < reset);
            CHECK(ParamAs<std::uint64_t>(closeOld->params[3]) == oldGeneration);
            CHECK(ParamAs<std::uint64_t>(reset->params[0]) == oldGeneration + 1);
            CHECK(ParamAs<std::uint16_t>(spent->params[0]) == entry.balance - 1);
        }
        const auto refused = [&](const EventCallResult& call)
        {
            return std::any_of(call.clientSends.begin(), call.clientSends.end(), [&](const auto& packet)
                               {
                                   return std::search(packet.payload.begin(), packet.payload.end(), kRetryRefusal.begin(), kRetryRefusal.end()) != packet.payload.end();
                               });
        };
        CHECK(refused(result) == (!entry.retried && entry.balance != 0));

        // The session row is Accepted after a retry, so a duplicate request never charges again.
        const auto replay = retryLeve();
        REQUIRE(replay.succeeded);
        CHECK(LocalQueryCount(db, kRetryLocalGuildleveAttemptSql) == (entry.charged ? 1U : 0U));
        CHECK(LocalQueryCount(db, kLocalAllowanceDebit) == (entry.charged ? 1U : 0U));
    }
}

TEST_CASE("production Journal detail offers Retry allowance only for a Failed local Guildleve", "[map][lua][npc][database][local-publisher][npc-interaction]")
{
    using namespace bahamut::map;
    using bahamut::db::testing::Row;
    using State                      = CharacterLocalGuildleveAttempt::State;
    const auto              data     = bahamut::test::ProductionMapStaticData();
    constexpr std::uint32_t targetId = 120006U;
    constexpr const char*   read     = "SELECT allowance, last_boundary_utc FROM chara_guildleve_allowance WHERE character_id = ?";
    for (const State state : { State::Failed, State::Accepted })
    {
        INFO(static_cast<int>(state));
        LocalClassFlow flow(data, 34U, CharacterLocalGuildleve{ 3, targetId, false, false, CharacterLocalGuildleveAttempt{ 4, 9, state, state == State::Failed ? 0U : 1U } });
        auto&          db       = flow.backend.overrides;
        const auto     boundary = AdvanceGuildleveBoundary(static_cast<std::int64_t>(std::time(nullptr)), 0, ActiveMapSettings().guildleveResetUtcOffsetSeconds);
        REQUIRE(boundary);
        db.onSelect(read, { "allowance", "last_boundary_utc" }, { Row{ 6, boundary->lastBoundaryUtc } });
        const auto writes = [&]()
        {
            return std::count_if(db.calls.begin(), db.calls.end(), [](const auto& call)
                                 {
                                     return call.query.starts_with("UPDATE ") || call.query.starts_with("INSERT ") || call.query.starts_with("DELETE ");
                                 });
        };

        const auto result = flow.player.StartEvent(kStaticActorIdBase | 24211U, "commandRequest", 2U, 0U, fixtures::LuaNumberTail({ static_cast<std::int32_t>(targetId) }));
        INFO(result.errorName);
        REQUIRE(result.succeeded);
        CHECK(writes() == 0);
        const auto detail = std::find_if(result.clientSends.begin(), result.clientSends.end(), [](const auto& packet)
                                         {
                                             return std::search(packet.payload.begin(), packet.payload.end(), std::begin("qtdata"), std::end("qtdata") - 1) != packet.payload.end();
                                         });
        REQUIRE(detail != result.clientSends.end());
        const auto at = static_cast<std::size_t>(std::search(detail->payload.begin(), detail->payload.end(), std::begin("qtdata"), std::end("qtdata") - 1) - detail->payload.begin());
        // After the name and its terminator come the echoed id, then A1..A7 as a type byte and a big-endian value.
        CHECK(ReadBigEndianUInt32At(detail->payload, at + 8) == targetId);
        CHECK(ReadBigEndianUInt32At(detail->payload, at + 13) == 4U);
        CHECK(ReadBigEndianUInt32At(detail->payload, at + 43) == (state == State::Failed ? 6U : 0U));
    }
}

TEST_CASE("production journal detail shows local Guildleve progress", "[map][lua][npc][database][local-publisher][npc-interaction]")
{
    using namespace bahamut::map;
    const auto              data     = bahamut::test::ProductionMapStaticData();
    constexpr std::uint32_t targetId = 120006U;
    const auto              source   = std::find_if(data->localGuildleves.begin(), data->localGuildleves.end(), [](const auto& row)
                                                    {
                                         return row.guildleveId == targetId;
                                                    });
    REQUIRE(source != data->localGuildleves.end());
    const auto& variant = source->variants[3];
    REQUIRE(variant.numberOfAttempts >= 2);
    REQUIRE(variant.objectiveQuantity >= 2);
    const auto listed = LocalListedRecipes(*data, 34U, variant);
    REQUIRE_FALSE(listed.empty());
    const auto remaining = variant.numberOfAttempts - 1U;

    LocalClassFlow flow(data, 34U, CharacterLocalGuildleve{ 3, targetId, false, false, CharacterLocalGuildleveAttempt{ 4, 9, CharacterLocalGuildleveAttempt::State::Active, remaining } });
    flow.ledger.slot        = 3;
    flow.ledger.guildleveId = targetId;
    flow.ledger.variant     = 4;
    flow.ledger.generation  = 9;
    flow.ledger.state       = 1;
    flow.ledger.remaining   = remaining;
    flow.ledger.receipts.push_back(LocalSucceededReceiptRow(targetId, 4, 9, 1, listed[0]->id, "101", 1, 0.0));
    flow.ledger.appraisals.push_back(bahamut::db::testing::Row{ static_cast<std::int64_t>(targetId), 4, 9, 1, 0, static_cast<std::int64_t>(variant.rewardItemId), static_cast<std::int64_t>(variant.rewardQuantity), {} });
    PublishLocalLedger(flow.backend.overrides, flow.ledger);

    const auto result = flow.player.StartEvent(kStaticActorIdBase | 24211U, "commandRequest", 2U, 0U, fixtures::LuaNumberTail({ static_cast<std::int32_t>(targetId) }));
    INFO(result.errorName);
    REQUIRE(result.succeeded);
    const auto marker = [](const auto& packet)
    {
        return std::search(packet.payload.begin(), packet.payload.end(), std::begin("qtdata"), std::end("qtdata") - 1);
    };
    const auto detail = std::find_if(result.clientSends.begin(), result.clientSends.end(), [&](const auto& packet)
                                     {
                                         return marker(packet) != packet.payload.end();
                                     });
    REQUIRE(detail != result.clientSends.end());
    // After the name and its terminator come the echoed id, then A1..A7 as a type byte and a big-endian value.
    const auto at = static_cast<std::size_t>(marker(*detail) - detail->payload.begin());
    CHECK(ReadBigEndianUInt32At(detail->payload, at + 13) == 4U);
    CHECK(ReadBigEndianUInt32At(detail->payload, at + 23) == 1U);
    CHECK(ReadBigEndianUInt32At(detail->payload, at + 28) == remaining);
    CHECK(ReadBigEndianUInt32At(detail->payload, at + 33) == 1U);
    CHECK(ReadBigEndianUInt32At(detail->payload, at + 43) == 0U);
}

TEST_CASE("native local Guildleve acceptance refuses a ninth slot without writes", "[map][database][local-publisher][npc-interaction]")
{
    using namespace bahamut::map;
    using bahamut::db::testing::Row;
    const auto              data     = bahamut::test::ProductionMapStaticData();
    constexpr std::uint32_t targetId = 120006U;
    const auto              source   = std::find_if(data->localGuildleves.begin(), data->localGuildleves.end(), [](const auto& row)
                                                    {
                                         return row.guildleveId == targetId;
                                                    });
    REQUIRE(source != data->localGuildleves.end());
    std::vector<Row> held;
    for (const auto& entry : data->localGuildleves)
    {
        if (entry.recommendedClass == 1 || entry.guildleveId == targetId)
        {
            continue;
        }
        held.push_back(LocalAttemptRow(static_cast<std::uint16_t>(held.size()), entry.guildleveId, 1, 1, 0, entry.variants[0].numberOfAttempts));
        if (held.size() == 8)
        {
            break;
        }
    }
    REQUIRE(held.size() == 8);
    bahamut::db::testing::KeyedFakeDatabase database;
    ConfigureLocalPublisherDatabase(database, 7);
    const auto pack = static_cast<std::uint16_t>((34U << 8U) | source->variants[3].recommendedLevel);
    database.onSelect(std::string(kReadLocalGuildleveAttemptsSql), kLocalAttemptColumns, held);
    database.onSelect(std::string(kReadLocalPublisherOffersSql), kLocalOfferColumns, { Row{ static_cast<std::int64_t>(pack), 3, static_cast<std::int64_t>(targetId), 42 } });
    bahamut::db::testing::ScopedDatabaseInstall install(&database);
    const auto                                  refused = AcceptLocalGuildlevePublisherOffer(7, 1000455, pack, 4, targetId, 42, 0, false, data->localGuildleves);
    CHECK_FALSE(refused.applied);
    CHECK_FALSE(refused.charged);
    CHECK_FALSE(refused.saveResult.Succeeded());
    CHECK(LocalAcceptanceWrites(database) == 0);
    REQUIRE_FALSE(database.calls.empty());
    CHECK(database.calls.back().query == "ROLLBACK");
}

TEST_CASE("native local Guildleve retry charges only the exact Failed generation", "[map][database][local-publisher][npc-interaction]")
{
    using namespace bahamut::map;
    using bahamut::db::testing::ParamAs;
    const auto              data     = bahamut::test::ProductionMapStaticData();
    constexpr std::uint32_t targetId = 120006U;
    const auto              source   = std::find_if(data->localGuildleves.begin(), data->localGuildleves.end(), [](const auto& row)
                                                    {
                                         return row.guildleveId == targetId;
                                                    });
    REQUIRE(source != data->localGuildleves.end());
    const auto maximum = source->variants[3].numberOfAttempts;
    const auto now     = static_cast<std::int64_t>(std::time(nullptr));
    const auto offset  = ActiveMapSettings().guildleveResetUtcOffsetSeconds;
    const auto run     = [&](std::uint16_t balance, std::uint8_t state, std::uint64_t stored, std::uint8_t variant, std::uint64_t expected, std::uint8_t named, bahamut::db::testing::KeyedFakeDatabase& database)
    {
        ConfigureLocalPublisherDatabase(database, 7, balance);
        database.onSelect(std::string(kReadLocalGuildleveAttemptsSql), kLocalAttemptColumns, { LocalAttemptRow(3, targetId, variant, stored, state, state == 0 ? maximum : 0) });
        bahamut::db::testing::ScopedDatabaseInstall install(&database);
        return RetryLocalGuildleveAttempt(7, targetId, named, expected, data->localGuildleves, now, offset);
    };

    SECTION("the held Failed generation retries for one allowance")
    {
        bahamut::db::testing::KeyedFakeDatabase database;
        const auto                              retried = run(5, 3, 9, 4, 9, 4, database);
        CHECK(retried.applied);
        CHECK(retried.charged);
        CHECK(retried.allowance == 4);
        REQUIRE(retried.journal.attempt);
        CHECK(retried.journal.attempt->generation == 10);
        CHECK(LocalAcceptanceWrites(database) == 2);
    }
    SECTION("an empty allowance refuses and reports it")
    {
        bahamut::db::testing::KeyedFakeDatabase database;
        const auto                              retried = run(0, 3, 9, 4, 9, 4, database);
        CHECK_FALSE(retried.applied);
        CHECK(retried.noAllowance);
        CHECK(LocalAcceptanceWrites(database) == 0);
    }
    SECTION("a stale generation, another variant and the maximum generation refuse")
    {
        bahamut::db::testing::KeyedFakeDatabase staleDatabase;
        CHECK_FALSE(run(5, 3, 9, 4, 8, 4, staleDatabase).applied);
        CHECK(LocalAcceptanceWrites(staleDatabase) == 0);
        bahamut::db::testing::KeyedFakeDatabase variantDatabase;
        CHECK_FALSE(run(5, 3, 9, 4, 9, 3, variantDatabase).applied);
        CHECK(LocalAcceptanceWrites(variantDatabase) == 0);
        bahamut::db::testing::KeyedFakeDatabase overflowDatabase;
        const auto                              top = std::numeric_limits<std::uint64_t>::max();
        CHECK_FALSE(run(5, 3, top, 4, top, 4, overflowDatabase).applied);
        CHECK(LocalAcceptanceWrites(overflowDatabase) == 0);
    }
    SECTION("the next Accepted generation is a lost reply and returns uncharged")
    {
        bahamut::db::testing::KeyedFakeDatabase database;
        const auto                              healed = run(5, 0, 10, 4, 9, 4, database);
        CHECK(healed.applied);
        CHECK_FALSE(healed.charged);
        CHECK(LocalAcceptanceWrites(database) == 0);
    }
}

TEST_CASE("native local Guildleve acceptance debits one shared allowance once", "[map][database][local-publisher][npc-interaction]")
{
    using namespace bahamut::map;
    using bahamut::db::testing::ParamAs;
    using bahamut::db::testing::Row;
    const auto data = bahamut::test::ProductionMapStaticData();

    struct PublisherClass
    {
        std::uint32_t publisherId;
        std::uint32_t classId;
    };

    constexpr std::array                                                 publisherClasses = { PublisherClass{ 1000455U, 29U }, PublisherClass{ 1000456U, 30U }, PublisherClass{ 1001372U, 31U } };
    bahamut::db::testing::KeyedFakeDatabase                              database;
    const auto                                                           boundary = ConfigureLocalPublisherDatabase(database, 7);
    bahamut::db::testing::ScopedDatabaseInstall                          install(&database);
    std::vector<Row>                                                     held;
    std::vector<std::tuple<std::uint32_t, std::uint16_t, std::uint32_t>> accepted;
    std::uint16_t                                                        balance = 8;
    for (const auto& publisherClass : publisherClasses)
    {
        const auto* issuer = FindLocalGuildlevePublisher(publisherClass.publisherId);
        REQUIRE(issuer);
        const auto source = std::find_if(data->localGuildleves.begin(), data->localGuildleves.end(), [&](const auto& row)
                                         {
                                             return row.recommendedClass == publisherClass.classId && row.issuingLocation == issuer->issuingLocation;
                                         });
        REQUIRE(source != data->localGuildleves.end());
        const auto pack = static_cast<std::uint16_t>((publisherClass.classId << 8U) | source->variants[0].recommendedLevel);
        database.onSelect(kLocalAllowanceRead, { "allowance", "last_boundary_utc" }, { Row{ static_cast<std::int64_t>(balance), boundary } });
        database.onSelect(std::string(kReadLocalPublisherOffersSql), kLocalOfferColumns, { Row{ static_cast<std::int64_t>(pack), 0, static_cast<std::int64_t>(source->guildleveId), 42 } });
        database.onSelect(std::string(kReadLocalGuildleveAttemptsSql), kLocalAttemptColumns, held);
        const auto result = AcceptLocalGuildlevePublisherOffer(7, publisherClass.publisherId, pack, 1, source->guildleveId, 42, 0, false, data->localGuildleves);
        REQUIRE(result.applied);
        CHECK(result.charged);
        CHECK(result.allowance == balance - 1);
        REQUIRE(result.journal.attempt);
        CHECK(result.journal.slot == accepted.size());
        --balance;
        held.push_back(LocalAttemptRow(result.journal.slot, source->guildleveId, 1, result.journal.attempt->generation, 0, source->variants[0].numberOfAttempts));
        accepted.emplace_back(publisherClass.publisherId, pack, source->guildleveId);
    }
    std::vector<std::uint16_t> debits;
    for (const auto& call : database.calls)
    {
        if (call.query == kLocalAllowanceDebit)
        {
            debits.push_back(ParamAs<std::uint16_t>(call.params[0]));
        }
    }
    CHECK(debits == std::vector<std::uint16_t>{ 7, 6, 5 });

    // Replaying the first reply against the persisted commission is free.
    const auto& [publisherId, pack, guildleveId] = accepted.front();
    database.onSelect(kLocalAllowanceRead, { "allowance", "last_boundary_utc" }, { Row{ static_cast<std::int64_t>(balance), boundary } });
    database.onSelect(std::string(kReadLocalPublisherOffersSql), kLocalOfferColumns, { Row{ static_cast<std::int64_t>(pack), 0, static_cast<std::int64_t>(guildleveId), 42 } });
    database.onSelect(std::string(kReadLocalGuildleveAttemptsSql), kLocalAttemptColumns, held);
    const auto replay = AcceptLocalGuildlevePublisherOffer(7, publisherId, pack, 1, guildleveId, 42, 0, false, data->localGuildleves);
    REQUIRE(replay.applied);
    CHECK_FALSE(replay.charged);
    CHECK(replay.allowance == balance);
    CHECK(LocalQueryCount(database, kLocalAllowanceDebit) == 3);
    CHECK(LocalQueryCount(database, kInsertLocalGuildleveAttemptSql) == 3);
}

TEST_CASE("inert local Guildleve rows are refused with no writes", "[map][database][local-publisher][npc-interaction]")
{
    using namespace bahamut::map;
    const auto                                  data = bahamut::test::ProductionMapStaticData();
    bahamut::db::testing::KeyedFakeDatabase     database;
    bahamut::db::testing::ScopedDatabaseInstall install(&database);
    MapLuaRecipeEntry                           recipe;
    recipe.id             = 1;
    recipe.resultItemId   = 1;
    recipe.resultQuantity = 1;
    recipe.job            = "A";
    std::size_t inert     = 0;
    for (const auto& entry : data->localGuildleves)
    {
        if (entry.recommendedClass != 1)
        {
            continue;
        }
        ++inert;
        CAPTURE(entry.guildleveId);
        const auto pack = static_cast<std::uint16_t>((1U << 8U) | entry.variants[0].recommendedLevel);
        for (const auto publisherId : { 1000455U, 1000456U, 1001372U })
        {
            const auto accepted = AcceptLocalGuildlevePublisherOffer(7, publisherId, pack, 1, entry.guildleveId, 42, 0, false, data->localGuildleves);
            CHECK_FALSE(accepted.applied);
            CHECK_FALSE(accepted.charged);
            CHECK_FALSE(accepted.saveResult.Succeeded());
        }
        for (std::uint8_t variant = 1; variant <= 4; ++variant)
        {
            CHECK_FALSE(ReserveLocalGuildleveCraft(7, entry.guildleveId, variant, 1, recipe, "123", data->localGuildleves).applied);
        }
        const std::array single = { entry };
        const auto       offers = OpenLocalGuildlevePublisher(7, 1000455, 1, 50, single, static_cast<std::int64_t>(std::time(nullptr)), 0);
        CHECK_FALSE(offers.enabled);
        CHECK_FALSE(offers.visit.saveResult.Succeeded());
        CHECK(offers.packs.empty());
    }
    CHECK(inert > 0);
    CHECK(database.calls.empty());
}

TEST_CASE("local Guildleve post-catalog validation refuses incomplete startup", "[map][lua][guildleve][local-readiness][npc-interaction]")
{
    using namespace bahamut::map;
    auto entries = bahamut::test::ProductionMapStaticData()->localGuildleves;
    REQUIRE_FALSE(entries.empty());
    bahamut::lua::LuaHost host(std::filesystem::path("scripts"));
    REQUIRE(host.StartupSucceeded());
    sol::state_view state(host.RawState());
    std::string     operation;
    std::string     expectedError;
    SECTION("missing definition")
    {
        operation     = "bahamut.guildleve._byId[120005] = nil";
        expectedError = "missing local Guildleve definition for id 120005";
    }
    SECTION("missing recipe filter")
    {
        operation     = "bahamut.guildleve._byId[120005].filterRecipes = nil";
        expectedError = "local Guildleve requires its consumed recipe filter";
    }
    SECTION("wrong definition class")
    {
        operation     = "bahamut.guildleve._byId[120005].recommendedClass = 29";
        expectedError = "local Guildleve definition differs from its catalog class";
    }
    SECTION("missing catalog commission")
    {
        expectedError = "local Guildleve catalog identity differs";
        std::erase_if(entries, [](const auto& entry)
                      {
                          return entry.guildleveId == 120005;
                      });
    }
    SECTION("wrong catalog variant identity")
    {
        const auto entry = std::find_if(entries.begin(), entries.end(), [](const auto& row)
                                        {
                                            return row.guildleveId == 120005;
                                        });
        REQUIRE(entry != entries.end());
        entry->variants[3].variant = 3;
        expectedError              = "local Guildleve requires four variants";
    }
    REQUIRE(state.safe_script(operation, sol::script_pass_on_error).valid());
    auto construct = [&]()
    {
        LuaHostMapRuntime runtime(host, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, entries);
    };
    REQUIRE_THROWS_WITH(construct(), Catch::Matchers::ContainsSubstring(expectedError));
}

TEST_CASE("local Guildleve readiness revalidates the complete enabled set", "[map][lua][guildleve][local-readiness][npc-interaction]")
{
    using namespace bahamut::map;
    const auto& entries = bahamut::test::ProductionMapStaticData()->localGuildleves;
    REQUIRE_FALSE(entries.empty());
    // Class-1 rows are inert; every other row has a published definition.
    const auto            published = static_cast<std::size_t>(std::count_if(entries.begin(), entries.end(), [](const auto& entry)
                                                                             {
                                                                      return entry.recommendedClass != 1;
                                                                             }));
    bahamut::lua::LuaHost host(std::filesystem::path("scripts"));
    REQUIRE(host.StartupSucceeded());
    LuaHostMapRuntime runtime(host, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, entries);
    sol::state_view   state(host.RawState());
    REQUIRE(state.safe_script(R"lua(
        local validate = bahamut.guildleve.validateLocalDefinitions
        __localCompleteChecks = 0
        bahamut.guildleve.validateLocalDefinitions = function(requireComplete)
            assert(requireComplete == true)
            __localCompleteChecks = __localCompleteChecks + 1
            local ok, result = pcall(validate, requireComplete)
            __lastOk = ok
            if not ok then
                error(result)
            end

            return result
        end
    )lua",
                              sol::script_pass_on_error)
                .valid());
    CHECK(runtime.LocalGuildleveDefinitions().size() == published);
    CHECK(state["__localCompleteChecks"].get<int>() == 1);
    CHECK(state["__lastOk"].get<bool>());
    SECTION("definition removed after startup")
    {
        REQUIRE(state.safe_script("bahamut.guildleve._byId[120005] = nil", sol::script_pass_on_error).valid());
    }
    SECTION("filter removed after startup")
    {
        REQUIRE(state.safe_script("bahamut.guildleve._byId[120005].filterRecipes = nil", sol::script_pass_on_error).valid());
    }
    SECTION("catalog variant corrupted after startup")
    {
        REQUIRE(state.safe_script("bahamut.guildleve._localCatalog[120005].variants[4].variant = 3", sol::script_pass_on_error).valid());
    }
    CHECK(runtime.LocalGuildleveDefinitions().empty());
    CHECK(state["__localCompleteChecks"].get<int>() == 2);
    CHECK_FALSE(state["__lastOk"].get<bool>());
}

TEST_CASE("production Guildleve publisher binds original position and Boolean paid confirmation", "[map][lua][npc][database][npc-interaction]")
{
    using namespace bahamut::map;
    using bahamut::db::testing::ParamAs;
    using bahamut::db::testing::Row;
    constexpr const char*   read  = "SELECT allowance, last_boundary_utc FROM chara_guildleve_allowance WHERE character_id = ? FOR UPDATE";
    constexpr const char*   debit = "UPDATE chara_guildleve_allowance SET allowance = ? WHERE character_id = ?";
    constexpr std::uint64_t floor = 9007199254740992ULL;
    for (const std::int64_t state : { 0, 3 })
    {
        INFO(state);
        TestApplication app{ bahamut::test::ProductionMapStaticData() };
        const auto      publisher = PublicNpc(155U, "Gontrant");
        REQUIRE(publisher.actorClassId == 1000457);
        Login(app, MatureCharacter(publisher.zoneId, publisher.position));
        TestPlayer player(app, kSessionId);
        const auto characterId = Session(app).character->id;
        const auto boundary    = AdvanceGuildleveBoundary(static_cast<std::int64_t>(std::time(nullptr)), 0, 540 * 60);
        REQUIRE(boundary);
        bahamut::db::testing::KeyedFakeDatabase database;
        database.onSelect("SELECT id FROM chara WHERE id = ? FOR UPDATE", { "id" }, { Row{ static_cast<std::int64_t>(characterId) } });
        database.onSelect(read, { "allowance", "last_boundary_utc" });
        database.onUpdate("INSERT INTO chara_guildleve_allowance (character_id, allowance, last_boundary_utc) VALUES (?, ?, ?)", 1);
        const std::vector<std::string> columns = { "slot", "guildleve_id", "attempt_state", "attempt_count", "reward_gil", "reward_exp", "difficulty", "completion_time", "reward_claimed" };
        database.onSelect(std::string(kReadPublisherRegionalSql), columns, { Row{ 3, 12487, state, 1, 0, 0, 0, 0, 0 } });
        database.onSelect(std::string(kReadPublisherOffersSql), { "pack_id", "slot", "guildleve_id", "generation" });
        database.onSelect(std::string(kReadPublisherCycleSql), { "last_boundary_utc", "last_generation" }, { Row{ boundary->lastBoundaryUtc, floor } });
        database.onSelect(std::string(kReadPublisherHistorySql), { "guildleve_id" });
        database.onSelect(std::string(kReadFactionCreditsSql), { "faction_id", "credits" });
        database.onUpdate(std::string(kSavePublisherOfferSql), 1);
        database.onUpdate("UPDATE chara_guildleve_offer_cycle SET last_boundary_utc = ?, last_generation = ? WHERE character_id = ? AND publisher_id = ? AND category = 0", 1);
        database.onSelect(std::string(kReadPublisherTerminalSql), { "difficulty", "outcome", "reward_gil", "reward_exp", "claimed" });
        database.onUpdate(std::string(kSavePublisherTerminalSql), 1);
        database.onUpdate(std::string(kRetryPublisherRegionalSql), 1);
        database.onUpdate(debit, 1);
        bahamut::db::testing::ScopedDatabaseInstall install(&database);
        REQUIRE(HasCall(StartTalk(player, publisher.actorId), "eventTalkType"));
        const auto packs = Call(Reply(player, { 1 }), "eventTalkPack");
        REQUIRE(packs.size() == 2);
        CHECK(packs[0].numberValue == 201);
        CHECK(packs[1].numberValue == 207);
        const auto cards = Call(Reply(player, { 204 }), "eventTalkCard");
        REQUIRE(cards.size() == 8);
        // Pack 204 keeps its positions: every leve, the held 12487 included, shows.
        constexpr std::array<std::uint32_t, 8> shownCards{ 12481, 12482, 12483, 12484, 12485, 12486, 12487, 12488 };
        for (std::size_t slot = 0; slot < 8; ++slot)
        {
            if (shownCards[slot] != 0)
            {
                CHECK(cards[slot].numberValue == shownCards[slot]);
            }
            else
            {
                CHECK(cards[slot].type == MapLuaRuntimeActionArgumentType::Nil);
            }
        }
        const auto detail = Call(Reply(player, { 7 }), "eventTalkDetail");
        REQUIRE(detail.size() == 9);
        CHECK(detail[0].numberValue == 12487);
        CHECK(detail[1].numberValue == 3);
        CHECK(detail[2].numberValue == 1000001);
        CHECK(detail[3].numberValue == (state == 0 ? 0 : 8684)); // A Failed row is quoted again; a claim pays the held quote.
        CHECK(detail[4].numberValue == 10013004);
        CHECK(detail[5].numberValue == 1);
        CHECK(detail[6].numberValue == 10); // The sheet evaluation value.
        CHECK(detail[7].type == MapLuaRuntimeActionArgumentType::Boolean);
        CHECK_FALSE(detail[7].boolValue);
        CHECK(detail[8].type == MapLuaRuntimeActionArgumentType::Nil); // A value would quote a history bonus.
        const auto count = database.calls.size();
        REQUIRE(HasCall(Reply(player, { 1 }), "eventTalkCard"));
        CHECK(database.calls.size() == count); // Numeric one is not the client Boolean confirmation.
        REQUIRE(HasCall(Reply(player, { 7 }), "eventTalkDetail"));
        REQUIRE(HasCall(Reply(player), "eventTalkCard"));
        CHECK(database.calls.size() == count);
        const auto savedOffer = std::find_if(database.calls.rbegin(), database.calls.rend(), [](const auto& call)
                                             {
                                                 return call.query == std::string(kSavePublisherOfferSql) && call.params.size() == 8 &&
                                                        ParamAs<std::uint16_t>(call.params[2]) == 204 && ParamAs<std::uint8_t>(call.params[3]) == 6 &&
                                                        ParamAs<std::uint16_t>(call.params[4]) == 12487;
                                             });
        REQUIRE(savedOffer != database.calls.rend());
        const auto offerGeneration = ParamAs<std::uint64_t>(savedOffer->params[5]);
        CHECK(offerGeneration > floor);
        CHECK(ParamAs<std::uint64_t>(savedOffer->params[7]) == offerGeneration);
        database.onSelect(std::string(kReadPublisherOffersSql), { "pack_id", "slot", "guildleve_id", "generation" }, { Row{ 204, 6, 12487, offerGeneration } });
        database.onSelect(read, { "allowance", "last_boundary_utc" }, { Row{ 8, boundary->lastBoundaryUtc } });
        auto confirm = [&]()
        {
            std::vector<std::uint8_t> tail;
            fixtures::AppendLuaBoolean(tail, true);
            fixtures::AppendLuaEnd(tail);
            return player.UpdateEvent(0U, std::nullopt, tail);
        };
        REQUIRE(HasCall(Reply(player, { 7 }), "eventTalkDetail"));
        auto outcome = confirm();
        if (state == 3)
        {
            const auto retry = Call(outcome, "askRetryRegionalleve");
            REQUIRE(retry.size() == 2);
            CHECK(retry[0].numberValue == 12487);
            CHECK(retry[1].numberValue == 8);
            REQUIRE(HasCall(Reply(player, { 0 }), "eventTalkCard"));
            CHECK(database.calls.size() == count);
            REQUIRE(HasCall(Reply(player, { 7 }), "eventTalkDetail"));
            REQUIRE(HasCall(confirm(), "askRetryRegionalleve"));
            outcome = Reply(player, { 1 });
            REQUIRE(HasCall(outcome, "eventTalkAfterOffer"));
        }
        else
        {
            REQUIRE(HasCall(outcome, "eventHistoryleveExist"));
        }
        REQUIRE(outcome.succeeded);
        const auto& journal  = Session(app).character->regionalGuildleves;
        const auto  accepted = std::find_if(journal.begin(), journal.end(), [](const auto& row)
                                            {
                                               return row.guildleveId == 12487;
                                            });
        REQUIRE(accepted != journal.end());
        CHECK(accepted->slot == 3);
        CHECK_FALSE(accepted->abandoned);
        CHECK_FALSE(accepted->completed);
        CHECK(std::count_if(database.calls.begin(), database.calls.end(), [&](const auto& call)
                            {
                                return call.query == debit;
                            }) == (state == 3 ? 1 : 0));
        database.onSelect(std::string(kReadPublisherRegionalSql), columns, { Row{ 3, 12487, 0, state == 3 ? 2 : 1, 0, 0, 0, 0, 0 } });
        database.onSelect(read, { "allowance", "last_boundary_utc" }, { Row{ state == 3 ? 7 : 8, boundary->lastBoundaryUtc } });
        const auto shelf = Call(Reply(player), "eventTalkCard");
        REQUIRE(shelf.size() == 8);
        if (state == 3)
        {
            // A paid accept takes the card off the shelf, so picking it shows no detail.
            CHECK(shelf[6].numberValue == 0);
            const auto next = Reply(player, { 7 });
            CHECK_FALSE(HasCall(next, "eventTalkDetail"));
            REQUIRE(HasCall(next, "eventTalkCard"));
        }
        else
        {
            REQUIRE(HasCall(Reply(player, { 7 }), "eventTalkDetail"));
            REQUIRE(HasCall(confirm(), "eventHistoryleveExist"));
            REQUIRE(HasCall(Reply(player), "eventTalkCard"));
        }
        CHECK(std::count_if(database.calls.begin(), database.calls.end(), [&](const auto& call)
                            {
                                return call.query == debit;
                            }) == (state == 3 ? 1 : 0));
        REQUIRE(HasCall(Reply(player, { -1 }), "eventTalkPack"));
        REQUIRE(HasCall(Reply(player), "eventTalkType"));
        CheckClosed(app, Reply(player, { 0 }));
    }
}

TEST_CASE("production Journal Break removes only an unstarted or settled regional Guildleve", "[map][lua][npc][database][npc-interaction]")
{
    using namespace bahamut::map;
    using bahamut::db::testing::Row;
    using State = CharacterRegionalGuildleve::AttemptState;

    struct BreakCase
    {
        const char* name;
        State       state;
        bool        claimed;
        bool        director;
        bool        removed;
        std::size_t receipts;
    };

    constexpr std::array<BreakCase, 6> cases{ {
        { "Failed", State::Failed, false, false, true, 1 },
        { "Accepted", State::Accepted, false, false, true, 0 },
        { "claimed Completed", State::Completed, true, false, true, 1 },
        { "unclaimed Completed", State::Completed, false, false, false, 0 },
        { "Active", State::Active, false, false, false, 0 },
        { "Failed with its director", State::Failed, false, true, false, 0 },
    } };
    constexpr std::uint16_t            kGuildleve = 12487;
    constexpr std::string_view         kRefusal   = "The guildleve could not be abandoned.";
    for (const auto& entry : cases)
    {
        INFO(entry.name);
        TestApplication app{ bahamut::test::ProductionMapStaticData() };
        const auto      publisher = PublicNpc(155U, "Gontrant");
        Login(app, MatureCharacter(publisher.zoneId, publisher.position));
        TestPlayer                 player(app, kSessionId);
        const auto                 characterId = Session(app).character->id;
        CharacterRegionalGuildleve held;
        held.slot                                  = 3;
        held.guildleveId                           = kGuildleve;
        held.state                                 = entry.state;
        held.rewardClaimed                         = entry.claimed;
        Session(app).character->regionalGuildleves = { held };
        if (entry.director)
        {
            MapDirectorState director;
            director.guildleve.emplace();
            director.guildleve->guildleveId = kGuildleve;
            Session(app).directors.push_back(director);
        }

        bahamut::db::testing::KeyedFakeDatabase database;
        database.onSelect("SELECT id FROM chara WHERE id = ? FOR UPDATE", { "id" }, { Row{ static_cast<std::int64_t>(characterId) } });
        const std::vector<std::string> columns = { "slot", "guildleve_id", "attempt_state", "attempt_count", "reward_gil", "reward_exp", "difficulty", "completion_time", "reward_claimed" };
        database.onSelect(std::string(kReadPublisherRegionalSql), columns, { Row{ 3, static_cast<std::int64_t>(kGuildleve), static_cast<std::int64_t>(entry.state), 1, 0, 0, 0, 0, entry.claimed ? 1 : 0 } });
        database.onSelect(std::string(kReadPublisherTerminalSql), { "difficulty", "outcome", "reward_gil", "reward_exp", "claimed" });
        database.onUpdate(std::string(kSavePublisherTerminalSql), 1);
        database.onUpdate(std::string(kDeletePublisherRegionalSql), 1);
        bahamut::db::testing::ScopedDatabaseInstall install(&database);

        const auto clear = BuildRegionalGuildleveClearPacket(characterId, 3);
        REQUIRE(clear);
        const auto breakLeve = [&]()
        {
            return player.StartEvent(kStaticActorIdBase | 24241U, "commandRequest", 2U, 0U, fixtures::LuaNumberTail({ kGuildleve, 2 }));
        };
        const auto cleared = [&](const EventCallResult& result)
        {
            return std::count_if(result.clientSends.begin(), result.clientSends.end(), [&](const auto& packet)
                                 {
                                     return packet.payload == clear->payload;
                                 });
        };
        const auto refused = [&](const EventCallResult& result)
        {
            return std::any_of(result.clientSends.begin(), result.clientSends.end(), [&](const auto& packet)
                               {
                                   return std::search(packet.payload.begin(), packet.payload.end(), kRefusal.begin(), kRefusal.end()) != packet.payload.end();
                               });
        };
        const auto queries = [&](std::string_view fragment)
        {
            return std::count_if(database.calls.begin(), database.calls.end(), [&](const auto& call)
                                 {
                                     return call.query.find(fragment) != std::string::npos;
                                 });
        };

        const auto result = breakLeve();
        INFO(result.errorName);
        REQUIRE(result.succeeded);
        CHECK(Session(app).currentEventOwner == 0U);
        CHECK(queries(kDeletePublisherRegionalSql) == (entry.removed ? 1 : 0));
        CHECK(queries(kSavePublisherTerminalSql) == static_cast<std::ptrdiff_t>(entry.receipts));
        CHECK(Session(app).character->regionalGuildleves.empty() == entry.removed);
        CHECK(cleared(result) == (entry.removed ? 1 : 0));
        CHECK(refused(result) == !entry.removed);
        // Break never returns an allowance or faction credits.
        CHECK(queries("allowance") == 0);
        CHECK(queries("faction") == 0);

        if (entry.removed)
        {
            database.onSelect(std::string(kReadPublisherRegionalSql), columns);
        }
        const auto replay = breakLeve();
        REQUIRE(replay.succeeded);
        CHECK(queries(kDeletePublisherRegionalSql) == (entry.removed ? 1 : 0));
        CHECK(cleared(replay) == 0);
    }
}

TEST_CASE("production Journal Retry restarts only a Failed regional Guildleve for one allowance", "[map][lua][npc][database][npc-interaction]")
{
    using namespace bahamut::map;
    using bahamut::db::testing::ParamAs;
    using bahamut::db::testing::Row;
    using State                       = CharacterRegionalGuildleve::AttemptState;
    constexpr const char*      read   = "SELECT allowance, last_boundary_utc FROM chara_guildleve_allowance WHERE character_id = ? FOR UPDATE";
    constexpr const char*      debit  = "UPDATE chara_guildleve_allowance SET allowance = ? WHERE character_id = ?";
    constexpr std::uint16_t    kLeve  = 12487;
    constexpr std::string_view kRetry = "The guildleve could not be retried.";

    struct RetryCase
    {
        const char*  name;
        State        session;
        std::int64_t stored;
        std::int64_t storedAttempts;
        std::int64_t balance;
        std::uint8_t level;
        bool         director;
        bool         retried;
        bool         charged;
    };

    const std::array<RetryCase, 10> cases{ {
        { "Failed", State::Failed, 3, 2, 5, 50, false, true, true },
        { "Failed with no allowance", State::Failed, 3, 2, 0, 50, false, false, false },
        { "committed retry whose reply was lost", State::Failed, 0, 3, 5, 50, false, true, false },
        { "stored row is not the next attempt", State::Failed, 0, 5, 5, 50, false, false, false },
        { "Accepted", State::Accepted, 0, 2, 5, 50, false, false, false },
        { "Active", State::Active, 1, 2, 5, 50, false, false, false },
        { "unclaimed Completed", State::Completed, 2, 2, 5, 50, false, false, false },
        { "level above the gate", State::Failed, 3, 2, 5, 1, false, false, false },
        { "Failed with its director", State::Failed, 3, 2, 5, 50, true, false, false },
        { "stored row Active", State::Failed, 1, 2, 5, 50, false, false, false },
    } };
    for (const auto& entry : cases)
    {
        INFO(entry.name);
        TestApplication app{ bahamut::test::ProductionMapStaticData() };
        const auto      publisher = PublicNpc(155U, "Gontrant");
        Login(app, MatureCharacter(publisher.zoneId, publisher.position));
        TestPlayer player(app, kSessionId);
        const auto characterId = Session(app).character->id;
        const auto boundary    = AdvanceGuildleveBoundary(static_cast<std::int64_t>(std::time(nullptr)), 0, 540 * 60);
        REQUIRE(boundary);
        CharacterRegionalGuildleve held;
        held.slot                                         = 3;
        held.guildleveId                                  = kLeve;
        held.state                                        = entry.session;
        held.attemptCount                                 = 2;
        Session(app).character->regionalGuildleves        = { held };
        Session(app).character->parameters.mainSkillLevel = entry.level;
        if (entry.director)
        {
            MapDirectorState director;
            director.guildleve.emplace();
            director.guildleve->guildleveId = kLeve;
            Session(app).directors.push_back(director);
        }

        bahamut::db::testing::KeyedFakeDatabase database;
        database.onSelect("SELECT id FROM chara WHERE id = ? FOR UPDATE", { "id" }, { Row{ static_cast<std::int64_t>(characterId) } });
        database.onSelect(read, { "allowance", "last_boundary_utc" }, { Row{ entry.balance, boundary->lastBoundaryUtc } });
        database.onUpdate("UPDATE chara_guildleve_allowance SET allowance = ?, last_boundary_utc = ? WHERE character_id = ?", 1);
        const std::vector<std::string> columns = { "slot", "guildleve_id", "attempt_state", "attempt_count", "reward_gil", "reward_exp", "difficulty", "completion_time", "reward_claimed" };
        database.onSelect(std::string(kReadPublisherRegionalSql), columns, { Row{ 3, static_cast<std::int64_t>(kLeve), entry.stored, entry.storedAttempts, 700, 300, 0, 0, 0 } });
        database.onSelect(std::string(kReadPublisherTerminalSql), { "difficulty", "outcome", "reward_gil", "reward_exp", "claimed" });
        database.onUpdate(std::string(kSavePublisherTerminalSql), 1);
        database.onUpdate(std::string(kRetryPublisherRegionalSql), 1);
        database.onUpdate(debit, 1);
        bahamut::db::testing::ScopedDatabaseInstall install(&database);

        const auto queries = [&](std::string_view fragment)
        {
            return std::count_if(database.calls.begin(), database.calls.end(), [&](const auto& call)
                                 {
                                     return call.query == fragment;
                                 });
        };
        const auto retryLeve = [&]()
        {
            return player.StartEvent(kStaticActorIdBase | 24241U, "commandRequest", 2U, 0U, fixtures::LuaNumberTail({ kLeve, 4 }));
        };
        const auto refused = [&](const EventCallResult& result)
        {
            return std::any_of(result.clientSends.begin(), result.clientSends.end(), [&](const auto& packet)
                               {
                                   return std::search(packet.payload.begin(), packet.payload.end(), kRetry.begin(), kRetry.end()) != packet.payload.end();
                               });
        };

        const auto result = retryLeve();
        INFO(result.errorName);
        REQUIRE(result.succeeded);
        CHECK(Session(app).currentEventOwner == 0U);
        CHECK(queries(kRetryPublisherRegionalSql) == (entry.retried && entry.charged ? 1 : 0));
        CHECK(queries(debit) == (entry.charged ? 1 : 0));
        CHECK(queries("UPDATE chara_guildleve_offer_cycle SET last_boundary_utc = ?, last_generation = ? WHERE character_id = ? AND publisher_id = ? AND category = 0") == 0);
        CHECK(queries(std::string(kReadFactionCreditsSql)) == 0);
        const auto& rows = Session(app).character->regionalGuildleves;
        REQUIRE(rows.size() == 1);
        if (entry.retried)
        {
            CHECK(rows[0].state == State::Accepted);
            CHECK(rows[0].attemptCount == 3);
            CHECK(rows[0].rewardGil == (entry.charged ? 8684U : 700U)); // A charged retry quotes the placed leve again.
            CHECK(rows[0].historyBonus == 0);
            CHECK_FALSE(refused(result));
        }
        else
        {
            CHECK(rows[0].state == entry.session);
            CHECK(rows[0].attemptCount == 2);
            CHECK(refused(result) == (entry.balance != 0 || entry.stored != 3));
        }
        if (entry.charged)
        {
            const auto reset = std::find_if(database.calls.begin(), database.calls.end(), [](const auto& call)
                                            {
                                                return call.query == kRetryPublisherRegionalSql;
                                            });
            REQUIRE(reset != database.calls.end());
            CHECK(ParamAs<std::uint16_t>(reset->params[0]) == 3);
            const auto spent = std::find_if(database.calls.begin(), database.calls.end(), [&](const auto& call)
                                            {
                                                return call.query == debit;
                                            });
            REQUIRE(spent != database.calls.end());
            CHECK(ParamAs<std::uint16_t>(spent->params[0]) == entry.balance - 1);
        }

        // The session row is Accepted after a retry, so a duplicate request never charges again.
        const auto replay = retryLeve();
        REQUIRE(replay.succeeded);
        CHECK(queries(debit) == (entry.charged ? 1 : 0));
        CHECK(queries(kRetryPublisherRegionalSql) == (entry.retried && entry.charged ? 1 : 0));
    }
}

TEST_CASE("production Journal detail offers Retry allowance only for a Failed regional entry", "[map][lua][npc][database][npc-interaction]")
{
    using namespace bahamut::map;
    using bahamut::db::testing::Row;
    using State                = CharacterRegionalGuildleve::AttemptState;
    constexpr const char* read = "SELECT allowance, last_boundary_utc FROM chara_guildleve_allowance WHERE character_id = ?";
    for (const State state : { State::Failed, State::Accepted })
    {
        TestApplication app{ bahamut::test::ProductionMapStaticData() };
        const auto      publisher = PublicNpc(155U, "Gontrant");
        Login(app, MatureCharacter(publisher.zoneId, publisher.position));
        TestPlayer player(app, kSessionId);
        const auto boundary = AdvanceGuildleveBoundary(static_cast<std::int64_t>(std::time(nullptr)), 0, 540 * 60);
        REQUIRE(boundary);
        CharacterRegionalGuildleve held;
        held.slot                                  = 0;
        held.guildleveId                           = 12487;
        held.state                                 = state;
        Session(app).character->regionalGuildleves = { held };
        bahamut::db::testing::KeyedFakeDatabase database;
        database.onSelect(read, { "allowance", "last_boundary_utc" }, { Row{ 6, boundary->lastBoundaryUtc } });
        bahamut::db::testing::ScopedDatabaseInstall install(&database);

        std::vector<std::uint8_t> tail;
        bahamut::test::map_lua_runtime::AppendLuaStringParam(tail, "activegl");
        bahamut::test::map_lua_runtime::AppendLuaNumber(tail, 1);
        bahamut::test::map_lua_runtime::AppendLuaEnd(tail);
        const auto result = player.StartEvent(kStaticActorIdBase | 24212U, "commandRequest", 2U, 0U, tail);
        INFO(result.errorName);
        REQUIRE(result.succeeded);
        // A detail request reads the allowance and writes nothing.
        CHECK(database.calls.size() == (state == State::Failed ? 1U : 0U));
        const auto detail = std::find_if(result.clientSends.begin(), result.clientSends.end(), [](const auto& packet)
                                         {
                                             return std::search(packet.payload.begin(), packet.payload.end(), std::begin("activegl"), std::end("activegl") - 1) != packet.payload.end();
                                         });
        REQUIRE(detail != result.clientSends.end());
        const auto at = std::search(detail->payload.begin(), detail->payload.end(), std::begin("activegl"), std::end("activegl") - 1) - detail->payload.begin();
        // After the name and its terminator come the echoed index and A1, each a type byte and a big-endian value.
        CHECK(ReadBigEndianUInt32At(detail->payload, static_cast<std::size_t>(at) + 15) == (state == State::Failed ? 6U : 0U));
    }
}

namespace
{

constexpr std::uint32_t kShopItem = 3920016U;
constexpr std::uint32_t kGil      = 1000001U;
constexpr std::uint32_t kSeal     = 1000201U;

// Forwards every statement to the connector and records the write order.
// Faults are armed only after login so seeding stays normal.
class ShopPurchaseDatabase final : public bahamut::db::Database
{
public:
    explicit ShopPurchaseDatabase(bahamut::db::Database& production)
    : production_(production)
    {
    }

    std::atomic<bool>     lostAck{ false }, readUnavailable{ false };
    std::atomic<unsigned> writes{ 0 };
    std::string           failOnce;

    std::vector<std::string> Statements()
    {
        std::lock_guard lock(mutex_);
        return statements_;
    }

    std::unique_ptr<bahamut::db::ResultSet> Execute(const std::string&                          sql,
                                                    const std::vector<bahamut::db::BoundValue>& params) override
    {
        {
            std::lock_guard lock(mutex_);
            statements_.push_back(sql);
            if (!failOnce.empty() && sql == failOnce)
            {
                failOnce.clear();
                bahamut::db::detail::SetLastErrorNumber(1);
                return nullptr;
            }
        }
        if (sql == kLockCharacterRowSql && readUnavailable)
        {
            bahamut::db::detail::SetLastErrorNumber(2013);
            return nullptr;
        }
        if (sql.starts_with("UPDATE ") || sql.starts_with("DELETE ") || sql.starts_with("INSERT "))
        {
            ++writes;
        }
        auto actual = production_.Execute(sql, params);
        if (sql == "COMMIT" && actual && lostAck.exchange(false))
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
    bahamut::db::Database&   production_;
    std::mutex               mutex_;
    std::vector<std::string> statements_;
};

std::uint64_t CurrencyBalance(const CharacterCore& core, std::uint32_t currency)
{
    const auto* package = FindCharacterItemPackage(core, kCharacterItemPackageCurrencyCrystals);
    REQUIRE(package);
    std::uint64_t value = 0;
    for (const auto& item : package->items)
    {
        if (item.itemId == currency && item.quality == 1)
        {
            value += item.quantity;
        }
    }
    return value;
}

std::uint64_t NormalCount(const CharacterCore& core, std::uint32_t itemId)
{
    const auto* package = FindCharacterItemPackage(core, kCharacterItemPackageNormal);
    REQUIRE(package);
    std::uint64_t value = 0;
    for (const auto& item : package->items)
    {
        if (item.itemId == itemId)
        {
            value += item.quantity;
        }
    }
    return value;
}

void CheckShopState(TestApplication& app, std::uint32_t currency, std::uint64_t balance, std::uint64_t items)
{
    CHECK(CurrencyBalance(*Session(app).character, currency) == balance);
    CHECK(NormalCount(*Session(app).character, kShopItem) == items);
    const auto loaded = LoadCharacterCore(kSessionId);
    REQUIRE(loaded.Succeeded());
    CHECK(CurrencyBalance(*loaded.character, currency) == balance);
    CHECK(NormalCount(*loaded.character, kShopItem) == items);
}

// One coupled transaction: the debit precedes the item insert and no COMMIT
// separates them.
void CheckOneTransaction(const std::vector<std::string>& statements)
{
    const auto debit  = std::find_if(statements.begin(), statements.end(), [](const auto& sql)
                                     {
                                        return sql == kUpdateServerItemQuantitySql || sql == kDeleteCharacterInventoryItemSql;
                                     });
    const auto insert = std::find(statements.begin(), statements.end(), std::string(kInsertServerItemSql));
    REQUIRE(debit != statements.end());
    REQUIRE(insert != statements.end());
    CHECK(debit < insert);
    CHECK(std::find(debit, insert, std::string("COMMIT")) == insert);
    CHECK(std::count(statements.begin(), statements.end(), std::string("COMMIT")) == 1);
}

constexpr std::uint32_t kWeatheredHora = 4020001U;
constexpr std::uint32_t kBronzeJavelin = 3910301U;

// Inventory record layout: item id at 0x0C, the four tag bytes at 0x20.
constexpr std::size_t kRecordItemIdOffset = 0x0CU;
constexpr std::size_t kRecordTagsOffset   = 0x20U;

bool IsInventoryListOpcode(std::uint16_t opcode)
{
    using bahamut::protocol::MapServerOpcode;
    return opcode == static_cast<std::uint16_t>(MapServerOpcode::InventoryListX01) ||
           opcode == static_cast<std::uint16_t>(MapServerOpcode::InventoryListX08) ||
           opcode == static_cast<std::uint16_t>(MapServerOpcode::InventoryListX16) ||
           opcode == static_cast<std::uint16_t>(MapServerOpcode::InventoryListX32) ||
           opcode == static_cast<std::uint16_t>(MapServerOpcode::InventoryListX64);
}

std::optional<std::vector<std::uint8_t>> InventoryRecordInPayload(
    const std::vector<std::uint8_t>& payload,
    std::uint32_t                    itemId)
{
    constexpr std::size_t kSize = bahamut::protocol::map::kInventoryItemRecordSize;
    for (std::size_t offset = 0; offset + kSize <= payload.size(); offset += kSize)
    {
        const std::size_t   at   = offset + kRecordItemIdOffset;
        const std::uint32_t read = static_cast<std::uint32_t>(payload[at]) |
                                   (static_cast<std::uint32_t>(payload[at + 1U]) << 8U) |
                                   (static_cast<std::uint32_t>(payload[at + 2U]) << 16U) |
                                   (static_cast<std::uint32_t>(payload[at + 3U]) << 24U);
        if (read == itemId)
        {
            return std::vector<std::uint8_t>(payload.begin() + static_cast<std::ptrdiff_t>(offset), payload.begin() + static_cast<std::ptrdiff_t>(offset + kSize));
        }
    }
    return std::nullopt;
}

std::optional<std::vector<std::uint8_t>> InventoryRecord(
    const std::vector<bahamut::test::ClientSendView>& sends,
    std::uint32_t                                     itemId)
{
    for (const auto& send : sends)
    {
        if (IsInventoryListOpcode(send.opcode))
        {
            if (auto record = InventoryRecordInPayload(send.payload, itemId))
            {
                return record;
            }
        }
    }
    return std::nullopt;
}

std::optional<std::vector<std::uint8_t>> InventoryRecord(
    const std::vector<bahamut::protocol::SubPacket>& packets,
    std::uint32_t                                    itemId)
{
    for (const auto& packet : packets)
    {
        const auto opcode = packet.GameOpcode();
        if (opcode.has_value() && IsInventoryListOpcode(*opcode))
        {
            if (auto record = InventoryRecordInPayload(packet.payload, itemId))
            {
                return record;
            }
        }
    }
    return std::nullopt;
}

// The packets a fresh request or login would send for the Normal package.
std::vector<bahamut::protocol::SubPacket> NormalPackagePackets(const CharacterCore& core)
{
    const auto* package = FindCharacterItemPackage(core, kCharacterItemPackageNormal);
    REQUIRE(package);
    auto plan = BuildFullItemPackagePlan(kSessionId, *package);
    REQUIRE(plan.Succeeded());
    std::vector<bahamut::protocol::SubPacket> packets;
    for (auto& entry : plan.entries)
    {
        if (entry.HasPacket())
        {
            packets.push_back(std::move(*entry.packet));
        }
    }
    return packets;
}

CharacterCore ShopSeed(std::uint32_t gil, std::uint32_t seals = 0U, bool full = false)
{
    const auto actor = PublicNpc(150U, "Gerraldieux");
    auto       core  = MatureCharacter(150U, actor.position);
    AddGil(core, gil);
    if (seals != 0U)
    {
        auto* currency = FindCharacterItemPackage(core, kCharacterItemPackageCurrencyCrystals);
        REQUIRE(currency);
        currency->items.push_back(fixtures::MakeInventoryItem(0U, kSeal, seals));
    }
    if (full)
    {
        auto* normal = FindCharacterItemPackage(core, kCharacterItemPackageNormal);
        REQUIRE(normal);
        const auto capacity = GetCharacterItemPackageCapacity(kCharacterItemPackageNormal);
        REQUIRE(capacity);
        while (normal->items.size() < *capacity)
        {
            auto filler      = fixtures::MakeInventoryItem(0U, 8090608U, 1U);
            filler.modifiers = CharacterItemModifiers{ .durability = 500U };
            normal->items.push_back(filler);
        }
    }
    return core;
}

void OpenGerraldieuxBuy(TestPlayer& player)
{
    const auto actor = PublicNpc(150U, "Gerraldieux");
    REQUIRE(HasCall(StartTalk(player, actor.actorId), "welcomeTalk"));
    REQUIRE(HasCall(Reply(player), "selectMode"));
    REQUIRE(HasCall(Reply(player, { 1 }), "openShopBuy"));
    REQUIRE(HasCall(Reply(player), "selectShopBuy"));
}

} // namespace

TEST_CASE("production gil shop purchase settles debit and item as one transaction", "[map][lua][npc][inventory][shop][database][npc-interaction]")
{
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    Login(app, ShopSeed(100U));
    TestPlayer player(app, kSessionId);
    OpenGerraldieuxBuy(player);
    ShopPurchaseDatabase backend(bahamut::db::GetDatabase());
    EventCallResult      bought;
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        bought = Reply(player, { 1, 2 });
    }
    REQUIRE(HasCall(bought, "selectShopBuy"));
    CHECK(bahamut::test::HasGameMessage(bought.clientSends, 25061));
    CHECK(RepairOpcodeCount(bought, bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 1);
    CheckOneTransaction(backend.Statements());
    CheckShopState(app, kGil, 96U, 2U);
    CHECK(Session(app).airshipInventoryStatus == AirshipInventoryStatus::Current);
}

TEST_CASE("production Kerrich Exclusive purchase carries tag 3 in the first record and rerequest and reload", "[map][lua][npc][inventory][shop][database][npc-interaction]")
{
    const auto      actor = PublicNpc(230U, "Kerrich");
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    auto            character = MatureCharacter(230U, actor.position);
    AddGil(character, 2000U);
    Login(app, std::move(character));
    TestPlayer player(app, kSessionId);
    REQUIRE(HasCall(StartTalk(player, actor.actorId), "welcomeTalk"));
    REQUIRE(HasCall(Reply(player), "selectMode"));
    REQUIRE(HasCall(Reply(player, { 1 }), "openShopBuy"));
    REQUIRE(HasCall(Reply(player), "selectShopBuy"));

    // Row 1 is the Rare and Exclusive Weathered Hora.
    const auto bought = Reply(player, { 1, 1 });
    REQUIRE(HasCall(bought, "selectShopBuy"));
    REQUIRE(ItemCount(app, kWeatheredHora) == 1U);

    const auto first = InventoryRecord(bought.clientSends, kWeatheredHora);
    REQUIRE(first.has_value());
    CHECK((*first)[kRecordTagsOffset] == bahamut::protocol::map::kInventoryItemTagNone);
    CHECK((*first)[kRecordTagsOffset + 1U] == bahamut::protocol::map::kInventoryItemTagExclusive);

    const auto rerequested = InventoryRecord(RequestRepairPackage(app).clientSends, kWeatheredHora);
    REQUIRE(rerequested.has_value());
    CHECK((*rerequested)[kRecordTagsOffset + 1U] == bahamut::protocol::map::kInventoryItemTagExclusive);

    const auto loaded = LoadCharacterCore(kSessionId);
    REQUIRE(loaded.Succeeded());
    const auto reloaded = InventoryRecord(NormalPackagePackets(*loaded.character), kWeatheredHora);
    REQUIRE(reloaded.has_value());
    CHECK((*reloaded)[kRecordTagsOffset + 1U] == bahamut::protocol::map::kInventoryItemTagExclusive);

    // Control: the Bronze Javelin (row 7) is not Exclusive and stays untagged,
    // while the Hora keeps tag 3 in the same refreshed list.
    const auto control = Reply(player, { 7, 1 });
    REQUIRE(HasCall(control, "selectShopBuy"));
    REQUIRE(ItemCount(app, kBronzeJavelin) == 1U);
    const auto javelin = InventoryRecord(control.clientSends, kBronzeJavelin);
    const auto hora    = InventoryRecord(control.clientSends, kWeatheredHora);
    REQUIRE(javelin.has_value());
    REQUIRE(hora.has_value());
    CHECK((*javelin)[kRecordTagsOffset + 1U] == bahamut::protocol::map::kInventoryItemTagNone);
    CHECK((*hora)[kRecordTagsOffset + 1U] == bahamut::protocol::map::kInventoryItemTagExclusive);
}

TEST_CASE("native seal shop purchase settles debit and item as one transaction", "[map][npc][inventory][shop][database][npc-interaction]")
{
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    Login(app, ShopSeed(0U, 5000U));
    ShopPurchaseDatabase backend(bahamut::db::GetDatabase());
    EventRuntimeResult   purchased;
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        purchased = app.Runtime().Inventory().ItemPackagePurchaseItem(kSessionId, kSessionId, kCharacterItemPackageNormal, kShopItem, 1U, 1U, kSeal, 1000U);
    }
    REQUIRE(purchased.Succeeded());
    CheckOneTransaction(backend.Statements());
    CheckShopState(app, kSeal, 4000U, 1U);

    // A short seal balance refuses before any write.
    const auto writes = backend.writes.load();
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        CHECK_FALSE(app.Runtime().Inventory().ItemPackagePurchaseItem(kSessionId, kSessionId, kCharacterItemPackageNormal, kShopItem, 1U, 1U, kSeal, 5000U).Succeeded());
    }
    CHECK(backend.writes.load() == writes);
    CheckShopState(app, kSeal, 4000U, 1U);
}

TEST_CASE("production gil shop purchase into a full inventory keeps the currency", "[map][lua][npc][inventory][shop][database][npc-interaction]")
{
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    Login(app, ShopSeed(100U, 0U, true));
    TestPlayer player(app, kSessionId);
    OpenGerraldieuxBuy(player);
    ShopPurchaseDatabase backend(bahamut::db::GetDatabase());
    EventCallResult      refused;
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        refused = Reply(player, { 1, 2 });
        CHECK_FALSE(app.Runtime().Inventory().ItemPackagePurchaseItem(kSessionId, kSessionId, kCharacterItemPackageNormal, kShopItem, 2U, 1U, kGil, 4U).Succeeded());
    }
    REQUIRE(HasCall(refused, "selectShopBuy"));
    CHECK(bahamut::test::HasGameMessage(refused.clientSends, 60022));
    CHECK_FALSE(bahamut::test::HasGameMessage(refused.clientSends, 25061));
    CHECK(backend.writes.load() == 0U);
    CheckShopState(app, kGil, 100U, 0U);
}

TEST_CASE("production gil shop purchase rollback between coupled writes keeps the old state", "[map][lua][npc][inventory][shop][database][npc-interaction]")
{
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    Login(app, ShopSeed(100U));
    TestPlayer player(app, kSessionId);
    OpenGerraldieuxBuy(player);
    ShopPurchaseDatabase backend(bahamut::db::GetDatabase());
    backend.failOnce = std::string(kInsertServerItemSql);
    EventCallResult failed;
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        failed = Reply(player, { 1, 2 });
    }
    CHECK(backend.failOnce.empty());
    CHECK_FALSE(bahamut::test::HasGameMessage(failed.clientSends, 25061));
    CHECK(RepairOpcodeCount(failed, bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 0);
    CheckShopState(app, kGil, 100U, 0U);
    CHECK(Session(app).airshipInventoryStatus == AirshipInventoryStatus::Current);
}

TEST_CASE("production gil shop purchase reports a lost save reply as unknown until fenced resync", "[map][lua][npc][inventory][shop][database][npc-interaction]")
{
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    Login(app, ShopSeed(100U));
    TestPlayer player(app, kSessionId);
    OpenGerraldieuxBuy(player);
    ShopPurchaseDatabase backend(bahamut::db::GetDatabase());
    backend.lostAck = true;
    bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
    const auto                                  uncertain = Reply(player, { 1, 2 });
    CHECK_FALSE(backend.lostAck);
    CHECK_FALSE(bahamut::test::HasGameMessage(uncertain.clientSends, 25061));
    CHECK(RepairOpcodeCount(uncertain, bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 0);
    // Live state keeps the old rows while the saved rows hold the save.
    CHECK(CurrencyBalance(*Session(app).character, kGil) == 100U);
    CHECK(NormalCount(*Session(app).character, kShopItem) == 0U);
    CHECK(Session(app).airshipInventoryStatus == AirshipInventoryStatus::CacheResyncRequired);
    // The unknown purchase reserves the id its saved row may hold.
    const auto saved = LoadCharacterCore(kSessionId);
    REQUIRE(saved.Succeeded());
    const auto* savedNormal = FindCharacterItemPackage(*saved.character, kCharacterItemPackageNormal);
    REQUIRE(savedNormal);
    const auto purchased = std::ranges::find(savedNormal->items, kShopItem, &CharacterInventoryItem::itemId);
    REQUIRE(purchased != savedNormal->items.end());
    CHECK(Session(app).character->nextGeneratedServerItemIdFloor > purchased->serverItemId);
    const auto writes = backend.writes.load();
    CHECK_FALSE(app.Runtime().Inventory().ItemPackagePurchaseItem(kSessionId, kSessionId, kCharacterItemPackageNormal, kShopItem, 2U, 1U, kGil, 4U).Succeeded());
    CHECK_FALSE(app.Runtime().Inventory().ItemPackageAddItem(kSessionId, kSessionId, 99, kGil, 7, 1).Succeeded());
    CHECK(backend.writes.load() == writes);
    // The scheduled retry keeps the hold while the database is unreachable
    // and releases it on the first update after the database returns.
    backend.readUnavailable = true;
    app.Runtime().TickInventoryReload();
    CHECK(Session(app).airshipInventoryStatus == AirshipInventoryStatus::CacheResyncRequired);
    backend.readUnavailable = false;
    app.Runtime().TickInventoryReload();
    REQUIRE(Session(app).airshipInventoryStatus == AirshipInventoryStatus::Current);
    CheckShopState(app, kGil, 96U, 2U);
}

namespace
{

constexpr std::uint32_t kKeepersHymn = 3020410U;

CharacterCore HymnSeed(std::uint32_t hymns)
{
    auto core                = MatureCharacter(175U, PublicNpc(175U, "Moruith").position);
    core.attributeAllocation = { 2U, 3U, 0U, 4U, 0U, 1U };
    if (hymns != 0U)
    {
        auto* normal = FindCharacterItemPackage(core, kCharacterItemPackageNormal);
        REQUIRE(normal);
        normal->items.push_back(fixtures::MakeInventoryItem(0U, kKeepersHymn, hymns));
    }
    return core;
}

void OpenMoruithMenu(TestPlayer& player)
{
    REQUIRE(HasCall(StartTalk(player, PublicNpc(175U, "Moruith").actorId), "welcomeTalk"));
    REQUIRE(HasCall(Reply(player), "selectMode"));
}

CharacterAttributeAllocation SavedAllocation(bahamut::ClassId classId)
{
    const auto loaded = LoadCharacterAttributeAllocation(kSessionId, classId);
    REQUIRE(loaded.Succeeded());
    return loaded.allocation;
}

} // namespace

TEST_CASE("guild shop undo spends one Keeper's Hymn and clears only the current class", "[map][lua][npc][inventory][shop][database][npc-interaction]")
{
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    Login(app, HymnSeed(2U));
    const CharacterAttributeAllocation other{ 0U, 0U, 0U, 0U, 5U, 0U };
    REQUIRE(SaveCharacterAttributeAllocation(kSessionId, bahamut::ClassId::Cnj, other).Succeeded());
    const auto spent = Session(app).character->parameters;
    TestPlayer player(app, kSessionId);
    OpenMoruithMenu(player);
    ShopPurchaseDatabase backend(bahamut::db::GetDatabase());
    EventCallResult      undone;
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        undone = Reply(player, { 3 });
    }
    REQUIRE(HasCall(undone, "selectMode"));
    const auto statements = backend.Statements();
    CHECK(std::count(statements.begin(), statements.end(), std::string("COMMIT")) == 1);
    CHECK(RepairOpcodeCount(undone, bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 1);

    const auto& character = *Session(app).character;
    CHECK(character.attributeAllocation.AllZero());
    CHECK(character.parameters.strength == spent.strength - 2U);
    CHECK(character.parameters.vitality == spent.vitality - 3U);
    CHECK(character.parameters.intelligence == spent.intelligence - 4U);
    CHECK(character.parameters.hpMax < spent.hpMax);
    CHECK(character.parameters.hp <= character.parameters.hpMax);
    CHECK(character.parameters.mp <= character.parameters.mpMax);
    CHECK(NormalCount(character, kKeepersHymn) == 1U);
    CHECK(SavedAllocation(bahamut::ClassId::Thm).AllZero());
    CHECK(SavedAllocation(bahamut::ClassId::Cnj).mind == 5U);
    const auto saved = LoadCharacterCore(kSessionId);
    REQUIRE(saved.Succeeded());
    CHECK(NormalCount(*saved.character, kKeepersHymn) == 1U);

    // With nothing left to undo the second Hymn stays.
    REQUIRE(HasCall(Reply(player, { 3 }), "selectMode"));
    CHECK(NormalCount(*Session(app).character, kKeepersHymn) == 1U);
}

TEST_CASE("guild shop undo without a Keeper's Hymn changes nothing and keeps the menu", "[map][lua][npc][inventory][shop][database][npc-interaction]")
{
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    Login(app, HymnSeed(0U));
    TestPlayer player(app, kSessionId);
    OpenMoruithMenu(player);
    ShopPurchaseDatabase backend(bahamut::db::GetDatabase());
    EventCallResult      refused;
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        refused = Reply(player, { 3 });
    }
    REQUIRE(HasCall(refused, "selectMode"));
    CHECK(backend.writes.load() == 0U);
    CHECK(Session(app).character->attributeAllocation.intelligence == 4U);
    CHECK(SavedAllocation(bahamut::ClassId::Thm).intelligence == 4U);
}

TEST_CASE("guild shop undo rolls back the Keeper's Hymn when the allocation save fails", "[map][lua][npc][inventory][shop][database][npc-interaction]")
{
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    Login(app, HymnSeed(1U));
    TestPlayer player(app, kSessionId);
    OpenMoruithMenu(player);
    ShopPurchaseDatabase backend(bahamut::db::GetDatabase());
    backend.failOnce = std::string(kDeleteCharacterAttributeAllocationSql);
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        static_cast<void>(Reply(player, { 3 }));
    }
    CHECK(backend.failOnce.empty());
    CHECK(Session(app).character->attributeAllocation.intelligence == 4U);
    CHECK(NormalCount(*Session(app).character, kKeepersHymn) == 1U);
    CHECK(SavedAllocation(bahamut::ClassId::Thm).intelligence == 4U);
    const auto saved = LoadCharacterCore(kSessionId);
    REQUIRE(saved.Succeeded());
    CHECK(NormalCount(*saved.character, kKeepersHymn) == 1U);
}

TEST_CASE("guild shop undo with a lost save reply recovers the cleared allocation", "[map][lua][npc][inventory][shop][database][npc-interaction]")
{
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    Login(app, HymnSeed(1U));
    TestPlayer player(app, kSessionId);
    OpenMoruithMenu(player);
    ShopPurchaseDatabase backend(bahamut::db::GetDatabase());
    backend.lostAck = true;
    bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
    static_cast<void>(Reply(player, { 3 }));
    CHECK_FALSE(backend.lostAck);
    CHECK(Session(app).character->attributeAllocation.intelligence == 4U);
    REQUIRE(Session(app).airshipInventoryStatus == AirshipInventoryStatus::CacheResyncRequired);
    app.Runtime().TickInventoryReload();
    REQUIRE(Session(app).airshipInventoryStatus == AirshipInventoryStatus::Current);
    CHECK(Session(app).character->attributeAllocation.AllZero());
    CHECK(NormalCount(*Session(app).character, kKeepersHymn) == 0U);
}
