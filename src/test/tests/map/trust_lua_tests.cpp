#include <catch2/catch_test_macros.hpp>

#include "harness/require.h"
#include "lua/lua_handle_resolver.h"
#include "lua/lua_player_bindings.h"
#include "map_lua_runtime_tests_common.h"

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace
{

using bahamut::lua::LuaCallbackActorLookupEntry;
using bahamut::lua::LuaHandleValue;
using bahamut::map::MapLuaDispatchContext;
using bahamut::map::MapLuaHandleResolver;
using bahamut::map::MapLuaRuntimeAction;
using bahamut::map::MapLuaRuntimeActionKind;
using bahamut::map::MapLuaStaticActorEntry;
using bahamut::map::MapSession;
using bahamut::map::MapSessionContainer;

constexpr std::uint32_t kLeaderId = 0x100;

[[nodiscard]] LuaHandleValue GearList(const std::vector<double>& itemIds)
{
    std::map<std::int64_t, LuaHandleValue> indexed;
    std::int64_t                           position = 1;
    for (const double itemId : itemIds)
    {
        indexed.emplace(position++, LuaHandleValue(itemId));
    }
    return LuaHandleValue::Table({}, std::move(indexed));
}

[[nodiscard]] std::map<std::string, LuaHandleValue> SpecFields(const std::vector<double>& gear = {})
{
    return { { "account", "trust_personas" },
             { "name", "Cid" },
             { "classId", 3.0 },
             { "jobId", 0.0 },
             { "level", 20.0 },
             { "gear", GearList(gear) } };
}

// A leader with a trust container; the resolver sees trusts as the trusts the
// runtime would hold. Not movable: the resolver's context points into it.
struct TrustLuaFixture
{
    MapSession                               leader = bahamut::test::map_lua_runtime::MakeSession();
    MapSessionContainer                      sessions;
    std::vector<MapLuaStaticActorEntry>      actors;
    std::vector<LuaCallbackActorLookupEntry> players;
    std::unique_ptr<MapLuaHandleResolver>    resolver;

    std::uint32_t AddTrust(std::uint64_t spawnedAtMillis = 0)
    {
        const std::optional<std::uint32_t> trustId = sessions.AllocateClientlessSessionId(kLeaderId);
        REQUIRE(trustId.has_value());
        bahamut::map::CharacterCore character;
        character.name          = "Trust" + std::to_string(*trustId);
        MapSession* const trust = sessions.AddClientlessSession(*trustId, character, kLeaderId);
        REQUIRE(trust != nullptr);
        trust->clientlessSpawnedAtMillis = spawnedAtMillis;
        LuaCallbackActorLookupEntry entry;
        entry.actorId        = *trustId;
        entry.name           = character.name;
        entry.sourceIdentity = 1;
        players.push_back(entry);
        return *trustId;
    }

    // Builds the resolver once the trusts exist; a new dispatch builds a new one.
    MapLuaHandleResolver& Build()
    {
        MapLuaDispatchContext context{ leader, leader.zoneId, 1, 0, std::span<const MapLuaStaticActorEntry>(actors), std::span<const MapLuaStaticActorEntry>(actors), players, {}, std::nullopt };
        context.sessions = &sessions;
        resolver         = std::make_unique<MapLuaHandleResolver>(std::move(context));
        return *resolver;
    }

    [[nodiscard]] bahamut::lua::LuaEntityKey Self() const
    {
        return { leader.character->id };
    }

    template <std::size_t N>
    [[nodiscard]] std::optional<LuaHandleValue> Call(std::string_view name, const std::array<LuaHandleValue, N>& arguments)
    {
        return resolver->CallEntityMethod(Self(), name, arguments);
    }

    [[nodiscard]] std::optional<LuaHandleValue> Call(std::string_view name)
    {
        return resolver->CallEntityMethod(Self(), name, {});
    }

    [[nodiscard]] bool Spawn(std::map<std::string, LuaHandleValue> fields)
    {
        const std::optional<LuaHandleValue> result = Call("spawnTrust", std::array<LuaHandleValue, 1>{ LuaHandleValue::Table(std::move(fields)) });
        REQUIRE(result.has_value());
        return std::get<bool>(result->value);
    }

    [[nodiscard]] bool Despawn(std::uint32_t trustId)
    {
        const std::optional<LuaHandleValue> result = Call("despawnTrust", std::array<LuaHandleValue, 1>{ LuaHandleValue(static_cast<double>(trustId)) });
        REQUIRE(result.has_value());
        return std::get<bool>(result->value);
    }

    [[nodiscard]] bool SetLoadout(std::uint32_t trustId, std::map<std::string, LuaHandleValue> fields)
    {
        const std::optional<LuaHandleValue> result =
            Call("setTrustLoadout", std::array<LuaHandleValue, 2>{ LuaHandleValue(static_cast<double>(trustId)), LuaHandleValue::Table(std::move(fields)) });
        REQUIRE(result.has_value());
        return std::get<bool>(result->value);
    }

    [[nodiscard]] std::vector<std::uint32_t> ListedTrusts()
    {
        const std::optional<LuaHandleValue> result = Call("getTrusts");
        REQUIRE((result.has_value() && result->AsTable() != nullptr));
        std::vector<std::uint32_t> ids;
        for (const auto& [index, value] : result->AsTable()->indexedFields)
        {
            ids.push_back(static_cast<std::uint32_t>(std::get<double>(value.value)));
        }
        return ids;
    }

    [[nodiscard]] std::size_t RecordedCount(std::string_view name) const
    {
        std::size_t count = 0;
        for (const bahamut::lua::LuaCallbackTableRecordedCall& call : resolver->RecordedCalls())
        {
            count += call.name == name ? 1U : 0U;
        }
        return count;
    }
};

} // namespace

TEST_CASE("spawnTrust records the template, class, level and gear", "[map][map-trust][lua]")
{
    TrustLuaFixture fixture;
    fixture.Build();

    std::map<std::string, LuaHandleValue> fields = SpecFields({ 3920004.0, 4000001.0 });
    fields["jobId"]                              = 15.0;
    REQUIRE(fixture.Spawn(std::move(fields)));

    const std::vector<bahamut::lua::LuaCallbackTableRecordedCall> calls = fixture.resolver->RecordedCalls();
    REQUIRE(calls.size() == 1);
    REQUIRE(calls.front().name == "spawnTrust");
    const std::optional<MapLuaRuntimeAction> action = bahamut::map::MakePlayerSpawnTrustAction(calls.front());
    REQUIRE(action.has_value());
    CHECK(action->kind == MapLuaRuntimeActionKind::PlayerSpawnTrust);
    CHECK(action->trustTemplateAccount == "trust_personas");
    CHECK(action->trustTemplateName == "Cid");
    CHECK(action->trustClassId == 3);
    CHECK(action->trustJobId == 15);
    CHECK(action->trustLevel == 20);
    CHECK(action->trustGearItemIds == std::vector<std::uint32_t>{ 3920004U, 4000001U });
}

TEST_CASE("spawnTrust accepts a spec without jobId or gear", "[map][map-trust][lua]")
{
    TrustLuaFixture fixture;
    fixture.Build();

    std::map<std::string, LuaHandleValue> fields = SpecFields();
    fields.erase("jobId");
    fields.erase("gear");
    REQUIRE(fixture.Spawn(std::move(fields)));
    const std::optional<MapLuaRuntimeAction> action = bahamut::map::MakePlayerSpawnTrustAction(fixture.resolver->RecordedCalls().front());
    REQUIRE(action.has_value());
    CHECK(action->trustJobId == 0);
    CHECK(action->trustGearItemIds.empty());
}

TEST_CASE("spawnTrust refuses a bad spec and records nothing", "[map][map-trust][lua]")
{
    TrustLuaFixture fixture;
    fixture.Build();

    const auto refuses = [&fixture](const char* field, const LuaHandleValue* replacement)
    {
        std::map<std::string, LuaHandleValue> fields = SpecFields();
        if (replacement != nullptr)
        {
            fields.insert_or_assign(field, *replacement);
        }
        else
        {
            fields.erase(field);
        }
        return !fixture.Spawn(std::move(fields));
    };
    const LuaHandleValue emptyText(std::string{});
    const LuaHandleValue zero(0.0);
    const LuaHandleValue tooHigh(256.0);
    const LuaHandleValue fractional(2.5);
    const LuaHandleValue level51(51.0);
    const LuaHandleValue text("Cid");
    const LuaHandleValue holeyGear = LuaHandleValue::Table({}, { { 1, LuaHandleValue(1.0) }, { 3, LuaHandleValue(2.0) } });
    const LuaHandleValue wordGear  = LuaHandleValue::Table({}, { { 1, LuaHandleValue("sword") } });

    CHECK(refuses("account", nullptr));
    CHECK(refuses("account", &emptyText));
    CHECK(refuses("name", nullptr));
    CHECK(refuses("name", &emptyText));
    CHECK(refuses("classId", nullptr));
    CHECK(refuses("classId", &zero));
    CHECK(refuses("classId", &tooHigh));
    CHECK(refuses("classId", &fractional));
    CHECK(refuses("jobId", &tooHigh));
    CHECK(refuses("jobId", &text));
    CHECK(refuses("level", nullptr));
    CHECK(refuses("level", &zero));
    CHECK(refuses("level", &level51));
    CHECK(refuses("gear", &holeyGear));
    CHECK(refuses("gear", &wordGear));
    CHECK(refuses("gear", &text));

    std::vector<double> manyGear(25, 1.0);
    CHECK_FALSE(fixture.Spawn(SpecFields(manyGear)));
    manyGear.pop_back();
    CHECK(fixture.Spawn(SpecFields(manyGear)));

    const std::optional<LuaHandleValue> notATable = fixture.Call("spawnTrust", std::array<LuaHandleValue, 1>{ LuaHandleValue("Cid") });
    REQUIRE(notATable.has_value());
    CHECK_FALSE(std::get<bool>(notATable->value));
    const std::optional<LuaHandleValue> noArguments = fixture.Call("spawnTrust");
    REQUIRE(noArguments.has_value());
    CHECK_FALSE(std::get<bool>(noArguments->value));

    // Only the one valid spawn was recorded.
    CHECK(fixture.RecordedCount("spawnTrust") == 1);
}

TEST_CASE("spawnTrust counts real trusts and this dispatch's pending spawns against the limit", "[map][map-trust][lua]")
{
    TrustLuaFixture fixture;
    for (int index = 0; index < 5; ++index)
    {
        fixture.AddTrust(static_cast<std::uint64_t>(index));
    }
    fixture.Build();

    CHECK(fixture.Spawn(SpecFields()));
    CHECK(fixture.Spawn(SpecFields()));
    CHECK_FALSE(fixture.Spawn(SpecFields()));
    CHECK(fixture.RecordedCount("spawnTrust") == 2);
}

TEST_CASE("spawnTrust frees a slot when a trust is dismissed in the same dispatch", "[map][map-trust][lua]")
{
    TrustLuaFixture            fixture;
    std::vector<std::uint32_t> trusts;
    for (int index = 0; index < 7; ++index)
    {
        trusts.push_back(fixture.AddTrust(static_cast<std::uint64_t>(index)));
    }
    fixture.Build();

    CHECK_FALSE(fixture.Spawn(SpecFields()));
    REQUIRE(fixture.Despawn(trusts[2]));
    CHECK(fixture.Spawn(SpecFields()));
    CHECK_FALSE(fixture.Spawn(SpecFields()));
}

TEST_CASE("spawnTrust refuses a clientless caller", "[map][map-trust][lua]")
{
    TrustLuaFixture fixture;
    fixture.leader.isClientless = true;
    fixture.Build();

    CHECK_FALSE(fixture.Spawn(SpecFields()));
    CHECK(fixture.RecordedCount("spawnTrust") == 0);
}

TEST_CASE("getTrusts lists real trusts in summon order minus pending despawns", "[map][map-trust][lua]")
{
    TrustLuaFixture fixture;
    // Summoned later but holding the lower id slot: the order follows the spawn clock.
    const std::uint32_t first  = fixture.AddTrust(300);
    const std::uint32_t second = fixture.AddTrust(100);
    const std::uint32_t third  = fixture.AddTrust(200);
    fixture.Build();

    CHECK(fixture.ListedTrusts() == std::vector<std::uint32_t>{ second, third, first });

    REQUIRE(fixture.Despawn(third));
    CHECK(fixture.ListedTrusts() == std::vector<std::uint32_t>{ second, first });
    // A pending spawn has no actor id yet, so it is not listed.
    REQUIRE(fixture.Spawn(SpecFields()));
    CHECK(fixture.ListedTrusts() == std::vector<std::uint32_t>{ second, first });
}

TEST_CASE("despawnTrust accepts only a listed trust once per dispatch", "[map][map-trust][lua]")
{
    TrustLuaFixture     fixture;
    const std::uint32_t trust = fixture.AddTrust();
    fixture.Build();

    CHECK_FALSE(fixture.Despawn(trust + 1000));
    CHECK_FALSE(fixture.Despawn(0));
    CHECK(fixture.Despawn(trust));
    CHECK_FALSE(fixture.Despawn(trust));

    const std::vector<bahamut::lua::LuaCallbackTableRecordedCall> calls = fixture.resolver->RecordedCalls();
    REQUIRE(calls.size() == 1);
    const std::optional<MapLuaRuntimeAction> action = bahamut::map::MakePlayerDespawnTrustAction(calls.front());
    REQUIRE(action.has_value());
    CHECK(action->kind == MapLuaRuntimeActionKind::PlayerDespawnTrust);
    CHECK(action->trustActorId == trust);
}

TEST_CASE("clearTrusts records one despawn per remaining trust and returns the count", "[map][map-trust][lua]")
{
    TrustLuaFixture     fixture;
    const std::uint32_t first  = fixture.AddTrust(1);
    const std::uint32_t second = fixture.AddTrust(2);
    const std::uint32_t third  = fixture.AddTrust(3);
    fixture.Build();

    REQUIRE(fixture.Despawn(second));
    const std::optional<LuaHandleValue> cleared = fixture.Call("clearTrusts");
    REQUIRE(cleared.has_value());
    CHECK(std::get<double>(cleared->value) == 2.0);

    std::vector<std::uint32_t> despawned;
    for (const bahamut::lua::LuaCallbackTableRecordedCall& call : fixture.resolver->RecordedCalls())
    {
        REQUIRE(call.name == "despawnTrust");
        const std::optional<MapLuaRuntimeAction> action = bahamut::map::MakePlayerDespawnTrustAction(call);
        REQUIRE(action.has_value());
        despawned.push_back(action->trustActorId);
    }
    CHECK(despawned == std::vector<std::uint32_t>{ second, first, third });

    CHECK(fixture.ListedTrusts().empty());
    const std::optional<LuaHandleValue> again = fixture.Call("clearTrusts");
    REQUIRE(again.has_value());
    CHECK(std::get<double>(again->value) == 0.0);
}

TEST_CASE("setTrustLoadout records the loadout for the caller's own trust only", "[map][map-trust][lua]")
{
    TrustLuaFixture     fixture;
    const std::uint32_t trust = fixture.AddTrust(1);
    const std::uint32_t gone  = fixture.AddTrust(2);
    fixture.Build();

    const auto loadout = [](std::vector<double> gear)
    {
        return std::map<std::string, LuaHandleValue>{ { "classId", 7.0 }, { "jobId", 18.0 }, { "level", 31.0 }, { "gear", GearList(gear) } };
    };

    CHECK_FALSE(fixture.SetLoadout(trust + 1000, loadout({})));
    CHECK_FALSE(fixture.SetLoadout(kLeaderId, loadout({})));
    CHECK_FALSE(fixture.SetLoadout(trust, { { "classId", 0.0 }, { "level", 5.0 } }));
    CHECK_FALSE(fixture.SetLoadout(trust, { { "classId", 3.0 }, { "level", 51.0 } }));
    CHECK_FALSE(fixture.SetLoadout(trust, { { "classId", 3.0 } }));
    CHECK(fixture.RecordedCount("setTrustLoadout") == 0);

    REQUIRE(fixture.SetLoadout(trust, loadout({ 11.0, 12.0 })));
    const std::vector<bahamut::lua::LuaCallbackTableRecordedCall> calls = fixture.resolver->RecordedCalls();
    REQUIRE(calls.size() == 1);
    const std::optional<MapLuaRuntimeAction> action = bahamut::map::MakePlayerSetTrustLoadoutAction(calls.front());
    REQUIRE(action.has_value());
    CHECK(action->kind == MapLuaRuntimeActionKind::PlayerSetTrustLoadout);
    CHECK(action->trustActorId == trust);
    CHECK(action->trustClassId == 7);
    CHECK(action->trustJobId == 18);
    CHECK(action->trustLevel == 31);
    CHECK(action->trustGearItemIds == std::vector<std::uint32_t>{ 11U, 12U });

    // A trust dismissed in this dispatch no longer takes a loadout.
    REQUIRE(fixture.Despawn(gone));
    CHECK_FALSE(fixture.SetLoadout(gone, loadout({})));
}

TEST_CASE("orderTrust records an order for the caller's own trust only", "[map][map-trust][lua]")
{
    TrustLuaFixture     fixture;
    const std::uint32_t trust = fixture.AddTrust(1);
    const std::uint32_t gone  = fixture.AddTrust(2);
    fixture.Build();

    const auto order = [&fixture](std::uint32_t trustId, std::map<std::string, LuaHandleValue> fields)
    {
        const std::optional<LuaHandleValue> result =
            fixture.Call("orderTrust", std::array<LuaHandleValue, 2>{ LuaHandleValue(static_cast<double>(trustId)), LuaHandleValue::Table(std::move(fields)) });
        REQUIRE(result.has_value());
        return std::get<bool>(result->value);
    };

    CHECK_FALSE(order(trust + 1000, { { "kind", "stay" } }));
    CHECK_FALSE(order(kLeaderId, { { "kind", "stay" } }));
    CHECK_FALSE(order(trust, { { "kind", "dance" } }));
    CHECK_FALSE(order(trust, { { "kind", "attack" } }));
    CHECK_FALSE(order(trust, { { "kind", "guard" }, { "radius", 31.0 } }));
    CHECK_FALSE(order(trust, { { "kind", "guard" }, { "radius", -1.0 } }));
    CHECK_FALSE(order(trust, {}));
    CHECK(fixture.RecordedCount("orderTrust") == 0);

    REQUIRE(order(trust, { { "kind", "attack" }, { "target", 1360.0 } }));
    REQUIRE(order(trust, { { "kind", "guard" }, { "radius", 9.0 } }));
    REQUIRE(order(trust, { { "kind", "heel" } }));
    const std::vector<bahamut::lua::LuaCallbackTableRecordedCall> calls = fixture.resolver->RecordedCalls();
    REQUIRE(calls.size() == 3);

    const std::optional<MapLuaRuntimeAction> attack = bahamut::map::MakePlayerOrderTrustAction(calls[0]);
    REQUIRE(attack.has_value());
    CHECK(attack->kind == MapLuaRuntimeActionKind::PlayerOrderTrust);
    CHECK(attack->trustActorId == trust);
    CHECK(attack->trustOrderKind == bahamut::map::TrustOrderKind::Attack);
    CHECK(attack->trustOrderTargetActorId == 1360U);

    const std::optional<MapLuaRuntimeAction> guard = bahamut::map::MakePlayerOrderTrustAction(calls[1]);
    REQUIRE(guard.has_value());
    CHECK(guard->trustOrderKind == bahamut::map::TrustOrderKind::Guard);
    CHECK(guard->trustOrderRadius == 9.0F);

    const std::optional<MapLuaRuntimeAction> heel = bahamut::map::MakePlayerOrderTrustAction(calls[2]);
    REQUIRE(heel.has_value());
    CHECK(heel->trustOrderKind == bahamut::map::TrustOrderKind::Heel);

    // A trust dismissed in this dispatch takes no order.
    REQUIRE(fixture.Despawn(gone));
    CHECK_FALSE(order(gone, { { "kind", "stay" } }));
}

TEST_CASE("The loadout maker keeps the first gear item and accepts an empty list", "[map][map-trust][lua]")
{
    TrustLuaFixture     fixture;
    const std::uint32_t trust = fixture.AddTrust();
    fixture.Build();

    const auto loadout = [](std::vector<double> gear)
    {
        return std::map<std::string, LuaHandleValue>{ { "classId", 7.0 }, { "jobId", 0.0 }, { "level", 12.0 }, { "gear", GearList(gear) } };
    };

    REQUIRE(fixture.SetLoadout(trust, loadout({})));
    REQUIRE(fixture.SetLoadout(trust, loadout({ 21.0 })));
    const std::vector<bahamut::lua::LuaCallbackTableRecordedCall> calls = fixture.resolver->RecordedCalls();
    REQUIRE(calls.size() == 2);

    const std::optional<MapLuaRuntimeAction> empty = bahamut::map::MakePlayerSetTrustLoadoutAction(calls[0]);
    REQUIRE(empty.has_value());
    CHECK(empty->trustActorId == trust);
    CHECK(empty->trustLevel == 12);
    CHECK(empty->trustGearItemIds.empty());

    const std::optional<MapLuaRuntimeAction> single = bahamut::map::MakePlayerSetTrustLoadoutAction(calls[1]);
    REQUIRE(single.has_value());
    CHECK(single->trustGearItemIds == std::vector<std::uint32_t>{ 21U });
}

TEST_CASE("Trust methods answer false on a world player handle", "[map][map-trust][lua]")
{
    TrustLuaFixture     fixture;
    const std::uint32_t trust = fixture.AddTrust();
    fixture.Build();

    const bahamut::lua::LuaEntityKey    trustKey{ trust };
    const std::optional<LuaHandleValue> refused =
        fixture.resolver->CallEntityMethod(trustKey, "spawnTrust", std::array<LuaHandleValue, 1>{ LuaHandleValue::Table(SpecFields()) });
    REQUIRE(refused.has_value());
    CHECK_FALSE(std::get<bool>(refused->value));
    CHECK(fixture.RecordedCount("spawnTrust") == 0);
}

TEST_CASE("isTrust reads self and world player handles", "[map][map-trust][lua]")
{
    TrustLuaFixture     fixture;
    const std::uint32_t trust = fixture.AddTrust();
    // A player this process holds no session for answers like a real player.
    LuaCallbackActorLookupEntry stranger;
    stranger.actorId        = 0x7777;
    stranger.name           = "Stranger";
    stranger.sourceIdentity = 1;
    fixture.players.push_back(stranger);
    fixture.Build();

    const auto isTrust = [&fixture](std::uint32_t actorId)
    {
        const std::optional<LuaHandleValue> result = fixture.resolver->CallEntityMethod({ actorId }, "isTrust", {});
        REQUIRE(result.has_value());
        return std::get<bool>(result->value);
    };
    CHECK(isTrust(trust));
    CHECK_FALSE(isTrust(kLeaderId));
    CHECK_FALSE(isTrust(0x7777));
}
