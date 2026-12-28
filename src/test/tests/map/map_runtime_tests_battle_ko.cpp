#include "ability.h"
#include "battle/battle_command_request.h"
#include "battle/battle_entity.h"
#include "battle/raise.h"
#include "harness/require.h"
#include "harness/starter_actions.h"
#include "inventory/item_persistence.h"
#include "lua/items.h"
#include "map/map_runtime_inventory.h"
#include "map/map_runtime_movement.h"
#include "map_constants.h"
#include "map_lua_runtime_tests_common.h"
#include "map_runtime_tests_common.h"
#include "utils/charutils.h"
#include "zone/zone_in.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <chrono>
#include <cmath>

namespace bahamut::map
{

// Defined in map_runtime_mob_casting.cpp; that internal header's FindCharacterItemPackage
// collides with the test helper of the same name.
void FillMagicDispatchStats(BattleCommandDispatchStats& stats, const BattleEntity& source, const BattleEntity& target) noexcept;

} // namespace bahamut::map

namespace
{

[[nodiscard]] std::size_t RegainedRows(const std::vector<bahamut::protocol::SubPacket>& sends)
{
    return static_cast<std::size_t>(std::count_if(sends.begin(), sends.end(), [](const bahamut::protocol::SubPacket& packet)
                                                  {
                                                      return HasOpcode(packet, bahamut::protocol::MapServerOpcode::CommandResultX01) &&
                                                             ReadUInt16At(packet.payload, bahamut::protocol::map::kCommandResultX01TextIdOffset) == 30109U;
                                                  }));
}

} // namespace

TEST_CASE("Status stat changes publish pools on add removal and expiry", "[map][status][stats][map-runtime-battle-ko]")
{
    using namespace bahamut::map;
    auto character                 = MakeCharacter();
    character.tribe                = 1U;
    character.parameters.mainSkill = bahamut::ClassId::Pug;
    character.classLevels.pug      = 50U;
    character.currentJob           = bahamut::ClassId::Mnk;
    character.statusEffects.clear();
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
    auto                                                      zones = MakeZoneRegistry();
    SeededMapRuntime                                          runtime(zones);
    PrimeLoggedInRuntime(runtime);
    auto* player = runtime.Sessions().GetSession(0x100);
    REQUIRE(player != nullptr);
    auto& parameters = player->character->parameters;
    REQUIRE(parameters.hpMax == 2259U);
    REQUIRE(parameters.mpMax == 1839U);
    parameters.hp         = 1000U;
    parameters.mp         = 1000U;
    const auto checkPools = [&](const auto& packets, const std::uint16_t hp, const std::uint16_t mp)
    {
        bool foundHp = false;
        bool foundMp = false;
        for (const auto& packet : packets)
        {
            if (const auto field = FindProperty(packet, "charaWork.parameterSave.hpMax[0]"))
            {
                CHECK(ReadUInt16At(packet.payload, field->valueOffset) == hp);
                foundHp = true;
            }
            if (const auto field = FindProperty(packet, "charaWork.parameterSave.mpMax"))
            {
                CHECK(ReadUInt16At(packet.payload, field->valueOffset) == mp);
                foundMp = true;
            }
        }
        CHECK(foundHp);
        CHECK(foundMp);
    };
    const auto weak = runtime.AddActorStatusEffect(player->sessionId, player->ActorId(), 223165U, 1U, 0U, 180U, 0U);
    REQUIRE(weak.Succeeded());
    CHECK(parameters.hpMax == 1695U);
    CHECK(parameters.mpMax == 1380U);
    CHECK(parameters.hp == 1000U);
    CHECK(parameters.mp == 1000U);
    checkPools(weak.clientSends, 1695U, 1380U);
    const auto removed = runtime.RemoveActorStatusEffect(player->sessionId, player->ActorId(), 223165U);
    REQUIRE(removed.Succeeded());
    CHECK(parameters.hp == 1000U);
    CHECK(parameters.mp == 1000U);
    checkPools(removed.clientSends, 2259U, 1839U);
    const auto boost = runtime.AddActorStatusEffect(player->sessionId, player->ActorId(), 223029U, 1U, 0U, 60U, 0U);
    REQUIRE(boost.Succeeded());
    CHECK(parameters.hpMax == 2823U);
    CHECK(parameters.hp == 1564U);
    checkPools(boost.clientSends, 2823U, 1839U);
    REQUIRE(runtime.AddActorStatusEffect(player->sessionId, player->ActorId(), 223029U, 1U, 0U, 60U, 0U).Succeeded());
    CHECK(parameters.hp == 1564U);
    const auto* held = player->statusEffects.Get(ToEffectId(23029U));
    REQUIRE(held != nullptr);
    const auto expired = runtime.TickStatusEffectsAt(player->sessionId, held->ExpiresAt());
    REQUIRE(expired.Succeeded());
    CHECK(parameters.hpMax == 2259U);
    CHECK(parameters.hp == 1564U);
    checkPools(expired.clientSends, 2259U, 1839U);
    const auto checkRating = [](const auto& packets, const std::string_view name, const std::uint16_t value)
    {
        bool found = false;
        for (const auto& packet : packets)
        {
            if (const auto field = FindProperty(packet, name))
            {
                CHECK(ReadUInt16At(packet.payload, field->valueOffset) == value);
                found = true;
            }
        }
        CHECK(found);
    };
    const auto brink = runtime.AddActorStatusEffect(player->sessionId, player->ActorId(), 223197U, 1U, 0U, 180U, 0U);
    REQUIRE(brink.Succeeded());
    CHECK(parameters.hpMax == 1130U);
    CHECK(parameters.mpMax == 920U);
    CHECK(parameters.hp == 1130U);
    CHECK(parameters.mp == 920U);
    CHECK(parameters.attack < 340U);
    checkRating(brink.clientSends, "charaWork.battleTemp.generalParameter[17]", parameters.attack);
    // Brink halves the full displayed potency, as it does healing potency.
    checkRating(brink.clientSends, "charaWork.battleTemp.generalParameter[23]", 147U);
    held = player->statusEffects.Get(ToEffectId(23197U));
    REQUIRE(held != nullptr);
    const auto brinkExpired = runtime.TickStatusEffectsAt(player->sessionId, held->ExpiresAt());
    REQUIRE(brinkExpired.Succeeded());
    CHECK(parameters.attack == 340U);
    CHECK(parameters.hp == 1130U);
    checkPools(brinkExpired.clientSends, 2259U, 1839U);
    checkRating(brinkExpired.clientSends, "charaWork.battleTemp.generalParameter[17]", 340U);
    checkRating(brinkExpired.clientSends, "charaWork.battleTemp.generalParameter[23]", 294U);
}

TEST_CASE("Sanction gear bonuses follow the status", "[map][status][stats][ko][inventory][lua][database][map-runtime-battle-ko]")
{
    using namespace bahamut::map;
    constexpr std::uint32_t kSanction = 223992U;
    constexpr std::uint32_t kShield   = 4100805U;
    const auto              effectId  = ToEffectId(kSanction - kCharacterStatusEffectIdBase);
    const auto              catalog   = QueryItems{}.GetItems();
    REQUIRE(catalog.Succeeded());
    const auto data = std::ranges::find(catalog.entries, kShield, &MapLuaItemEntry::itemId);
    REQUIRE(data != catalog.entries.end());

    auto character                      = MakeCharacter();
    character.tribe                     = 1U;
    character.parameters.mainSkill      = bahamut::ClassId::Gla;
    character.parameters.mainSkillLevel = character.classLevels.gla = 50U;
    character.currentJob                                            = bahamut::kNoClassId;
    character.statusEffects.clear();
    auto* normal = FindCharacterItemPackage(character, kCharacterItemPackageNormal);
    REQUIRE(normal != nullptr);
    CharacterInventoryItem item;
    item.serverItemId = 7100U;
    item.itemId       = kShield;
    item.quantity = item.quality = 1U;
    item.modifiers.emplace();
    item.modifiers->durability        = data->durability;
    normal->items                     = { item };
    character.activeEquipment.entries = { { 1U, item.serverItemId, item.itemId, 0U } };

    auto statuses = LoadStatusEffectCatalog();
    REQUIRE((statuses.catalog.FindFlags(kSanction) & status_effect_flag::kLostOnDeath) != 0U);
    const auto nowMillis = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());

    SECTION("an unexpired row keeps the bonus across login")
    {
        const auto expiresAt    = nowMillis + 3600000U;
        const bool expired      = GENERATE(false, true);
        character.statusEffects = { { kSanction, 10800U, 0U, 0U, 1U, expired ? 1U : expiresAt } };
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
        auto                                                      zones = MakeZoneRegistry();
        bahamut::lua::LuaHost                                     host(bahamut::test::map_lua_runtime::ProjectScriptsRoot());
        LuaHostMapRuntime                                         lua(host, {}, {}, catalog.entries);
        SeededMapRuntime                                          runtime(zones, lua);
        runtime.SetStatusEffectCatalog(std::move(statuses.catalog));
        REQUIRE(runtime.ProcessSessionBegin({ 0x100U, true }).Succeeded());
        auto* player = runtime.Sessions().GetSession(0x100U);
        REQUIRE(player != nullptr);
        CHECK(player->statusEffects.Has(effectId) == !expired);
        const auto bonuses = lua.CalculateEquipmentBonuses(*player->character);
        REQUIRE(bonuses.has_value());
        CHECK(bonuses->hp == (expired ? 0 : 100));
    }

    SECTION("gain, expiry, re-bestowal and KO move the maximum")
    {
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
        auto                                                      zones = MakeZoneRegistry();
        bahamut::lua::LuaHost                                     host(bahamut::test::map_lua_runtime::ProjectScriptsRoot());
        LuaHostMapRuntime                                         lua(host, {}, {}, catalog.entries);
        SeededMapRuntime                                          runtime(zones, lua);
        runtime.SetStatusEffectCatalog(std::move(statuses.catalog));
        REQUIRE(runtime.ProcessSessionBegin({ 0x100U, true }).Succeeded());
        auto* player = runtime.Sessions().GetSession(0x100U);
        REQUIRE(player != nullptr);
        REQUIRE(runtime.RecalculatePlayerStats(*player));
        auto&      parameters = player->character->parameters;
        const auto base       = parameters.hpMax;
        REQUIRE(base > 600U);
        player->SetHp(500U);
        const auto publishes = [](const auto& packets, const std::uint32_t hpMax)
        {
            bool found = false;
            for (const auto& packet : packets)
            {
                if (const auto field = FindProperty(packet, "charaWork.parameterSave.hpMax[0]"))
                {
                    CHECK(ReadUInt16At(packet.payload, field->valueOffset) == hpMax);
                    found = true;
                }
            }
            CHECK(found);
        };
        const auto bestow = [&]
        {
            return runtime.AddActorStatusEffect(player->sessionId, player->ActorId(), kSanction, 1U, 0U, 10800U, 0U);
        };

        const auto gained = bestow();
        REQUIRE(gained.Succeeded());
        CHECK(parameters.hpMax == base + 100);
        CHECK(parameters.hp == 500U);
        publishes(gained.clientSends, base + 100U);
        REQUIRE(bestow().Succeeded());
        CHECK(parameters.hpMax == base + 100);

        player->SetHp(parameters.hpMax);
        const auto* held = player->statusEffects.Get(effectId);
        REQUIRE(held != nullptr);
        const auto expired = runtime.TickStatusEffectsAt(player->sessionId, held->ExpiresAt());
        REQUIRE(expired.Succeeded());
        CHECK(parameters.hpMax == base);
        CHECK(parameters.hp == base);
        publishes(expired.clientSends, base);

        REQUIRE(bestow().Succeeded());
        REQUIRE(runtime.DamagePlayer(player->sessionId, 0x200U, 65535U, 1000U).Succeeded());
        CHECK_FALSE(player->statusEffects.Has(effectId));
        CHECK(parameters.hpMax < base + 100);
        CHECK(parameters.hp == 0U);
        CHECK(player->IsKO());
        REQUIRE(runtime.RevivePlayer(player->sessionId).Succeeded());
        CHECK_FALSE(player->statusEffects.Has(effectId));
        const auto bonuses = lua.CalculateEquipmentBonuses(*player->character);
        REQUIRE(bonuses.has_value());
        CHECK(bonuses->hp == 0);
    }
}

TEST_CASE("HP Boost preserves current HP for zero HP and KO players", "[map][status][stats][ko][map-runtime-battle-ko]")
{
    using namespace bahamut::map;
    auto character                 = MakeCharacter();
    character.tribe                = 1U;
    character.parameters.mainSkill = bahamut::ClassId::Pug;
    character.classLevels.pug      = 50U;
    character.currentJob           = bahamut::ClassId::Mnk;
    character.statusEffects.clear();
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
    auto                                                      zones = MakeZoneRegistry();
    SeededMapRuntime                                          runtime(zones);
    PrimeLoggedInRuntime(runtime);
    auto* player = runtime.Sessions().GetSession(0x100);
    REQUIRE(player != nullptr);
    auto& parameters = player->character->parameters;
    REQUIRE(parameters.hpMax == 2259U);
    parameters.hp = 1000U;
    parameters.mp = 1000U;
    SECTION("zero HP before the KO transition")
    {
        parameters.hp = 0U;
        REQUIRE_FALSE(player->IsKO());
    }
    SECTION("KO at zero HP")
    {
        REQUIRE(runtime.DamagePlayer(player->sessionId, 0x200U, 1000U, 1000U).Succeeded());
        REQUIRE(player->IsKO());
        REQUIRE(parameters.hp == 0U);
    }
    SECTION("KO state with retained HP")
    {
        player->playerState = PlayerLifeState::KO;
        REQUIRE(player->IsKO());
    }
    const auto previousHp    = parameters.hp;
    const auto previousState = player->playerState;

    const auto boost = runtime.AddActorStatusEffect(player->sessionId, player->ActorId(), 223029U, 1U, 0U, 60U, 0U);
    REQUIRE(boost.Succeeded());
    CHECK(parameters.hpMax == 2823U);
    CHECK(parameters.hp == previousHp);
    CHECK(parameters.mp == 1000U);
    CHECK(player->playerState == previousState);
    CHECK(player->statusEffects.Has(ToEffectId(23029U)));
}

TEST_CASE("Strength in Numbers raises maxima without healing and removal clamps", "[map][status][stats][map-runtime-battle-ko]")
{
    using namespace bahamut::map;
    auto character                 = MakeCharacter();
    character.tribe                = 1U;
    character.parameters.mainSkill = bahamut::ClassId::Pug;
    character.classLevels.pug      = 50U;
    character.currentJob           = bahamut::ClassId::Mnk;
    character.statusEffects.clear();
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
    auto                                                      zones = MakeZoneRegistry();
    SeededMapRuntime                                          runtime(zones);
    PrimeLoggedInRuntime(runtime);
    auto* player = runtime.Sessions().GetSession(0x100);
    REQUIRE(player != nullptr);
    auto& parameters = player->character->parameters;
    REQUIRE(parameters.hpMax == 2259U);
    REQUIRE(parameters.mpMax == 1839U);
    parameters.hp         = 2259U;
    parameters.mp         = 1000U;
    const auto checkPools = [&](const auto& packets, const std::uint16_t hp, const std::uint16_t mp)
    {
        bool foundHp = false;
        bool foundMp = false;
        for (const auto& packet : packets)
        {
            if (const auto field = FindProperty(packet, "charaWork.parameterSave.hpMax[0]"))
            {
                CHECK(ReadUInt16At(packet.payload, field->valueOffset) == hp);
                foundHp = true;
            }
            if (const auto field = FindProperty(packet, "charaWork.parameterSave.mpMax"))
            {
                CHECK(ReadUInt16At(packet.payload, field->valueOffset) == mp);
                foundMp = true;
            }
        }
        CHECK(foundHp);
        CHECK(foundMp);
    };
    const auto gained = runtime.AddActorStatusEffect(player->sessionId, player->ActorId(), 223194U, 1U, 0U, UINT32_MAX, 0U);
    REQUIRE(gained.Succeeded());
    CHECK(parameters.hpMax == 2484U);
    CHECK(parameters.mpMax == 2022U);
    CHECK(parameters.hp == 2259U);
    CHECK(parameters.mp == 1000U);
    checkPools(gained.clientSends, 2484U, 2022U);
    parameters.hp      = 2484U;
    parameters.mp      = 2022U;
    const auto removed = runtime.RemoveActorStatusEffect(player->sessionId, player->ActorId(), 223194U);
    REQUIRE(removed.Succeeded());
    CHECK(parameters.hpMax == 2259U);
    CHECK(parameters.mpMax == 1839U);
    CHECK(parameters.hp == 2259U);
    CHECK(parameters.mp == 1839U);
    checkPools(removed.clientSends, 2259U, 1839U);
}

TEST_CASE("Real Fists ticks spend MP and remove an unaffordable stance", "[map][lua][effects][fists][map-runtime-battle-ko]")
{
    using namespace bahamut::map;
    namespace fixtures = bahamut::test::map_lua_runtime;
    auto seed          = fixtures::MakeSession();
    seed.character->statusEffects.clear();
    seed.character->parameters.mainSkill = bahamut::ClassId::Pug;
    seed.character->classLevels.pug      = 50U;
    seed.character->currentJob           = bahamut::ClassId::Mnk;
    REQUIRE(RecalculatePlayerParameters(*seed.character));
    seed.character->parameters.hp = seed.character->parameters.hpMax;
    seed.character->parameters.mp = seed.character->parameters.mpMax;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(*seed.character);
    auto                                                      zones = fixtures::MakeZoneRegistry();
    bahamut::lua::LuaHost                                     host(fixtures::ProjectScriptsRoot());
    LuaHostMapRuntime                                         lua(host);
    SeededMapRuntime                                          runtime(zones, lua);
    REQUIRE(runtime.ProcessSessionBegin({ seed.sessionId, true }).Succeeded());
    auto* player = runtime.Sessions().GetSession(seed.sessionId);
    REQUIRE(player != nullptr);
    for (const auto id : { 223209U, 223210U, 223211U })
    {
        REQUIRE(runtime.AddActorStatusEffect(player->sessionId, player->ActorId(), id, 1U, 0U, UINT32_MAX, 0U).Succeeded());
        CHECK(player->character->parameters.attack == (id == 223209U ? 408U : 340U));
        auto* held = player->statusEffects.Get(ToEffectId(id - kCharacterStatusEffectIdBase));
        REQUIRE(held != nullptr);
        REQUIRE(held->tickIntervalMs == 3000U);
        player->character->parameters.mp = 28U;
        const auto at                    = held->NextTickAt();
        REQUIRE(runtime.TickStatusEffectsAt(player->sessionId, at - 1U).Succeeded());
        CHECK(player->character->parameters.mp == 28U);
        REQUIRE(runtime.TickStatusEffectsAt(player->sessionId, at).Succeeded());
        CHECK(player->character->parameters.mp == 0U);
        CHECK(player->statusEffects.Has(ToEffectId(id - kCharacterStatusEffectIdBase)));
        REQUIRE(runtime.TickStatusEffectsAt(player->sessionId, at + 3000U).Succeeded());
        CHECK_FALSE(player->statusEffects.Has(ToEffectId(id - kCharacterStatusEffectIdBase)));
        CHECK(std::none_of(player->character->statusEffects.begin(), player->character->statusEffects.end(), [id](const auto& row)
                           {
                               return row.statusId == id;
                           }));
        CHECK(player->character->parameters.attack == 340U);
    }
    const auto wind = runtime.AddActorStatusEffect(player->sessionId, player->ActorId(), 223211U, 1U, 0U, UINT32_MAX, 0U);
    REQUIRE(wind.Succeeded());
    CHECK(CountOpcode(wind.clientSends, bahamut::protocol::MapServerOpcode::SetActorSpeed) == 1U);
    player->character->activeEquipment.entries.push_back({ 10U, 999U, 8032702U, 0U });
    player->character->parameters.mp = 25U;
    const auto* held                 = player->statusEffects.Get(ToEffectId(23211U));
    REQUIRE(held != nullptr);
    REQUIRE(runtime.TickStatusEffectsAt(player->sessionId, held->NextTickAt()).Succeeded());
    CHECK(player->character->parameters.mp == 0U);
    CHECK(player->statusEffects.Has(ToEffectId(23211U)));
}

TEST_CASE("Real auto-attack dispatch applies each Fists elemental affinity", "[map][lua][autoattack][fists][map-runtime-battle-ko]")
{
    using namespace bahamut::map;
    namespace fixtures = bahamut::test::map_lua_runtime;
    auto session       = fixtures::MakeSession();
    session.character->statusEffects.clear();
    session.statusEffects.RemoveAll();
    bahamut::lua::LuaHost host(fixtures::ProjectScriptsRoot());
    LuaHostMapRuntime     lua(host);
    sol::state_view       state(host.RawState());
    state.script("math.random = function() return 0.5 end");
    BattleCommandRequest request;
    request.sourceActorId               = session.ActorId();
    request.targetActorId               = 0x40001001U;
    request.commandType                 = BattleCommandType::AutoAttack;
    request.scriptName                  = "actions/auto_attack";
    const auto                 expected = CalculateExpectedStats(bahamut::ClassId::Pug, 50U);
    BattleCommandDispatchStats stats;
    stats.sourceLevel = stats.targetLevel = 50U;
    stats.sourceClassId                   = static_cast<std::uint8_t>(bahamut::ClassId::Pug);
    // An integral neutral hit keeps affinity checks independent of intermediate truncation.
    stats.sourceStrength     = static_cast<std::uint16_t>(expected.strength);
    stats.sourceIntelligence = static_cast<std::uint16_t>(expected.intelligence);
    stats.sourceVitality = stats.sourceDexterity = stats.sourceMind = stats.sourcePiety = 200U;
    stats.sourceAttack                                                                  = 340U;
    stats.sourceAccuracy                                                                = 1000U;
    stats.sourceWeaponDamagePower                                                       = 50U;
    stats.sourceWeaponDelayMs                                                           = 3000U;
    const auto swing                                                                    = [&]()
    {
        const auto result = lua.FireBattleCommand(session, 23001U, "sea0Field01", request, stats);
        INFO(result.message);
        REQUIRE(result.Succeeded());
        REQUIRE(result.executed);
        const auto row = std::find_if(result.runtimeActions.begin(), result.runtimeActions.end(), [](const auto& action)
                                      {
                                          return action.kind == MapLuaRuntimeActionKind::PushActionResult;
                                      });
        REQUIRE(row != result.runtimeActions.end());
        return row->actionAmount;
    };
    for (const auto id : { 223209U, 223211U, 223210U })
    {
        CAPTURE(id);
        session.character->statusEffects.clear();
        session.statusEffects.RemoveAll();
        CharacterStatusEffect status;
        status.statusId = id;
        session.character->statusEffects.push_back(status);
        session.statusEffects.Add(StatusEffect::FromCharacterRow(status, 0U), AddPolicy::Replace);
        stats.targetElementalAffinity.fill(1.0);
        const auto neutral = swing();
        REQUIRE(neutral == 80U);
        const auto index                     = id == 223209U ? 0U : id == 223211U ? 2U
                                                                                  : 3U;
        stats.targetElementalAffinity[index] = 0.5;
        CHECK(swing() == static_cast<std::uint32_t>(std::floor(neutral * 0.5)));
        stats.targetElementalAffinity[index] = 2.0;
        CHECK(swing() == static_cast<std::uint32_t>(std::floor(neutral * 2.0)));
        stats.targetElementalAffinity[index] = 0.0;
        CHECK(swing() == 1U);
    }
}

TEST_CASE("Player magic dispatch retains the gear bonus through Brink", "[map][magic][dispatch][stats][map-runtime-battle-ko]")
{
    using namespace bahamut::map;
    auto  session                  = bahamut::test::map_lua_runtime::MakeSession();
    auto& character                = *session.character;
    character.tribe                = 1U;
    character.parameters.mainSkill = bahamut::ClassId::Cnj;
    character.classLevels.cnj      = 50U;
    character.currentJob           = bahamut::kNoClassId;
    character.attributeAllocation  = {};
    for (const std::int32_t gear : { 102, 103 })
    {
        for (const bool brink : { false, true })
        {
            INFO("Level 50, INT 205, gear potency " << gear << ", Brink " << brink);
            character.statusEffects.clear();
            if (brink)
            {
                character.statusEffects.push_back({ 223197U, 180U, 100U, 0U, 0U, 0U });
            }
            PlayerEquipmentBonuses equipment;
            equipment.attackMagicPotency = gear;
            REQUIRE(RecalculatePlayerParameters(character, equipment));
            CopyPlayerParametersToBattleEntity(character.parameters, session);
            REQUIRE(session.intelligence == 205U);
            REQUIRE(session.attackMagicPotency == (brink ? 197U : (gear == 102 ? 393U : 394U)));
            const std::uint16_t expected = brink ? (gear == 102 ? 51U : 52U) : static_cast<std::uint16_t>(gear);
            REQUIRE(session.attackMagicPotencyBonus == expected);
            BattleCommandDispatchStats stats;
            FillMagicDispatchStats(stats, session, session);
            REQUIRE(stats.sourceAttackMagicPotency == expected);
        }
    }
    INFO("Mob dispatch retains its existing potency input");
    MobState mob;
    mob.attackMagicPotency = 40U;
    BattleCommandDispatchStats stats;
    FillMagicDispatchStats(stats, mob, session);
    REQUIRE(stats.sourceAttackMagicPotency == 40U);
}

TEST_CASE("Real Brink Cure Fire and potency getters use projected stats", "[map][lua][raise][stats][map-runtime-battle-ko]")
{
    using namespace bahamut::map;
    namespace fixtures                      = bahamut::test::map_lua_runtime;
    auto session                            = fixtures::MakeSession();
    session.character->tribe                = 1U;
    session.character->parameters.mainSkill = bahamut::ClassId::Cnj;
    session.character->classLevels.cnj      = 50U;
    session.character->currentJob           = bahamut::kNoClassId;
    session.character->attributeAllocation  = {};
    session.character->statusEffects.clear();
    session.statusEffects.RemoveAll();
    bahamut::lua::LuaHost host(fixtures::ProjectScriptsRoot());
    LuaHostMapRuntime     lua(host);
    sol::state_view       state(host.RawState());
    state.script("math.random = function() return 0.5 end");
    BattleCommandRequest request;
    request.sourceActorId = session.ActorId();
    request.targetActorId = session.ActorId();
    request.commandType   = BattleCommandType::Magic;
    request.commandId     = 27346U;
    request.scriptName    = "actions/spells/cure";
    PlayerEquipmentBonuses equipment;
    equipment.attackMagicPotency = 102;
    for (const bool brink : { false, true })
    {
        INFO("Brink scales full potency and the combat bonus independently: " << brink);
        if (brink)
        {
            session.character->statusEffects.push_back({ 223197U, 180U, 100U, 0U, 0U, 0U });
            // Seeded live: the script lookup hides a status past its end.
            session.statusEffects.Add(StatusEffect::FromCharacterRow(
                session.character->statusEffects.back(),
                static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count())));
        }
        REQUIRE(RecalculatePlayerParameters(*session.character, equipment));
        const auto& parameters = session.character->parameters;
        CHECK(parameters.mind == 226U);
        CHECK(parameters.vitality == 195U);
        CHECK(parameters.healingMagicPotency == (brink ? 149U : 297U));
        CHECK(parameters.intelligence == 205U);
        REQUIRE(parameters.attackMagicPotency == (brink ? 197U : 393U));
        REQUIRE(parameters.attackMagicPotencyBonus == (brink ? 51U : 102U));
        REQUIRE(session.character->battleTemp.generalParameters[23] == parameters.attackMagicPotency);
        MapLuaDispatchContext context{ session, session.zoneId };
        MapLuaHandleResolver  resolver(std::move(context));
        for (const auto id : { 25U, 26U })
        {
            const std::array<bahamut::lua::LuaHandleValue, 1> arguments{ static_cast<double>(id) };
            const auto                                        value = resolver.CallEntityMethod({ session.ActorId() }, "getMod", arguments);
            REQUIRE(value);
            const auto expected = id == 25U ? (brink ? 145.0 : 289.0) : (brink ? 147.0 : 294.0);
            REQUIRE(std::holds_alternative<double>(value->value));
            CHECK(std::get<double>(value->value) == expected);
        }
        BattleCommandDispatchStats stats;
        stats.sourceLevel = stats.targetLevel = 50U;
        stats.sourceClassId                   = static_cast<std::uint8_t>(bahamut::ClassId::Cnj);
        stats.sourceHealingMagicPotency       = parameters.healingMagicPotency;
        stats.skillBasePotency                = 1000U;
        stats.skillActionType                 = 3U;
        const auto result                     = lua.FireBattleCommand(session, session.zoneId, "sea0Field01", request, stats);
        INFO(result.message);
        REQUIRE(result.Succeeded());
        REQUIRE(result.executed);
        const auto row = std::find_if(result.runtimeActions.begin(), result.runtimeActions.end(), [](const auto& action)
                                      {
                                          return action.kind == MapLuaRuntimeActionKind::PushActionResult;
                                      });
        REQUIRE(row != result.runtimeActions.end());
        CHECK(row->actionAmount == (brink ? 247U : 418U));

        auto fireRequest          = request;
        fireRequest.targetActorId = 0x40001001U;
        fireRequest.commandId     = 27310U;
        fireRequest.scriptName    = "actions/spells/fire";

        stats.sourceIntelligence       = parameters.intelligence;
        stats.sourceAttackMagicPotency = parameters.attackMagicPotencyBonus;
        stats.sourceMagicAccuracy      = 1000U;
        stats.skillBasePotency         = 950U;
        stats.skillActionType          = 2U;
        stats.skillActionProperty      = 5U;
        const auto fire                = lua.FireBattleCommand(session, session.zoneId, "sea0Field01", fireRequest, stats);
        INFO(fire.message);
        REQUIRE(fire.Succeeded());
        REQUIRE(fire.executed);
        const auto damage = std::find_if(fire.runtimeActions.begin(), fire.runtimeActions.end(), [](const auto& action)
                                         {
                                             return action.kind == MapLuaRuntimeActionKind::PushActionResult;
                                         });
        REQUIRE(damage != fire.runtimeActions.end());
        CHECK(damage->actionAmount == (brink ? 189U : 265U));
    }
}

TEST_CASE("KO and Return each persist level-scaled equipped durability loss", "[map][battle][durability][map-runtime-battle-ko]")
{
    using namespace bahamut::map;
    CharacterCore character             = MakeCharacter();
    character.parameters.mainSkill      = bahamut::ClassId::Gla;
    character.parameters.mainSkillLevel = character.classLevels.gla = 20U;
    CharacterItemPackage* normal                                    = FindCharacterItemPackage(character, kCharacterItemPackageNormal);
    REQUIRE(normal != nullptr);
    CharacterInventoryItem item;
    item.serverItemId = 7100U;
    item.itemId       = 4030010U;
    item.quantity     = 1U;
    item.quality      = 1U;
    item.modifiers.emplace();
    item.modifiers->durability = 1000U;
    normal->items.push_back(item);
    character.activeEquipment.entries = { { 0U, item.serverItemId, item.itemId, normal->items.size() - 1U } };

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
    auto                                                      zones = MakeZoneRegistry();
    FakeMapLuaRuntime                                         lua;
    MapLuaItemEntry                                           catalog;
    catalog.itemId     = item.itemId;
    catalog.durability = 2405U;
    lua.itemData       = catalog;
    SeededMapRuntime runtime(zones, lua);
    PrimeLoggedInRuntime(runtime);
    auto* player = runtime.Sessions().GetSession(0x100);
    REQUIRE(player != nullptr);
    REQUIRE(player->character.has_value());
    player->character->parameters.hp    = 100U;
    player->character->parameters.hpMax = 100U;
    const auto condition                = [&]()
    {
        const auto* items = FindCharacterItemPackage(*player->character, kCharacterItemPackageNormal);
        REQUIRE(items != nullptr);
        const auto owned = std::ranges::find(items->items, item.serverItemId, &CharacterInventoryItem::serverItemId);
        REQUIRE(owned != items->items.end());
        REQUIRE(owned->modifiers.has_value());
        return owned->modifiers->durability;
    };
    REQUIRE(condition() == 1000U);
    const auto savesBefore = dbInterface.db.callsMatching(kUpdateItemDurabilitySql).size();
    REQUIRE(runtime.DamagePlayer(0x100, 0x200, 999U, 1000U).Succeeded());
    CHECK(condition() == 879U);
    REQUIRE(runtime.DamagePlayer(0x100, 0x200, 999U, 1001U).Succeeded());
    CHECK(condition() == 879U);
    REQUIRE(runtime.RevivePlayer(0x100).Succeeded());
    CHECK(condition() == 758U);
    const auto saves = dbInterface.db.callsMatching(kUpdateItemDurabilitySql);
    REQUIRE(saves.size() == savesBefore + 2U);
    CHECK(ParamAs<std::uint32_t>(saves[savesBefore].params.at(0)) == 879U);
    CHECK(ParamAs<std::uint32_t>(saves[savesBefore + 1U].params.at(0)) == 758U);
}

TEST_CASE("Normal uncertain wear reconciles broken equipment stats", "[map][battle][inventory][lua][database][map-runtime-battle-ko]")
{
    using namespace bahamut::map;
    const auto makeCharacter = [](const std::uint32_t maximum)
    {
        auto character                      = MakeCharacter();
        character.tribe                     = 1U;
        character.parameters.mainSkill      = bahamut::ClassId::Gla;
        character.parameters.mainSkillLevel = character.classLevels.gla = 50U;
        character.currentJob                                            = bahamut::kNoClassId;
        character.statusEffects.clear();
        auto* normal = FindCharacterItemPackage(character, kCharacterItemPackageNormal);
        BAHAMUT_REQUIRE(normal != nullptr, "broken equipment fixture must own Normal inventory");
        CharacterInventoryItem item;
        item.serverItemId = 7100U;
        item.itemId       = 8011608U;
        item.quantity = item.quality = 1U;
        item.modifiers.emplace();
        item.modifiers->durability        = maximum;
        normal->items                     = { item };
        character.activeEquipment.entries = { { 8U, item.serverItemId, item.itemId, 0U } };
        return character;
    };

    SECTION("real equipment projector removes the broken bonus once")
    {
        QueryItems query;
        const auto catalog = query.GetItems();
        BAHAMUT_REQUIRE(catalog.Succeeded(), "production equipment catalog must load");
        const auto helm = std::ranges::find(catalog.entries, 8011608U, &MapLuaItemEntry::itemId);
        BAHAMUT_REQUIRE((helm != catalog.entries.end() && helm->durability > 0U), "real bonus equipment must have durability");
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(makeCharacter(helm->durability));
        auto                                                      zones = MakeZoneRegistry();
        bahamut::lua::LuaHost                                     host(bahamut::test::map_lua_runtime::ProjectScriptsRoot());
        LuaHostMapRuntime                                         lua(host, {}, {}, catalog.entries);
        SeededMapRuntime                                          runtime(zones, lua);
        BAHAMUT_REQUIRE(runtime.ProcessSessionBegin({ 0x100U, true }).Succeeded(), "real wear owner must load");
        auto* player = runtime.Sessions().GetSession(0x100U);
        BAHAMUT_REQUIRE((player != nullptr && player->character.has_value()), "real wear owner must exist");
        BAHAMUT_REQUIRE(runtime.RecalculatePlayerStats(*player), "real intact equipment stats must project before the fault");
        player->SetHp(player->HpMax());
        player->character->parameters.mp = player->character->parameters.mpMax;
        const auto generation            = player->registrationGeneration;
        const auto intact                = lua.CalculateEquipmentBonuses(*player->character);
        BAHAMUT_REQUIRE((intact.has_value() && intact->defense > 0 && intact->hp > 0 && intact->vitality > 0), "real intact equipment must contribute nonzero bonuses");
        const auto before = player->character->parameters;
        // A full-loss modifier breaks a fully effective item in one real KO pass.
        player->actorModifiers.push_back({ player->ActorId(), bahamut::kReducedDurabilityLossModifierId, -1900 });
        static_cast<void>(runtime.ProcessDrainPendingSends(0x100U));
        const auto savesBefore = dbInterface.db.callsMatching(kUpdateItemDurabilitySql).size();
        dbInterface.db.onNextCommit([]
                                    {
                                    },
                                    true);
        BAHAMUT_REQUIRE(runtime.DamagePlayer(0x100U, 0x200U, 65535U, 1000U).Succeeded(), "real KO must complete while uncertain wear holds inventory");
        BAHAMUT_REQUIRE((player->IsKO() && player->Hp() == 0U && player->airshipInventoryStatus == AirshipInventoryStatus::CacheResyncRequired), "uncertain KO must retain its live life state and hold");
        BAHAMUT_REQUIRE((player->character->parameters.defense == before.defense && player->character->parameters.hpMax == before.hpMax && player->character->itemPackages[0].items[0].modifiers->durability == helm->durability), "uncertain wear must retain the old inventory and cached bonuses");
        const auto saved = LoadCharacterCore(0x100U);
        BAHAMUT_REQUIRE((saved.Succeeded() && saved.character.has_value() && saved.character->itemPackages[0].items[0].modifiers->durability == 0U), "real COMMIT must store broken durability");
        player->character->statusEffects.push_back({ 223129U, 60U, 42U, 3000U, 2U, 7U });
        player->statusEffects.Add(StatusEffect::FromCharacterRow(player->character->statusEffects.back(), 1000U));
        player->friendlyProtectMedicinePending = true;
        player->raiseCommandLockUntilMs        = 789U;
        const auto deathTimer                  = player->deathTimerMs;
        const auto koTick                      = player->koLastTickMs;
        auto       fresh                       = *player->character;
        fresh.itemPackages                     = saved.character->itemPackages;
        fresh.activeEquipment                  = saved.character->activeEquipment;
        const auto broken                      = lua.CalculateEquipmentBonuses(fresh);
        BAHAMUT_REQUIRE((broken.has_value() && broken->defense == 0 && broken->hp == 0 && broken->vitality == 0), "real broken equipment projector must exclude the saved item");
        BAHAMUT_REQUIRE(RecalculatePlayerParameters(fresh, *broken), "fresh broken projection must calculate");
        static_cast<void>(runtime.ProcessDrainPendingSends(0x100U));
        player->tonicMedicineRaisePending = true;
        runtime.TickInventoryReload();
        BAHAMUT_REQUIRE((player->airshipInventoryStatus == AirshipInventoryStatus::CacheResyncRequired && player->character->parameters.hpMax == before.hpMax), "pending raise must retain its pool projection until its owner releases it");
        BAHAMUT_REQUIRE(runtime.ProcessDrainPendingSends(0x100U).clientSends.empty(), "raise-held reload must send no partial snapshot");
        player->tonicMedicineRaisePending = false;
        runtime.TickInventoryReload();
        player = runtime.Sessions().GetSession(0x100U);
        BAHAMUT_REQUIRE((player != nullptr && player->registrationGeneration == generation && player->airshipInventoryStatus == AirshipInventoryStatus::Current), "complete projection must release only the original owner");
        BAHAMUT_REQUIRE(player->character->parameters == fresh.parameters, "cached parameters must match a fresh real broken-item projection");
        BAHAMUT_REQUIRE((player->defense == fresh.parameters.defense && player->vitality == fresh.parameters.vitality && player->strength == fresh.parameters.strength && player->HpMax() == fresh.parameters.hpMax), "battle entity must agree with recovered character stats");
        BAHAMUT_REQUIRE((player->IsKO() && player->Hp() == 0U && player->deathTimerMs == deathTimer && player->koLastTickMs == koTick && player->raiseCommandLockUntilMs == 789U && player->friendlyProtectMedicinePending), "reload must preserve KO timers and medicine owners without another KO or Return");
        BAHAMUT_REQUIRE((player->character->statusEffects.size() == 1U && player->character->statusEffects[0].statusId == 223129U && player->character->statusEffects[0].extra == 7U && player->statusEffects.Has(ToEffectId(23129U))), "loaded core must not overwrite the live status owner");
        MapLuaDispatchContext                             context{ *player, player->zoneId };
        MapLuaHandleResolver                              resolver(std::move(context));
        const auto                                        luaMaximum = resolver.CallEntityMethod({ player->ActorId() }, "getMaxHP", {});
        const std::array<bahamut::lua::LuaHandleValue, 1> arguments{ 4.0 };
        const auto                                        luaVitality = resolver.CallEntityMethod({ player->ActorId() }, "getMod", arguments);
        BAHAMUT_REQUIRE((luaMaximum.has_value() && std::get<double>(luaMaximum->value) == fresh.parameters.hpMax && luaVitality.has_value() && std::get<double>(luaVitality->value) == fresh.parameters.vitality), "Lua getters must observe the recovered projection");
        const auto publication = runtime.ProcessDrainPendingSends(0x100U);
        BAHAMUT_REQUIRE((CountOpcode(publication.clientSends, bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 1U && CountOpcode(publication.clientSends, bahamut::protocol::MapServerOpcode::InventoryEndChange) == 1U), "broken wear must publish one complete inventory snapshot");
        std::size_t statPublications = 0U;
        for (const auto& packet : publication.clientSends)
        {
            if (const auto field = FindProperty(packet, "charaWork.battleTemp.generalParameter[18]"))
            {
                ++statPublications;
                BAHAMUT_REQUIRE(ReadUInt16At(packet.payload, field->valueOffset) == fresh.parameters.defense, "stat publication must contain the fresh defense");
            }
        }
        BAHAMUT_REQUIRE(statPublications == 1U, "broken-equipment stats must publish exactly once");
        runtime.TickInventoryReload();
        BAHAMUT_REQUIRE(runtime.ProcessDrainPendingSends(0x100U).clientSends.empty(), "terminal broken-wear tick must publish nothing");
        BAHAMUT_REQUIRE(dbInterface.db.callsMatching(kUpdateItemDurabilitySql).size() == savesBefore + 1U, "reload must never repeat durability DML");
    }

    SECTION("failed equipment projection retains authority without partial publication")
    {
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(makeCharacter(1U));
        auto                                                      zones = MakeZoneRegistry();
        FakeMapLuaRuntime                                         lua;
        lua.itemData                  = MapLuaItemEntry{ .itemId = 8011608U, .maxStack = 1U, .durability = 1U };
        lua.equipmentBonuses->defense = 32;
        SeededMapRuntime runtime(zones, lua);
        PrimeLoggedInRuntime(runtime);
        auto* player = runtime.Sessions().GetSession(0x100U);
        BAHAMUT_REQUIRE(player != nullptr, "projection-failure owner must load");
        player->SetHp(player->HpMax());
        dbInterface.db.onNextCommit([]
                                    {
                                    },
                                    true);
        BAHAMUT_REQUIRE(runtime.DamagePlayer(0x100U, 0x200U, 65535U, 1000U).Succeeded(), "projection-failure fixture must reach real uncertain wear");
        const auto parameters = player->character->parameters;
        const auto defense    = player->defense;
        const auto writes     = SavedItemChangeCalls(dbInterface.db).size();
        const auto wearWrites = dbInterface.db.callsMatching(kUpdateItemDurabilitySql).size();
        static_cast<void>(runtime.ProcessDrainPendingSends(0x100U));
        lua.equipmentBonuses.reset();
        runtime.TickInventoryReload();
        BAHAMUT_REQUIRE((player->airshipInventoryStatus == AirshipInventoryStatus::CacheResyncRequired && player->character->parameters == parameters && player->defense == defense && player->character->itemPackages[0].items[0].modifiers->durability == 1U), "failed stat projection must apply neither inventory nor stats");
        BAHAMUT_REQUIRE(runtime.ProcessDrainPendingSends(0x100U).clientSends.empty(), "failed stats must send no partial inventory snapshot");
        lua.equipmentBonuses = PlayerEquipmentBonuses{};
        runtime.TickInventoryReload();
        BAHAMUT_REQUIRE((player->airshipInventoryStatus == AirshipInventoryStatus::Current && player->character->itemPackages[0].items[0].modifiers->durability == 0U && player->IsKO() && player->Hp() == 0U), "usable projection must recover the saved wear while preserving KO");
        const auto publication = runtime.ProcessDrainPendingSends(0x100U);
        BAHAMUT_REQUIRE(CountOpcode(publication.clientSends, bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 1U, "projection retry must publish once");
        runtime.TickInventoryReload();
        BAHAMUT_REQUIRE((runtime.ProcessDrainPendingSends(0x100U).clientSends.empty() && SavedItemChangeCalls(dbInterface.db).size() == writes && dbInterface.db.callsMatching(kUpdateItemDurabilitySql).size() == wearWrites), "terminal projection retry must neither publish nor write again");
    }
}

TEST_CASE("Normal wear owner loss rejects acknowledged and lost save reply", "[map][battle][inventory][database][map-runtime-battle-ko]")
{
    using namespace bahamut::map;
    enum class Caller
    {
        Knockout,
        Return,
        DelayedReturn
    };
    enum class Owner
    {
        Current,
        Uncertain,
        Replaced,
        Erased,
        ReplacedSaved,
        ErasedSaved
    };
    for (const auto caller : { Caller::Knockout, Caller::Return, Caller::DelayedReturn })
    {
        for (const auto owner : { Owner::Current, Owner::Uncertain, Owner::Replaced, Owner::Erased, Owner::ReplacedSaved, Owner::ErasedSaved })
        {
            auto character                      = MakeCharacter();
            character.parameters.mainSkill      = bahamut::ClassId::Gla;
            character.parameters.mainSkillLevel = character.classLevels.gla = 20U;
            CharacterInventoryItem item;
            item.serverItemId = 7100U;
            item.itemId       = 4030010U;
            item.quantity     = 1U;
            item.quality      = 1U;
            item.modifiers.emplace();
            item.modifiers->durability = 1000U;
            auto* normal               = FindCharacterItemPackage(character, kCharacterItemPackageNormal);
            BAHAMUT_REQUIRE(normal != nullptr, "wear fixture must have a Normal package");
            normal->items.push_back(item);
            character.activeEquipment.entries = { { 0U, item.serverItemId, item.itemId, normal->items.size() - 1U } };
            bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
            auto                                                      zones = MakeZoneRegistry();
            FakeMapLuaRuntime                                         lua;
            MapLuaItemEntry                                           catalog;
            catalog.itemId     = item.itemId;
            catalog.durability = 2405U;
            lua.itemData       = catalog;
            SeededMapRuntime runtime(zones, lua);
            PrimeLoggedInRuntime(runtime);
            auto* old = runtime.Sessions().GetSession(0x100U);
            BAHAMUT_REQUIRE((old != nullptr && old->character.has_value()), "wear owner must be admitted");
            const auto generation            = old->registrationGeneration;
            old->character->parameters.hp    = caller == Caller::Knockout ? 100U : 0U;
            old->character->parameters.hpMax = 100U;
            if (caller != Caller::Knockout)
            {
                old->playerState = PlayerLifeState::KO;
            }
            if (caller == Caller::DelayedReturn)
            {
                old->returnRevivePending = true;
                old->returnReviveAtMs    = 1U;
            }
            static_cast<void>(runtime.ProcessDrainPendingSends(0x100U));
            bool committed = false;
            dbInterface.db.onNextCommit([&]
                                        {
                                            committed            = true;
                                            const auto* items    = FindCharacterItemPackage(*old->character, kCharacterItemPackageNormal);
                                            const auto  equipped = std::ranges::find(items->items, item.serverItemId, &CharacterInventoryItem::serverItemId);
                                            BAHAMUT_REQUIRE((equipped != items->items.end() && equipped->modifiers->durability == 1000U), "wear must stay private through COMMIT");
                                            if (owner == Owner::Erased || owner == Owner::ErasedSaved)
                                            {
                                                bahamut::ipc::SessionEnd end;
                                                end.sessionId                   = 0x100U;
                                                end.worldRegistrationGeneration = old->worldRegistrationGeneration;
                                                BAHAMUT_REQUIRE(runtime.Sessions().ApplySessionEnd(end).Succeeded(), "wear owner must end");
                                            }
                                            else if (owner == Owner::Replaced || owner == Owner::ReplacedSaved)
                                            {
                                                BAHAMUT_REQUIRE(runtime.ProcessSessionBegin({ 0x100U, true }).Succeeded(), "wear replacement must be admitted");
                                                auto* replacement = runtime.Sessions().GetSession(0x100U);
                                                BAHAMUT_REQUIRE((replacement == old && replacement->registrationGeneration != generation), "wear replacement must reuse the address with new identity");
                                                replacement->playerState                    = caller == Caller::Knockout ? PlayerLifeState::Normal : PlayerLifeState::KO;
                                                replacement->character->parameters.hp       = 73U;
                                                replacement->character->classExperience.gla = 777U;
                                                replacement->deathTimerMs                   = 123U;
                                                replacement->raiseCommandLockUntilMs        = 789U;
                                                static_cast<void>(runtime.ProcessDrainPendingSends(0x100U));
                                            }
                                        },
                                        owner == Owner::Uncertain || owner == Owner::Replaced || owner == Owner::Erased);
            std::vector<bahamut::protocol::SubPacket> sends;
            const bool                                ownerLost = owner == Owner::Replaced || owner == Owner::Erased || owner == Owner::ReplacedSaved || owner == Owner::ErasedSaved;
            if (caller == Caller::Knockout)
            {
                const auto damage = runtime.DamagePlayer(0x100U, 0x200U, 999U, 1000U);
                BAHAMUT_REQUIRE(damage.Succeeded() != ownerLost, "KO must report owner loss as failure");
                BAHAMUT_REQUIRE(damage.error == (ownerLost ? MapPlayerDamageError::MissingSession : MapPlayerDamageError::None), "KO must identify the missing owner");
                sends = damage.clientSends;
            }
            else if (caller == Caller::Return)
            {
                const auto revive = runtime.RevivePlayer(0x100U);
                BAHAMUT_REQUIRE(revive.Succeeded() != ownerLost, "Return must report owner loss as failure");
                BAHAMUT_REQUIRE(revive.error == (ownerLost ? MapPlayerReviveError::MissingSession : MapPlayerReviveError::None), "Return must identify the missing owner");
                sends = revive.clientSends;
            }
            else
            {
                BAHAMUT_REQUIRE(runtime.TickPlayerKOAt(0x100U, 2U).Succeeded(), "delayed Return must reach its wear caller");
            }
            BAHAMUT_REQUIRE(committed, "real wear must reach COMMIT");
            const auto saved = LoadCharacterCore(0x100U);
            BAHAMUT_REQUIRE((saved.Succeeded() && saved.character.has_value()), "saved wear must load");
            const auto* stored = FindCharacterItemPackage(*saved.character, kCharacterItemPackageNormal);
            const auto  worn   = std::ranges::find(stored->items, item.serverItemId, &CharacterInventoryItem::serverItemId);
            BAHAMUT_REQUIRE((worn != stored->items.end() && worn->modifiers->durability == 879U), "wear must save exactly one level-scaled debit");
            auto* current = runtime.Sessions().GetSession(0x100U);
            if (owner == Owner::Erased || owner == Owner::ErasedSaved)
            {
                BAHAMUT_REQUIRE((current == nullptr && sends.empty()), "erased wear owner must have no continuation");
            }
            else if (owner == Owner::Replaced || owner == Owner::ReplacedSaved)
            {
                BAHAMUT_REQUIRE((current != nullptr && current->registrationGeneration != generation), "replacement must keep its generation");
                BAHAMUT_REQUIRE((current->character->parameters.hp == 73U && current->character->classExperience.gla == 777U && current->deathTimerMs == 123U && current->raiseCommandLockUntilMs == 789U), "old wear caller must not alter replacement pools timers or EXP");
                BAHAMUT_REQUIRE(current->playerState == (caller == Caller::Knockout ? PlayerLifeState::Normal : PlayerLifeState::KO), "old KO or Return must not change replacement life state");
                BAHAMUT_REQUIRE(current->airshipInventoryStatus == AirshipInventoryStatus::Current, "replacement must not inherit old uncertainty");
                BAHAMUT_REQUIRE((sends.empty() && runtime.ProcessDrainPendingSends(0x100U).clientSends.empty()), "old wear continuation must publish nothing");
            }
            else
            {
                BAHAMUT_REQUIRE((current != nullptr && current->registrationGeneration == generation), "current wear owner must survive");
                BAHAMUT_REQUIRE(current->IsKO() == (caller == Caller::Knockout), "same-generation KO and Return must finish normally");
                BAHAMUT_REQUIRE(current->airshipInventoryStatus == (owner == Owner::Uncertain ? AirshipInventoryStatus::CacheResyncRequired : AirshipInventoryStatus::Current), "uncertain consumed wear failure must hold inventory");
            }
        }
    }
}

TEST_CASE("Normal kill wear cannot install EXP into a replaced participant", "[map][battle][inventory][database][map-runtime-battle-ko]")
{
    using namespace bahamut::map;

    struct SettingsRestore
    {
        MapSettings previous = ActiveMapSettings();

        ~SettingsRestore()
        {
            SetActiveMapSettings(previous);
        }
    } restore;

    auto settings              = restore.previous;
    settings.spiritbondEnabled = true;
    SetActiveMapSettings(settings);
    enum class Owner
    {
        Current,
        Uncertain,
        Replaced,
        Erased
    };
    for (const auto owner : { Owner::Current, Owner::Uncertain, Owner::Replaced, Owner::Erased })
    {
        auto character                = MakeCharacter();
        character.classLevels.thm     = 17U;
        character.classExperience.thm = 0U;
        character.restBonus           = 0U;
        CharacterInventoryItem item;
        item.serverItemId = 7100U;
        item.itemId       = 4030010U;
        item.quantity     = 1U;
        item.quality      = 1U;
        item.modifiers.emplace();
        item.modifiers->durability = 1000U;
        auto* normal               = FindCharacterItemPackage(character, kCharacterItemPackageNormal);
        BAHAMUT_REQUIRE(normal != nullptr, "kill wear fixture must own Normal inventory");
        normal->items.push_back(item);
        character.activeEquipment.entries = { { 0U, item.serverItemId, item.itemId, normal->items.size() - 1U } };
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
        auto                                                      peerCharacter = MakeCharacter();
        peerCharacter.id                                                        = 0x200U;
        peerCharacter.classLevels.thm                                           = 17U;
        peerCharacter.classExperience.thm                                       = 0U;
        peerCharacter.restBonus                                                 = 0U;
        auto peerItem                                                           = item;
        peerItem.serverItemId                                                   = 7101U;
        auto* peerNormal                                                        = FindCharacterItemPackage(peerCharacter, kCharacterItemPackageNormal);
        BAHAMUT_REQUIRE(peerNormal != nullptr, "kill wear peer must own Normal inventory");
        peerNormal->items.push_back(peerItem);
        peerCharacter.activeEquipment.entries = { { 0U, peerItem.serverItemId, peerItem.itemId, peerNormal->items.size() - 1U } };
        dbInterface.db.AddCharacter(std::move(peerCharacter));
        auto              zones = MakeZoneRegistry();
        FakeMapLuaRuntime lua;
        MapLuaItemEntry   catalog;
        catalog.itemId         = item.itemId;
        catalog.durability     = 2405U;
        catalog.equipmentLevel = 17;
        lua.itemData           = catalog;
        SeededMapRuntime runtime(zones, lua);
        runtime.SetLevelGrowth(MakeTestLevelGrowth());
        PrimeLoggedInRuntime(runtime);
        BAHAMUT_REQUIRE(runtime.ProcessSessionBegin({ 0x200U, true }).Succeeded(), "party peer must be admitted");
        auto* killer = runtime.Sessions().GetSession(0x100U);
        auto* peer   = runtime.Sessions().GetSession(0x200U);
        BAHAMUT_REQUIRE((killer != nullptr && peer != nullptr), "party members must exist");
        killer->currentParty        = MapPartyState{ 0x8000000100000001ULL, 0x100U, { 0x100U, 0x200U }, false, false };
        peer->character->position   = killer->character->position;
        const auto killerGeneration = killer->registrationGeneration;
        const auto peerGeneration   = peer->registrationGeneration;
        static_cast<void>(runtime.ProcessDrainPendingSends(0x100U));
        static_cast<void>(runtime.ProcessDrainPendingSends(0x200U));
        bool       wearSaved       = false;
        const auto afterWearCommit = [&]
        {
            wearSaved = true;
            if (owner == Owner::Erased)
            {
                bahamut::ipc::SessionEnd end;
                end.sessionId                   = 0x200U;
                end.worldRegistrationGeneration = peer->worldRegistrationGeneration;
                BAHAMUT_REQUIRE(runtime.Sessions().ApplySessionEnd(end).Succeeded(), "retained EXP peer must end");
            }
            else if (owner == Owner::Replaced)
            {
                BAHAMUT_REQUIRE(runtime.ProcessSessionBegin({ 0x200U, true }).Succeeded(), "EXP replacement must load");
                auto* replacement = runtime.Sessions().GetSession(0x200U);
                BAHAMUT_REQUIRE((replacement == peer && replacement->registrationGeneration != peerGeneration), "EXP peer must reuse its address with new identity");
                replacement->character->classExperience.thm       = 777U;
                replacement->character->classLevels.thm           = 20U;
                replacement->character->parameters.mainSkillLevel = 20U;
                replacement->character->parameters.hp             = 73U;
                replacement->experienceChain.stage                = 7U;
                static_cast<void>(runtime.ProcessDrainPendingSends(0x200U));
            }
        };
        dbInterface.db.onNextRealQuery(std::string(kUpdateItemDurabilitySql), [&]
                                       {
                                           dbInterface.db.onNextRealQuery(std::string(kUpdateItemDurabilitySql), [&]
                                                                          {
                                                                              dbInterface.db.onNextCommit(afterWearCommit, owner == Owner::Uncertain);
                                                                          });
                                       });
        auto& mob   = runtime.Mobs().GetOrCreate(0x550U);
        mob.actorId = 0x550U;
        mob.classId = 2100509U;
        mob.level   = 17U;
        mob.hpMax = mob.hp = 50U;
        mob.position       = killer->character->position;
        mob.zoneId         = killer->zoneId;
        mob.isHostile      = false;
        mob.allegiance     = kEnemyTargetingAllegiance;
        BAHAMUT_REQUIRE(runtime.DamageMob(0x550U, 0x100U, 50U).Succeeded(), "real lethal damage must distribute party EXP");
        BAHAMUT_REQUIRE(wearSaved, "kill distribution must reach normal wear SQL");
        killer = runtime.Sessions().GetSession(0x100U);
        BAHAMUT_REQUIRE((killer != nullptr && killer->registrationGeneration == killerGeneration && killer->character->classExperience.thm > 0U), "still-current eligible participant must apply EXP");
        const auto* currentPeer = runtime.Sessions().GetSession(0x200U);
        if (owner == Owner::Erased)
        {
            BAHAMUT_REQUIRE(currentPeer == nullptr, "erased candidate must not be restored by EXP application");
        }
        else if (owner == Owner::Replaced)
        {
            BAHAMUT_REQUIRE((currentPeer != nullptr && currentPeer->registrationGeneration != peerGeneration), "EXP replacement must retain its generation");
            BAHAMUT_REQUIRE((currentPeer->character->classExperience.thm == 777U && currentPeer->character->classLevels.thm == 20U && currentPeer->character->parameters.mainSkillLevel == 20U && currentPeer->character->parameters.hp == 73U && currentPeer->experienceChain.stage == 7U), "retained EXP candidate must not overwrite replacement progress or pools");
            const auto pending     = runtime.ProcessDrainPendingSends(0x200U);
            const auto expProperty = "charaWork.battleSave.skillPoint[" + std::to_string(static_cast<std::uint8_t>(bahamut::ClassId::Thm) - 1U) + "]";
            BAHAMUT_REQUIRE(std::none_of(pending.clientSends.begin(), pending.clientSends.end(), [&](const auto& packet)
                                         {
                                             return FindProperty(packet, expProperty).has_value();
                                         }),
                            "old EXP projection must not reach replacement");
        }
        else
        {
            BAHAMUT_REQUIRE((currentPeer != nullptr && currentPeer->registrationGeneration == peerGeneration && currentPeer->character->classExperience.thm > 0U), "same-generation peer must apply its EXP result");
            if (owner == Owner::Uncertain)
            {
                BAHAMUT_REQUIRE(currentPeer->airshipInventoryStatus == AirshipInventoryStatus::CacheResyncRequired, "consumed kill wear failure must retain reload authority");
                const auto saved = LoadCharacterCore(0x200U);
                BAHAMUT_REQUIRE((saved.Succeeded() && saved.character.has_value()), "saved kill wear must load");
                const auto* stored    = FindCharacterItemPackage(*saved.character, kCharacterItemPackageNormal);
                const auto  savedWear = std::ranges::find(stored->items, peerItem.serverItemId, &CharacterInventoryItem::serverItemId);
                BAHAMUT_REQUIRE((savedWear != stored->items.end() && savedWear->modifiers->spiritbind > 0U), "real uncertain kill must store spiritbind");
                const auto writes = dbInterface.db.callsMatching(kUpdateItemDurabilitySql).size();
                static_cast<void>(runtime.ProcessDrainPendingSends(0x200U));
                runtime.TickInventoryReload();
                currentPeer = runtime.Sessions().GetSession(0x200U);
                BAHAMUT_REQUIRE((currentPeer != nullptr && currentPeer->registrationGeneration == peerGeneration && currentPeer->airshipInventoryStatus == AirshipInventoryStatus::Current), "kill wear reload must release its matching owner");
                const auto* recoveredNormal = FindCharacterItemPackage(*currentPeer->character, kCharacterItemPackageNormal);
                const auto  recovered       = std::ranges::find(recoveredNormal->items, peerItem.serverItemId, &CharacterInventoryItem::serverItemId);
                BAHAMUT_REQUIRE((recovered != recoveredNormal->items.end() && recovered->modifiers->durability == savedWear->modifiers->durability && recovered->modifiers->spiritbind == savedWear->modifiers->spiritbind), "kill reload must install saved wear and spiritbind once");
                const auto publication = runtime.ProcessDrainPendingSends(0x200U);
                BAHAMUT_REQUIRE(CountOpcode(publication.clientSends, bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 1U, "kill wear reload must resync once");
                runtime.TickInventoryReload();
                BAHAMUT_REQUIRE((runtime.ProcessDrainPendingSends(0x200U).clientSends.empty() && dbInterface.db.callsMatching(kUpdateItemDurabilitySql).size() == writes), "terminal kill wear reload must neither publish nor wear twice");
            }
        }
    }
}

TEST_CASE("Broken gear gains no spiritbond from a kill", "[map][battle][inventory][database][map-runtime-battle-ko]")
{
    using namespace bahamut::map;

    struct SettingsRestore
    {
        MapSettings previous = ActiveMapSettings();

        ~SettingsRestore()
        {
            SetActiveMapSettings(previous);
        }
    } restore;

    auto settings              = restore.previous;
    settings.spiritbondEnabled = true;
    SetActiveMapSettings(settings);

    const std::uint32_t condition = GENERATE(0U, 1000U);
    CAPTURE(condition);
    auto character                = MakeCharacter();
    character.classLevels.thm     = 17U;
    character.classExperience.thm = 0U;
    CharacterInventoryItem item;
    item.serverItemId = 7100U;
    item.itemId       = 4030010U;
    item.quantity     = 1U;
    item.quality      = 1U;
    item.modifiers.emplace();
    item.modifiers->durability = condition;
    auto* normal               = FindCharacterItemPackage(character, kCharacterItemPackageNormal);
    REQUIRE(normal != nullptr);
    normal->items.push_back(item);
    character.activeEquipment.entries = { { 0U, item.serverItemId, item.itemId, normal->items.size() - 1U } };
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
    auto                                                      zones = MakeZoneRegistry();
    FakeMapLuaRuntime                                         lua;
    MapLuaItemEntry                                           catalog;
    catalog.itemId         = item.itemId;
    catalog.durability     = 2405U;
    catalog.equipmentLevel = 17;
    lua.itemData           = catalog;
    SeededMapRuntime runtime(zones, lua);
    runtime.SetLevelGrowth(MakeTestLevelGrowth());
    PrimeLoggedInRuntime(runtime);
    auto* killer = runtime.Sessions().GetSession(0x100U);
    REQUIRE(killer != nullptr);

    auto& mob   = runtime.Mobs().GetOrCreate(0x550U);
    mob.actorId = 0x550U;
    mob.classId = 2100509U;
    mob.level   = 17U;
    mob.hpMax = mob.hp = 50U;
    mob.position       = killer->character->position;
    mob.zoneId         = killer->zoneId;
    mob.allegiance     = kEnemyTargetingAllegiance;
    REQUIRE(runtime.DamageMob(0x550U, 0x100U, 50U).Succeeded());

    const auto* worn  = FindCharacterItemPackage(*runtime.Sessions().GetSession(0x100U)->character, kCharacterItemPackageNormal);
    const auto  found = std::ranges::find(worn->items, item.serverItemId, &CharacterInventoryItem::serverItemId);
    REQUIRE(found != worn->items.end());
    CHECK((found->modifiers->spiritbind > 0U) == (condition > 0U));
}

TEST_CASE("Normal lethal damage stops after killer registration loss", "[map][battle][inventory][database][map-runtime-battle-ko]")
{
    using namespace bahamut::map;
    enum class Path
    {
        Direct,
        Spikes,
        Counter,
        Vengeance
    };
    for (const auto [erase, path] : { std::pair{ false, Path::Direct }, std::pair{ true, Path::Direct }, std::pair{ false, Path::Spikes }, std::pair{ true, Path::Spikes }, std::pair{ false, Path::Counter }, std::pair{ true, Path::Counter }, std::pair{ false, Path::Vengeance }, std::pair{ true, Path::Vengeance } })
    {
        auto character                = MakeCharacter();
        character.classLevels.thm     = 17U;
        character.classExperience.thm = 0U;
        character.restBonus           = 0U;
        auto* normal                  = FindCharacterItemPackage(character, kCharacterItemPackageNormal);
        BAHAMUT_REQUIRE(normal != nullptr, "retained killer must have Normal inventory");
        CharacterInventoryItem item;
        item.serverItemId = 7100U;
        item.itemId       = 4030010U;
        item.quantity = item.quality = 1U;
        item.modifiers.emplace();
        item.modifiers->durability = 1000U;
        normal->items.push_back(item);
        character.activeEquipment.entries = { { 0U, item.serverItemId, item.itemId, normal->items.size() - 1U } };
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
        auto                                                      zones = MakeZoneRegistry();
        FakeMapLuaRuntime                                         lua;
        MapLuaItemEntry                                           catalog;
        catalog.itemId         = item.itemId;
        catalog.durability     = 2405U;
        catalog.equipmentLevel = 17;
        lua.itemData           = catalog;
        SeededMapRuntime runtime(zones, lua);
        runtime.SetLevelGrowth(MakeTestLevelGrowth());
        PrimeLoggedInRuntime(runtime);
        auto* killer = runtime.Sessions().GetSession(0x100U);
        BAHAMUT_REQUIRE((killer != nullptr && killer->character.has_value()), "retained killer must load");
        killer->SetHp(killer->HpMax());
        if (path == Path::Spikes)
        {
            killer->actorModifiers.push_back({ killer->ActorId(), 52U, 50 });
        }
        else if (path == Path::Counter)
        {
            killer->actorModifiers.push_back({ killer->ActorId(), 145U, 100 });
            killer->actorModifiers.push_back({ killer->ActorId(), 58U, 50 });
        }
        else if (path == Path::Vengeance)
        {
            StatusEffect vengeance;
            vengeance.id = ToEffectId(223250U);
            killer->statusEffects.Add(vengeance);
        }
        const auto generation = killer->registrationGeneration;
        auto&      mob        = runtime.Mobs().GetOrCreate(0x550U);
        mob.actorId           = 0x550U;
        mob.classId           = 2100509U;
        mob.level             = 17U;
        mob.hpMax = mob.hp = 50U;
        mob.position       = killer->character->position;
        mob.zoneId         = killer->zoneId;
        mob.isHostile      = false;
        mob.allegiance     = kEnemyTargetingAllegiance;
        bool wearSaved     = false;
        dbInterface.db.onNextRealQuery(std::string(kUpdateItemDurabilitySql), [&]
                                       {
                                           dbInterface.db.onNextCommit([&]
                                                                       {
                                                                           wearSaved = true;
                                                                           if (erase)
                                                                           {
                                                                               bahamut::ipc::SessionEnd end;
                                                                               end.sessionId                   = 0x100U;
                                                                               end.worldRegistrationGeneration = killer->worldRegistrationGeneration;
                                                                               BAHAMUT_REQUIRE(runtime.Sessions().ApplySessionEnd(end).Succeeded(), "retained killer must end");
                                                                           }
                                                                           else
                                                                           {
                                                                               BAHAMUT_REQUIRE(runtime.ProcessSessionBegin({ 0x100U, true }).Succeeded(), "replacement killer must load");
                                                                               auto* replacement = runtime.Sessions().GetSession(0x100U);
                                                                               BAHAMUT_REQUIRE((replacement == killer && replacement->registrationGeneration != generation), "killer replacement must reuse its address with new identity");
                                                                               replacement->character->parameters.hp       = 73U;
                                                                               replacement->character->classExperience.thm = 777U;
                                                                               static_cast<void>(runtime.ProcessDrainPendingSends(0x100U));
                                                                           }
                                                                       });
                                       });
        std::vector<bahamut::protocol::SubPacket> sends;
        if (path == Path::Direct)
        {
            const auto result = runtime.DamageMob(0x550U, 0x100U, 50U);
            BAHAMUT_REQUIRE((!result.Succeeded() && result.error == MapMobDamageError::OwnerLost), "lethal continuation must report owner loss");
            sends = result.clientSends;
        }
        else
        {
            const auto result = runtime.DamagePlayer(0x100U, 0x550U, path == Path::Vengeance ? 98U : 1U, 1000U, DamageActionType::AutoAttack, false, 1U, false, true, false, false);
            BAHAMUT_REQUIRE((!result.Succeeded() && result.error == MapPlayerDamageError::MissingSession), "retaliation must report the missing owner before using it again");
            sends = result.clientSends;
        }
        BAHAMUT_REQUIRE(wearSaved, "lethal damage must reach retained-killer wear SQL");
        BAHAMUT_REQUIRE((sends.empty() && mob.hp == 50U && mob.experienceAwardedGeneration == mob.registrationGeneration), "owner loss must stop old lethal continuation without paying EXP twice");
        const auto* current = runtime.Sessions().GetSession(0x100U);
        if (erase)
        {
            BAHAMUT_REQUIRE(current == nullptr, "erased killer must remain absent");
        }
        else
        {
            BAHAMUT_REQUIRE((current != nullptr && current->registrationGeneration != generation && current->character->parameters.hp == 73U && current->character->classExperience.thm == 777U), "old lethal continuation must not alter replacement state");
            BAHAMUT_REQUIRE(runtime.ProcessDrainPendingSends(0x100U).clientSends.empty(), "replacement must receive no old kill or EXP publication");
        }
    }
}

namespace
{

enum class OwnerLossSite
{
    GenericResolution,
    AutoAttack,
    TickResolution,
    PendingDrain,
    PacketResolution
};

// A lethal player command or swing whose kill wear replaces or closes the
// killer must stop before using the old session again and report the loss.
void RunBattleKillerRegistrationLoss(const OwnerLossSite site)
{
    using namespace bahamut::map;
    constexpr std::uint16_t kSpellCommandId = 27313U;
    for (const bool erase : { false, true })
    {
        auto character                = MakeCharacter();
        character.classLevels.thm     = 17U;
        character.classExperience.thm = 0U;
        character.restBonus           = 0U;
        auto* normal                  = FindCharacterItemPackage(character, kCharacterItemPackageNormal);
        BAHAMUT_REQUIRE(normal != nullptr, "retained killer must have Normal inventory");
        CharacterInventoryItem item;
        item.serverItemId = 7100U;
        item.itemId       = 4030010U;
        item.quantity = item.quality = 1U;
        item.modifiers.emplace();
        item.modifiers->durability = 1000U;
        normal->items.push_back(item);
        character.activeEquipment.entries = { { 0U, item.serverItemId, item.itemId, normal->items.size() - 1U } };
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
        auto                                                      zones = MakeZoneRegistry();
        FakeMapLuaRuntime                                         lua;
        MapLuaItemEntry                                           catalog;
        catalog.itemId           = item.itemId;
        catalog.durability       = 2405U;
        catalog.equipmentLevel   = 17;
        lua.itemData             = catalog;
        lua.scriptedBattleDamage = site != OwnerLossSite::GenericResolution;
        SeededMapRuntime runtime(zones, lua);
        runtime.SetLevelGrowth(MakeTestLevelGrowth());
        PrimeLoggedInRuntime(runtime);
        auto* killer = runtime.Sessions().GetSession(0x100U);
        BAHAMUT_REQUIRE((killer != nullptr && killer->character.has_value()), "retained killer must load");
        killer->SetHp(killer->HpMax());
        killer->character->actorState       = bahamut::protocol::map::kSetActorStateActive;
        killer->character->parameters.mp    = 100U;
        killer->character->parameters.mpMax = 100U;
        const auto generation               = killer->registrationGeneration;
        auto&      mob                      = runtime.Mobs().GetOrCreate(0x550U);
        mob.actorId                         = 0x550U;
        mob.classId                         = 2100509U;
        mob.level                           = 17U;
        mob.hpMax                           = 50U;
        mob.hp                              = 1U;
        mob.position                        = killer->character->position;
        mob.zoneId                          = killer->zoneId;
        mob.isHostile                       = true;
        mob.allegiance                      = kEnemyTargetingAllegiance;
        bool wearSaved                      = false;
        dbInterface.db.onNextRealQuery(std::string(kUpdateItemDurabilitySql), [&]
                                       {
                                           dbInterface.db.onNextCommit([&]
                                                                       {
                                                                           wearSaved = true;
                                                                           if (erase)
                                                                           {
                                                                               bahamut::ipc::SessionEnd end;
                                                                               end.sessionId                   = 0x100U;
                                                                               end.worldRegistrationGeneration = killer->worldRegistrationGeneration;
                                                                               BAHAMUT_REQUIRE(runtime.Sessions().ApplySessionEnd(end).Succeeded(), "retained killer must end");
                                                                           }
                                                                           else
                                                                           {
                                                                               BAHAMUT_REQUIRE(runtime.ProcessSessionBegin({ 0x100U, true }).Succeeded(), "replacement killer must load");
                                                                               auto* replacement = runtime.Sessions().GetSession(0x100U);
                                                                               BAHAMUT_REQUIRE((replacement == killer && replacement->registrationGeneration != generation), "killer replacement must reuse its address with new identity");
                                                                               replacement->character->parameters.hp       = 73U;
                                                                               replacement->character->parameters.tp       = 0U;
                                                                               replacement->character->classExperience.thm = 777U;
                                                                               static_cast<void>(runtime.ProcessDrainPendingSends(0x100U));
                                                                           }
                                                                       });
                                       });
        MapBattleCommandTickResult result;
        if (site == OwnerLossSite::PacketResolution)
        {
            // A weaponskill EventStart resolves inside the packet handler.
            constexpr std::uint16_t kPacketCommandId = 27150U;
            killer->character->parameters.tp         = 2000U;
            killer->currentTarget                    = mob.actorId;
            BattleCommandSpec weaponskill;
            weaponskill.commandType = BattleCommandType::WeaponSkill;
            weaponskill.scriptName  = "actions/weaponskills/fast_blade";
            runtime.BattleCommands().Register(kPacketCommandId, weaponskill);
            runtime.Commands().availabilityIndex.Add(bahamut::ClassId::Thm, 1U, kPacketCommandId);
            const auto eventStart = BuildEventStartPacket(
                0x100U, 0x100U, kStaticActorIdBase | kPacketCommandId, 0, 0, 0, "commandDefault", { 0x0F });
            BAHAMUT_REQUIRE(eventStart.has_value(), "weaponskill EventStart packet must build");
            const MapRuntimeResult packetResult = ProcessClientPacket(runtime, *eventStart);
            result.error                        = packetResult.error == MapRuntimeError::MissingSession ? MapBattleCommandTickError::MissingSession
                                                                                                        : MapBattleCommandTickError::None;
            result.clientSends                  = packetResult.clientSends;
        }
        else if (site == OwnerLossSite::AutoAttack)
        {
            BAHAMUT_REQUIRE(runtime.EngagePlayer(0x100U, mob.actorId).Succeeded(), "killer must engage the mob");
            result = runtime.TickBattleCommandsAt(0x100U, killer->activeBattleCommand.LastAttackAt() + 100000U);
        }
        else if (site == OwnerLossSite::PendingDrain)
        {
            // The in-flight spell hits a sturdy mob; the buffered weaponskill then kills.
            constexpr std::uint16_t kPendingCommandId = 11001U;
            auto&                   sturdy            = runtime.Mobs().GetOrCreate(0x551U);
            sturdy.actorId                            = 0x551U;
            sturdy.classId                            = 2100509U;
            sturdy.level                              = 17U;
            sturdy.hp = sturdy.hpMax         = 100000U;
            sturdy.position                  = killer->character->position;
            sturdy.zoneId                    = killer->zoneId;
            sturdy.isHostile                 = true;
            sturdy.allegiance                = kEnemyTargetingAllegiance;
            killer->zoneInComplete           = true;
            killer->updatesLocked            = false;
            killer->character->parameters.tp = 2000U;
            BattleCommandSpec spell;
            spell.commandType   = BattleCommandType::Magic;
            spell.scriptName    = "actions/spells/thunder";
            spell.animationId   = 0x010011F7U;
            spell.basePotency   = 100U;
            spell.recastSeconds = 6U;
            spell.range         = 20U;
            spell.rangeHeight   = 10U;
            spell.castType      = 2U;
            spell.castTimeMs    = 2000U;
            runtime.BattleCommands().Register(kSpellCommandId, spell);
            BattleCommandSpec weaponskill;
            weaponskill.commandType = BattleCommandType::WeaponSkill;
            weaponskill.scriptName  = "actions/weaponskills/whirlwind";
            weaponskill.mainTarget  = 768U;
            runtime.BattleCommands().Register(kPendingCommandId, weaponskill);
            runtime.Commands().availabilityIndex.Add(bahamut::ClassId::Thm, 1U, kPendingCommandId);
            const auto started = runtime.ProcessCommandRequest(0x100U, kSpellCommandId, sturdy.actorId, 1000U);
            BAHAMUT_REQUIRE((started.Succeeded() && started.admission == MapBattleCommandAdmission::Started), "the in-flight spell must start");
            const auto buffered = runtime.ProcessCommandRequest(0x100U, kPendingCommandId, mob.actorId, 1500U);
            BAHAMUT_REQUIRE((buffered.Succeeded() && buffered.admission == MapBattleCommandAdmission::Buffered), "the lethal weaponskill must wait behind the spell");
            // The spell's result floor holds the waiting input until 4000.
            const auto spellTick = runtime.TickBattleCommandsAt(0x100U, 3000U);
            BAHAMUT_REQUIRE((spellTick.Succeeded() && !wearSaved && killer->activeBattleCommand.HasPendingPlayerCommand()), "the spell must resolve without draining the lethal input");
            result = runtime.TickBattleCommandsAt(0x100U, 4000U);
        }
        else
        {
            BattleCommandSpec spec;
            spec.commandType   = BattleCommandType::Magic;
            spec.scriptName    = site == OwnerLossSite::GenericResolution ? std::string{} : std::string("actions/spells/thunder");
            spec.animationId   = 0x010011F7U;
            spec.basePotency   = 100U;
            spec.recastSeconds = 6U;
            spec.range         = 20U;
            spec.rangeHeight   = 10U;
            spec.castType      = 2U;
            runtime.BattleCommands().Register(kSpellCommandId, spec);
            BAHAMUT_REQUIRE(runtime.CastBattleCommand(0x100U, kSpellCommandId, mob.actorId, 0U).Succeeded(), "lethal spell must be admitted");
            result = runtime.TickBattleCommandsAt(0x100U, 100000U);
        }
        BAHAMUT_REQUIRE(wearSaved, "lethal resolution must reach retained-killer wear SQL");
        BAHAMUT_REQUIRE(result.error == MapBattleCommandTickError::MissingSession, "the old command must report its lost owner");
        BAHAMUT_REQUIRE((result.clientSends.empty() && result.crossSessionSends.empty()), "owner loss must publish nothing from the old command");
        BAHAMUT_REQUIRE((mob.hp == 1U && mob.experienceAwardedGeneration == mob.registrationGeneration), "owner loss must leave the mob alive without paying EXP twice");
        const auto* current = runtime.Sessions().GetSession(0x100U);
        if (erase)
        {
            BAHAMUT_REQUIRE(current == nullptr, "erased killer must remain absent");
        }
        else
        {
            BAHAMUT_REQUIRE((current != nullptr && current->registrationGeneration != generation && current->character->parameters.hp == 73U && current->character->parameters.tp == 0U && current->character->classExperience.thm == 777U), "old continuation must not alter replacement pools or EXP");
            BAHAMUT_REQUIRE(runtime.ProcessDrainPendingSends(0x100U).clientSends.empty(), "replacement must receive no old command publication");
        }
    }
}

} // namespace

TEST_CASE("Generic resolution stops after killer registration loss", "[map][battle][inventory][database][map-runtime-battle-ko]")
{
    RunBattleKillerRegistrationLoss(OwnerLossSite::GenericResolution);
}

TEST_CASE("Auto-attack hits stop after killer registration loss", "[map][battle][autoattack][inventory][database][map-runtime-battle-ko]")
{
    RunBattleKillerRegistrationLoss(OwnerLossSite::AutoAttack);
}

TEST_CASE("Battle tick reports resolver owner loss", "[map][battle][inventory][database][map-runtime-battle-ko]")
{
    RunBattleKillerRegistrationLoss(OwnerLossSite::TickResolution);
}

TEST_CASE("Buffered command drain reports resolver owner loss", "[map][battle][inventory][database][map-runtime-battle-ko]")
{
    RunBattleKillerRegistrationLoss(OwnerLossSite::PendingDrain);
}

TEST_CASE("Packet command resolution reports owner loss", "[map][battle][inventory][database][map-runtime-battle-ko]")
{
    RunBattleKillerRegistrationLoss(OwnerLossSite::PacketResolution);
}

// The helpers defined in this file are used by this domain only, so they
// carry internal linkage; anything a second domain needs lives in
// map_runtime_tests_common.h instead of being copied here.

TEST_CASE("Damage to zero HP puts a player into KO", "[map][map-runtime-battle-ko]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "primed session and character should exist");
    session->character->parameters.hp    = 50;
    session->character->parameters.hpMax = 100;

    bahamut::map::MapPlayerDamageResult survives =
        runtime.DamagePlayer(0x100, 0x200, 20, 1000);
    const std::uint16_t                 hpAfterSurvives    = session->character->parameters.hp;
    const bahamut::map::PlayerLifeState stateAfterSurvives = session->playerState;
    bahamut::map::MapPlayerDamageResult kills =
        runtime.DamagePlayer(0x100, 0x200, 999, 1500);

    BAHAMUT_REQUIRE(survives.Succeeded(), "damage that does not zero HP should succeed");
    BAHAMUT_REQUIRE(hpAfterSurvives == 30, "damage should saturate-subtract HP");
    BAHAMUT_REQUIRE(stateAfterSurvives == bahamut::map::PlayerLifeState::Normal, "non-fatal damage should keep playerState Normal");
    BAHAMUT_REQUIRE(kills.Succeeded(), "killing damage call should succeed");
    BAHAMUT_REQUIRE(session->character->parameters.hp == 0, "overkill damage should clamp HP to zero");
    BAHAMUT_REQUIRE(session->playerState == bahamut::map::PlayerLifeState::KO, "HP=0 should transition session to KO");
    BAHAMUT_REQUIRE(session->deathTimerMs == 60000U, "KO transition should arm 60s death timer");
    BAHAMUT_REQUIRE(session->koLastTickMs == 1500U, "KO transition should seed koLastTickMs with nowMillis");
}

TEST_CASE("A KO removes Synthesis Support and announces its loss", "[map][status][map-runtime-battle-ko]")
{
    constexpr std::uint32_t   kSynthesisSupport = 230001U;
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;
    runtime.SetStatusEffectCatalog(bahamut::map::LoadStatusEffectCatalog().catalog);

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    REQUIRE(session->character.has_value());
    const auto held = [&]
    {
        return std::any_of(session->character->statusEffects.begin(), session->character->statusEffects.end(), [](const auto& row)
                           {
                               return row.statusId == kSynthesisSupport;
                           });
    };
    REQUIRE(runtime.AddActorStatusEffect(session->sessionId, session->ActorId(), kSynthesisSupport, 1U, 0U, 3600U, 0U).Succeeded());
    REQUIRE(held());

    const auto killed = runtime.DamagePlayer(0x100, 0x200, 65535U, 1000U);
    REQUIRE(killed.Succeeded());
    REQUIRE(session->IsKO());
    CHECK_FALSE(held());
    CHECK(std::count_if(killed.clientSends.begin(), killed.clientSends.end(), [](const auto& packet)
                        {
                            return HasOpcode(packet, bahamut::protocol::MapServerOpcode::CommandResultX01) &&
                                   ReadUInt16At(packet.payload, 0x2E) == 30331U;
                        }) == 1);
}

TEST_CASE("Scripted zero HP puts a player into KO", "[map][map-runtime-battle-ko]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    REQUIRE((session != nullptr && session->character.has_value()));
    session->character->parameters.hp    = 50;
    session->character->parameters.hpMax = 100;

    const bahamut::map::EventRuntimeResult result = runtime.SetActorHp(0x100, 0);

    REQUIRE(result.Succeeded());
    CHECK(session->character->parameters.hp == 0);
    CHECK(session->playerState == bahamut::map::PlayerLifeState::KO);
    CHECK(session->deathTimerMs == 60000U);
    CHECK(session->character->actorState == bahamut::protocol::map::kSetActorStateDead);
    CHECK(std::any_of(
        result.clientSends.begin(),
        result.clientSends.end(),
        [](const bahamut::protocol::SubPacket& packet)
        {
            return HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorState);
        }));

    session->deathTimerMs = 1000U;
    REQUIRE(runtime.SetActorHp(0x100, 0).Succeeded());
    CHECK(session->deathTimerMs == 1000U);
}

TEST_CASE("Scripted KO sends peers only the death state", "[map][map-runtime-battle-ko]")
{
    using namespace bahamut::map;
    using bahamut::protocol::MapServerOpcode;
    const bool                                                party   = GENERATE(false, true);
    const auto                                                protect = static_cast<std::uint32_t>(bahamut::StatusEffect::Protect);
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(MakeCharacter());
    auto                                                      zones = MakeZoneRegistry();
    SeededMapRuntime                                          runtime(zones);
    auto                                                      catalog = LoadStatusEffectCatalog();
    REQUIRE((catalog.catalog.FindFlags(protect) & status_effect_flag::kLostOnDeath) != 0U);
    runtime.SetStatusEffectCatalog(std::move(catalog.catalog));
    PrimeLoggedInRuntime(runtime);
    PrimeSecondSession(dbInterface.db, runtime, 0x200U);
    REQUIRE(EstablishPeerVisibilityPair(runtime, 0x100U, 0x200U));

    auto* victim = runtime.Sessions().GetSession(0x100U);
    auto* peer   = runtime.Sessions().GetSession(0x200U);
    REQUIRE((victim != nullptr && peer != nullptr));
    victim->character->parameters.hp = 50U;
    REQUIRE(runtime.AddActorStatusEffect(0x100U, victim->ActorId(), protect, 1U, 0U, 300U, 0U).Succeeded());
    if (party)
    {
        victim->currentParty = MapPartyState{ 0x8000000100000001ULL, 0x100U, { 0x100U, 0x200U }, false, false };
        peer->currentParty   = victim->currentParty;
    }
    static_cast<void>(runtime.ProcessDrainPendingSends(0x200U));

    const auto killed = runtime.SetActorHp(0x100U, 0U);
    REQUIRE(killed.Succeeded());
    REQUIRE(victim->IsKO());
    const auto received = runtime.ProcessDrainPendingSends(0x200U).clientSends;
    const auto count    = [](const std::vector<bahamut::protocol::SubPacket>& packets, const MapServerOpcode opcode)
    {
        return std::count_if(packets.begin(), packets.end(), [opcode](const bahamut::protocol::SubPacket& packet)
                             {
                                 return HasOpcode(packet, opcode);
                             });
    };

    CHECK(count(received, MapServerOpcode::SetActorState) == 1);
    CHECK(count(killed.clientSends, MapServerOpcode::SetActorStatus) == 1);
    // The party fan-out carries the lost status once. A bystander gets no part of it.
    CHECK(count(received, MapServerOpcode::SetActorStatus) == (party ? 1 : 0));
    if (!party)
    {
        CHECK(received.size() == 3U);
    }
}

TEST_CASE("Immortal modifier clamps lethal damage", "[map][map-runtime-battle-ko]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime    = primed.runtime;
    bahamut::map::MapSession* session    = runtime.Sessions().GetSession(0x100);
    session->character->parameters.hp    = 100;
    session->character->parameters.hpMax = 100;
    session->actorModifiers.push_back({ session->character->id, 114, 1 });
    static_cast<void>(runtime.DamagePlayer(0x100, 0x200, 999, 1000));
    const bool lethalProtected = session->character->parameters.hp == 1 &&
                                 session->playerState == bahamut::map::PlayerLifeState::Normal;
    static_cast<void>(runtime.DamagePlayer(0x100, 0x200, 10, 1100));
    const bool nonlethalApplied = session->character->parameters.hp == 1;
    session->actorModifiers.clear();
    session->character->parameters.hp = 100;
    static_cast<void>(runtime.DamagePlayer(0x100, 0x200, 999, 1200));
    BAHAMUT_REQUIRE(lethalProtected, "modifier 114 should clamp lethal damage to HP 1");
    BAHAMUT_REQUIRE(nonlethalApplied, "modifier 114 should preserve HP on already-minimum target");
    BAHAMUT_REQUIRE(session->playerState == bahamut::map::PlayerLifeState::KO, "damage should KO after modifier 114 is removed");
}

TEST_CASE("Ticking a KO player decrements the KO timer", "[map][map-runtime-battle-ko]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::MapSession* session    = runtime.Sessions().GetSession(0x100);
    session->character->parameters.hp    = 5;
    session->character->parameters.hpMax = 100;

    static_cast<void>(runtime.DamagePlayer(0x100, 0x200, 999, 1000));

    bahamut::map::MapPlayerKOTickResult after1s =
        runtime.TickPlayerKOAt(0x100, 2000);
    bahamut::map::MapPlayerKOTickResult after2s =
        runtime.TickPlayerKOAt(0x100, 4000);
    bahamut::map::MapPlayerKOTickResult afterExpiry =
        runtime.TickPlayerKOAt(0x100, 1000000);

    BAHAMUT_REQUIRE((after1s.Succeeded() && after2s.Succeeded() && afterExpiry.Succeeded()), "TickPlayerKOAt calls should succeed for KO'd session");
    BAHAMUT_REQUIRE(session->playerState == bahamut::map::PlayerLifeState::KO, "KO state should persist across ticks");
    BAHAMUT_REQUIRE(session->deathTimerMs == 0U, "death timer should drain to zero after well over 60s elapsed");
    BAHAMUT_REQUIRE(session->koLastTickMs == 1000000U, "TickPlayerKOAt should update koLastTickMs each call");
}

TEST_CASE("KO state blocks battle commands", "[map][map-runtime-battle-ko]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    session->isAutoAttackEnabled      = true;
    session->attackTarget             = 0x300U;
    session->playerState              = bahamut::map::PlayerLifeState::KO;
    session->deathTimerMs             = 60000U;

    bahamut::map::MapBattleCommandTickResult tickResult =
        runtime.TickBattleCommandsAt(0x100, 10000);

    BAHAMUT_REQUIRE(tickResult.Succeeded(), "TickBattleCommandsAt should report success for KO'd session");
    BAHAMUT_REQUIRE(tickResult.clientSends.empty(), "KO'd session should not emit any battle command sends");
}

TEST_CASE("Lethal damage to a player emits the dead actor state", "[map][map-runtime-battle-ko]")
{
    for (const auto priorState : { bahamut::protocol::map::kSetActorStatePassive,
                                   bahamut::protocol::map::kSetActorStateMounted })
    {
        PrimedMapRuntime          primed(MakeCharacter());
        bahamut::map::MapRuntime& runtime = primed.runtime;

        bahamut::map::MapSession* session    = runtime.Sessions().GetSession(0x100);
        session->character->parameters.hp    = 5;
        session->character->parameters.hpMax = 100;
        session->character->actorState       = static_cast<std::uint16_t>(priorState);

        bahamut::map::MapPlayerDamageResult damageResult =
            runtime.DamagePlayer(0x100, 0x200, 999, 1000);

        BAHAMUT_REQUIRE(damageResult.Succeeded(), "DamagePlayer should succeed on Passive and Mounted sessions");
        BAHAMUT_REQUIRE(session->playerState == bahamut::map::PlayerLifeState::KO, "HP=0 should transition session to KO");
        BAHAMUT_REQUIRE(session->character->actorState == bahamut::protocol::map::kSetActorStateDead, "KO transition should flip actorState to Dead");
        BAHAMUT_REQUIRE(damageResult.clientSends.size() == 3, "KO transition should emit one SetActorState and its flush companions");
        BAHAMUT_REQUIRE(HasOpcode(damageResult.clientSends[0], bahamut::protocol::MapServerOpcode::SetActorState), "KO transition wire packet should be SetActorState");
        BAHAMUT_REQUIRE((HasOpcode(damageResult.clientSends[1], bahamut::protocol::MapServerOpcode::CommandResultX00) && HasOpcode(damageResult.clientSends[2], bahamut::protocol::MapServerOpcode::CommandResultX01) && ReadUInt32At(damageResult.clientSends[2].payload, 0x28) == session->ActorId() && ReadUInt16At(damageResult.clientSends[2].payload, 0x24) == 21001), "lethal damage should flush the saved dead state on one self row");
        BAHAMUT_REQUIRE(runtime.DamagePlayer(0x100, 0x200, 1, 1100).clientSends.empty(), "damage to an already dead player should not repeat the state flush");
    }
}

TEST_CASE("Reviving a player after KO restores state and HP", "[map][map-runtime-battle-ko]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    session->character->parameters.hp = 5;
    session->character->actorState =
        bahamut::protocol::map::kSetActorStatePassive;

    static_cast<void>(runtime.DamagePlayer(0x100, 0x200, 999, 1000));
    BAHAMUT_REQUIRE(session->playerState == bahamut::map::PlayerLifeState::KO, "precondition: DamagePlayer should land KO");

    bahamut::map::MapPlayerReviveResult reviveResult =
        runtime.RevivePlayer(0x100);

    BAHAMUT_REQUIRE(reviveResult.Succeeded(), "RevivePlayer should succeed on a KO'd session");
    BAHAMUT_REQUIRE(session->playerState == bahamut::map::PlayerLifeState::Normal, "revive should restore Normal life state");
    BAHAMUT_REQUIRE(session->character->parameters.hp == session->character->parameters.hpMax, "revive should restore HP to hpMax");
    BAHAMUT_REQUIRE(session->deathTimerMs == 0U, "revive should clear the death timer");
    BAHAMUT_REQUIRE(session->koLastTickMs == 0U, "revive should clear koLastTickMs");
    BAHAMUT_REQUIRE(session->character->actorState == bahamut::protocol::map::kSetActorStatePassive, "revive should flip actorState back to Passive");
    BAHAMUT_REQUIRE(!reviveResult.clientSends.empty(), "revive should emit at least one wire packet");
    BAHAMUT_REQUIRE(HasOpcode(reviveResult.clientSends[0], bahamut::protocol::MapServerOpcode::SetActorState), "first revive wire packet should be SetActorState");
    CHECK(RegainedRows(reviveResult.clientSends) == 0U);
}

TEST_CASE("A dead player refuses state changes and engage", "[map][map-runtime-battle-ko]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::MapSession* session    = runtime.Sessions().GetSession(0x100);
    session->character->parameters.hp    = 5;
    session->character->parameters.hpMax = 100;
    session->character->actorState =
        bahamut::protocol::map::kSetActorStatePassive;

    static_cast<void>(runtime.DamagePlayer(0x100, 0x200, 999, 1000));
    BAHAMUT_REQUIRE((session->playerState == bahamut::map::PlayerLifeState::KO && session->character->actorState == bahamut::protocol::map::kSetActorStateDead), "precondition: KO player should be in the Dead state");

    bahamut::map::EventRuntimeResult stateResult =
        runtime.ChangePlayerState(0x100, bahamut::protocol::map::kSetActorStatePassive);
    const bool stateRefused = stateResult.Succeeded() && session->character->actorState == bahamut::protocol::map::kSetActorStateDead && stateResult.clientSends.empty();

    bahamut::map::EventRuntimeResult engageResult =
        runtime.EngagePlayer(0x100, 0x200);
    const bool engageRefused = engageResult.Succeeded() && session->character->actorState == bahamut::protocol::map::kSetActorStateDead && session->currentTarget != 0x200U && engageResult.clientSends.empty();

    bahamut::map::MapPlayerReviveResult reviveResult  = runtime.RevivePlayer(0x100);
    const bool                          reviveAllowed = reviveResult.Succeeded() && session->character->actorState ==
                                                                                        bahamut::protocol::map::kSetActorStatePassive;

    BAHAMUT_REQUIRE(stateRefused, "ChangeState on a KO player should be a no-op leaving Dead state");
    BAHAMUT_REQUIRE(engageRefused, "Engage on a KO player should be refused leaving Dead state");
    BAHAMUT_REQUIRE(reviveAllowed, "revive should still take the player out of the Dead state");
}

TEST_CASE("Reviving a player in a normal session is a no-op", "[map][map-runtime-battle-ko]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::MapSession* session    = runtime.Sessions().GetSession(0x100);
    session->character->parameters.hp    = 70;
    session->character->parameters.hpMax = 100;

    bahamut::map::MapPlayerReviveResult reviveResult =
        runtime.RevivePlayer(0x100);

    BAHAMUT_REQUIRE(reviveResult.Succeeded(), "RevivePlayer should silently succeed for a Normal session");
    BAHAMUT_REQUIRE(reviveResult.clientSends.empty(), "RevivePlayer should not emit wire packets when nothing changed");
    BAHAMUT_REQUIRE(session->playerState == bahamut::map::PlayerLifeState::Normal, "Normal session state should be unchanged");
    BAHAMUT_REQUIRE(session->character->parameters.hp == 70, "Normal session HP should be unchanged");
}

static void InstallAetheryteSpawns(
    bahamut::map::MapRuntime&                 runtime,
    std::vector<bahamut::map::AetheryteSpawn> spawns)
{
    bahamut::map::AetheryteSpawnRegistryBuildResult result =
        bahamut::map::BuildAetheryteSpawnRegistry(spawns);
    if (result.registry.has_value())
    {
        runtime.SetAetheryteSpawns(std::move(*result.registry));
    }
}

static bahamut::map::AetheryteSpawn MakeAetheryteSpawn(
    std::uint32_t aetheryteId,
    std::uint32_t zoneId,
    double        x = 100.000,
    double        y = 0.000,
    double        z = -50.0)
{
    bahamut::map::AetheryteSpawn spawn;
    spawn.aetheryteId       = aetheryteId;
    spawn.zoneId            = zoneId;
    spawn.position.x        = x;
    spawn.position.y        = y;
    spawn.position.z        = z;
    spawn.position.rotation = 0.000;
    return spawn;
}

TEST_CASE("Reviving a player warps to the homepoint in the same zone", "[map][map-runtime-battle-ko]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    InstallAetheryteSpawns(runtime, {
                                        MakeAetheryteSpawn(1280001U, 23001U, 250.0, 5.0, -125.0),
                                    });

    bahamut::map::MapSession* session    = runtime.Sessions().GetSession(0x100);
    session->character->parameters.hp    = 5;
    session->character->parameters.hpMax = 100;
    session->character->homepoint        = 1280001U;
    session->character->actorState =
        bahamut::protocol::map::kSetActorStatePassive;

    static_cast<void>(runtime.DamagePlayer(0x100, 0x200, 999, 1000));
    BAHAMUT_REQUIRE(session->playerState == bahamut::map::PlayerLifeState::KO, "precondition: DamagePlayer should land KO");

    bahamut::map::MapPlayerReviveResult reviveResult =
        runtime.RevivePlayer(0x100);

    BAHAMUT_REQUIRE(reviveResult.Succeeded(), "RevivePlayer should succeed for same-zone homepoint warp");
    BAHAMUT_REQUIRE(reviveResult.warpKind == bahamut::map::MapPlayerReviveWarpKind::SameZone, "warpKind should be SameZone");
    BAHAMUT_REQUIRE(reviveResult.warpAetheryteId == 1280001U, "warpAetheryteId should be 1280001");
    BAHAMUT_REQUIRE(reviveResult.warpZoneId == 23001U, "warpZoneId should be 23001");
    BAHAMUT_REQUIRE(session->character->position.x == 250.0, "session position x should match aetheryte spawn");
    BAHAMUT_REQUIRE(session->character->position.z == -125.0, "session position z should match aetheryte spawn");
    BAHAMUT_REQUIRE(reviveResult.backendSends.empty(), "same-zone warp should not push backendSends");
    BAHAMUT_REQUIRE(reviveResult.clientSends.size() >= 2, "same-zone warp should add SetActorPosition packets to clientSends");
}

TEST_CASE("Reviving a player warps to the homepoint across zones", "[map][map-runtime-battle-ko]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    InstallAetheryteSpawns(runtime, {
                                        MakeAetheryteSpawn(1280001U, 230U, -407.0, 42.5, 337.0),
                                    });

    bahamut::map::MapSession* session    = runtime.Sessions().GetSession(0x100);
    session->character->parameters.hp    = 5;
    session->character->parameters.hpMax = 100;
    session->character->homepoint        = 1280001U;
    session->character->actorState =
        bahamut::protocol::map::kSetActorStatePassive;

    static_cast<void>(runtime.DamagePlayer(0x100, 0x200, 999, 1000));
    BAHAMUT_REQUIRE(session->playerState == bahamut::map::PlayerLifeState::KO, "precondition: DamagePlayer should land KO");

    bahamut::map::MapPlayerReviveResult reviveResult =
        runtime.RevivePlayer(0x100);

    BAHAMUT_REQUIRE(reviveResult.Succeeded(), "RevivePlayer should succeed for cross-zone homepoint warp");
    BAHAMUT_REQUIRE(reviveResult.warpKind == bahamut::map::MapPlayerReviveWarpKind::CrossZone, "warpKind should be CrossZone");
    BAHAMUT_REQUIRE(reviveResult.warpAetheryteId == 1280001U, "warpAetheryteId should be 1280001");
    BAHAMUT_REQUIRE(reviveResult.warpZoneId == 230U, "warpZoneId should be 230");
    BAHAMUT_REQUIRE(reviveResult.backendSends.size() == 1, "cross-zone warp should push exactly one WorldRequestZoneChange packet");
    BAHAMUT_REQUIRE(session->character->destinationZoneId == 230U, "session destination zone should be set to homepoint zone");
    BAHAMUT_REQUIRE(session->character->destinationSpawnType == 2U, "session destination spawn type should be 2 (aetheryte-teleport)");
}

TEST_CASE("Reviving a player falls back in place when the homepoint is zero", "[map][map-runtime-battle-ko]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    InstallAetheryteSpawns(runtime, {
                                        MakeAetheryteSpawn(1280001U, 23001U),
                                    });

    bahamut::map::MapSession* session    = runtime.Sessions().GetSession(0x100);
    session->character->parameters.hp    = 5;
    session->character->parameters.hpMax = 100;
    session->character->homepoint        = 0U;
    session->character->actorState =
        bahamut::protocol::map::kSetActorStatePassive;

    static_cast<void>(runtime.DamagePlayer(0x100, 0x200, 999, 1000));

    bahamut::map::MapPlayerReviveResult reviveResult =
        runtime.RevivePlayer(0x100);

    BAHAMUT_REQUIRE(reviveResult.Succeeded(), "RevivePlayer should succeed with null homepoint");
    BAHAMUT_REQUIRE(reviveResult.warpKind == bahamut::map::MapPlayerReviveWarpKind::InPlace, "warpKind should be InPlace when homepoint is 0");
    BAHAMUT_REQUIRE(reviveResult.warpAetheryteId == 0U, "warpAetheryteId should remain 0 for in-place revive");
    BAHAMUT_REQUIRE(reviveResult.backendSends.empty(), "in-place revive should not push backendSends");
}

TEST_CASE("Reviving a player falls back in place when the aetheryte is unknown", "[map][map-runtime-battle-ko]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    InstallAetheryteSpawns(runtime, {
                                        MakeAetheryteSpawn(1280001U, 23001U),
                                    });

    bahamut::map::MapSession* session    = runtime.Sessions().GetSession(0x100);
    session->character->parameters.hp    = 5;
    session->character->parameters.hpMax = 100;
    session->character->homepoint        = 9999999U;
    session->character->actorState =
        bahamut::protocol::map::kSetActorStatePassive;

    static_cast<void>(runtime.DamagePlayer(0x100, 0x200, 999, 1000));

    bahamut::map::MapPlayerReviveResult reviveResult =
        runtime.RevivePlayer(0x100);

    BAHAMUT_REQUIRE(reviveResult.Succeeded(), "RevivePlayer should succeed with unknown homepoint");
    BAHAMUT_REQUIRE(reviveResult.warpKind == bahamut::map::MapPlayerReviveWarpKind::InPlace, "warpKind should be InPlace when homepoint is not in registry");
    BAHAMUT_REQUIRE(reviveResult.warpAetheryteId == 0U, "warpAetheryteId should remain 0 for in-place revive");
    BAHAMUT_REQUIRE(reviveResult.backendSends.empty(), "in-place revive should not push backendSends");
}

TEST_CASE("Reviving a player applies the Weakness debuff", "[map][map-runtime-battle-ko]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::MapSession* session    = runtime.Sessions().GetSession(0x100);
    session->character->parameters.hp    = 5;
    session->character->parameters.hpMax = 100;
    session->character->actorState =
        bahamut::protocol::map::kSetActorStatePassive;

    static_cast<void>(runtime.DamagePlayer(0x100, 0x200, 999, 1000));

    bahamut::map::MapPlayerReviveResult reviveResult =
        runtime.RevivePlayer(0x100);

    constexpr std::uint32_t          kExpectedWeaknessStatusId = 223165U;
    constexpr bahamut::map::EffectId kWeaknessEffectId =
        bahamut::map::ToEffectId(
            kExpectedWeaknessStatusId - bahamut::map::kCharacterStatusEffectIdBase);

    bool foundWeaknessRow = false;
    for (const bahamut::map::CharacterStatusEffect& row : session->character->statusEffects)
    {
        if (row.statusId == kExpectedWeaknessStatusId)
        {
            foundWeaknessRow = true;
            break;
        }
    }

    BAHAMUT_REQUIRE(reviveResult.Succeeded(), "RevivePlayer should succeed when applying weakness");
    BAHAMUT_REQUIRE(session->statusEffects.Has(kWeaknessEffectId), "session status effect container should hold the weakness entry");
    BAHAMUT_REQUIRE(foundWeaknessRow, "character.statusEffects should contain the weakness row");
}

TEST_CASE("Reviving a player emits the Weakness status packet", "[map][map-runtime-battle-ko]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::MapSession* session    = runtime.Sessions().GetSession(0x100);
    session->character->parameters.hp    = 5;
    session->character->parameters.hpMax = 100;
    session->character->actorState =
        bahamut::protocol::map::kSetActorStatePassive;

    static_cast<void>(runtime.DamagePlayer(0x100, 0x200, 999, 1000));

    bahamut::map::MapPlayerReviveResult reviveResult =
        runtime.RevivePlayer(0x100);

    bool hasSetActorStatus = false;
    for (const bahamut::protocol::SubPacket& packet : reviveResult.clientSends)
    {
        if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorStatus))
        {
            hasSetActorStatus = true;
            break;
        }
    }

    BAHAMUT_REQUIRE(reviveResult.Succeeded(), "RevivePlayer should succeed when emitting weakness packets");
    BAHAMUT_REQUIRE(hasSetActorStatus, "revive should emit a SetActorStatus packet for the weakness debuff");
}

TEST_CASE("Passive regen tick heals a disengaged sheathed session and stops at max HP", "[map][map-runtime-battle-ko]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::MapSession* session    = runtime.Sessions().GetSession(0x100);
    session->character->parameters.hp    = 1;
    session->character->parameters.hpMax = 100;
    session->character->actorState =
        bahamut::protocol::map::kSetActorStatePassive;

    // Recovery clamps at the derived maximum.
    for (std::uint64_t tick = 0; tick < 60; ++tick)
    {
        runtime.TickPassiveRegen(1000 + tick * 3000);
    }

    BAHAMUT_REQUIRE(session->character->parameters.hp == 100, "disengaged sheathed regen should climb to hpMax and stop there");
}

TEST_CASE("Passive regen tick skips an engaged session", "[map][map-runtime-battle-ko]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::MapSession* session    = runtime.Sessions().GetSession(0x100);
    session->character->parameters.hp    = 1;
    session->character->parameters.hpMax = 100;
    session->character->actorState =
        bahamut::protocol::map::kSetActorStatePassive;
    session->isAutoAttackEnabled = true;
    session->attackTarget        = 0x300U;

    runtime.TickPassiveRegen(1000);

    BAHAMUT_REQUIRE(session->character->parameters.hp == 1, "an engaged session should gain no passive HP regen");
}

TEST_CASE("Passive regen tick skips a KO session", "[map][map-runtime-battle-ko]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::MapSession* session    = runtime.Sessions().GetSession(0x100);
    session->character->parameters.hp    = 1;
    session->character->parameters.hpMax = 100;
    session->character->actorState =
        bahamut::protocol::map::kSetActorStatePassive;
    session->playerState = bahamut::map::PlayerLifeState::KO;

    runtime.TickPassiveRegen(1000);

    BAHAMUT_REQUIRE(session->character->parameters.hp == 1, "a KO'd session should gain no passive HP regen");
}

TEST_CASE("Passive regen tick honors the minimum HP lock", "[map][map-runtime-battle-ko]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::MapSession* session    = runtime.Sessions().GetSession(0x100);
    session->character->parameters.hp    = 1;
    session->character->parameters.hpMax = 100;
    session->character->actorState =
        bahamut::protocol::map::kSetActorStatePassive;
    session->actorModifiers.push_back({ session->character->id, 114, 1 });

    for (std::uint64_t tick = 0; tick < 10; ++tick)
    {
        runtime.TickPassiveRegen(1000 + tick * 3000);
    }

    BAHAMUT_REQUIRE(session->character->parameters.hp == 1, "MinimumHpLock should suppress passive HP regen entirely, "
                                                            "not just clamp it -- a scripted-loss fight must not heal");
}

TEST_CASE("Passive regen tick restores MP", "[map][map-runtime-battle-ko]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::MapSession* session    = runtime.Sessions().GetSession(0x100);
    session->character->parameters.hp    = 1;
    session->character->parameters.hpMax = 100;
    session->character->parameters.mp    = 100;
    session->character->parameters.mpMax = 500;
    session->character->actorState =
        bahamut::protocol::map::kSetActorStatePassive;

    for (std::uint64_t tick = 0; tick < 20; ++tick)
    {
        runtime.TickPassiveRegen(1000 + tick * 3000);
    }

    BAHAMUT_REQUIRE(session->character->parameters.mp == 500, "natural MP recovery should reach the maximum without overshooting");
}

TEST_CASE("Passive regen tick decays TP to zero while sheathed", "[map][map-runtime-battle-ko]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::MapSession* session    = runtime.Sessions().GetSession(0x100);
    session->character->parameters.hp    = 100;
    session->character->parameters.hpMax = 100;
    session->character->parameters.tp    = 250;
    session->character->actorState =
        bahamut::protocol::map::kSetActorStatePassive;

    runtime.TickPassiveTpDecay(1000);
    const std::uint16_t tpAfterOneTick = session->character->parameters.tp;

    for (std::uint64_t tick = 1; tick < 10; ++tick)
    {
        runtime.TickPassiveTpDecay(1000 + tick * 3000);
    }

    BAHAMUT_REQUIRE(tpAfterOneTick == 160, "TP should decay by exactly 90 per regen tick while sheathed");
    BAHAMUT_REQUIRE(session->character->parameters.tp == 0, "TP decay should stop at zero, never go negative");
}

TEST_CASE("Passive regen tick honors the minimum TP lock", "[map][map-runtime-battle-ko]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::MapSession* session    = runtime.Sessions().GetSession(0x100);
    session->character->parameters.hp    = 100;
    session->character->parameters.hpMax = 100;
    session->character->parameters.tp    = 1000;
    session->character->actorState =
        bahamut::protocol::map::kSetActorStatePassive;
    session->actorModifiers.push_back({ session->character->id, 116, 500 });

    for (std::uint64_t tick = 0; tick < 10; ++tick)
    {
        runtime.TickPassiveTpDecay(1000 + tick * 3000);
    }

    BAHAMUT_REQUIRE(session->character->parameters.tp == 500, "MinimumTpLock should floor passive TP decay at the lock value");
}

TEST_CASE("Reviving a player refills MP and keeps TP", "[map][map-runtime-battle-ko]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    session->character->parameters.hp = 5;
    session->character->parameters.mp = 123;
    session->character->parameters.tp = 2277;
    session->character->actorState =
        bahamut::protocol::map::kSetActorStatePassive;

    static_cast<void>(runtime.DamagePlayer(0x100, 0x200, 999, 1000));
    BAHAMUT_REQUIRE(session->playerState == bahamut::map::PlayerLifeState::KO, "precondition: DamagePlayer should land KO");

    bahamut::map::MapPlayerReviveResult reviveResult =
        runtime.RevivePlayer(0x100);

    BAHAMUT_REQUIRE(reviveResult.Succeeded(), "revive should succeed");
    BAHAMUT_REQUIRE(session->character->parameters.hp == session->character->parameters.hpMax, "revive should restore HP to hpMax");
    BAHAMUT_REQUIRE(session->character->parameters.mp == session->character->parameters.mpMax, "Return should refill MP to the maximum");
    BAHAMUT_REQUIRE(session->character->parameters.tp == 2277U, "Return should keep TP");
}

TEST_CASE("Reviving a player clears mob enmity", "[map][map-runtime-battle-ko]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::MapSession* session    = runtime.Sessions().GetSession(0x100);
    session->character->parameters.hp    = 5;
    session->character->parameters.hpMax = 100;
    session->character->actorState =
        bahamut::protocol::map::kSetActorStatePassive;

    bahamut::map::MobState& mob = runtime.Mobs().GetOrCreate(0x300);
    mob.actorId                 = 0x300;
    mob.enmity.AddEnmity(session->character->id, 50.0);

    static_cast<void>(runtime.DamagePlayer(0x100, 0x300, 999, 1000));
    bahamut::map::MapPlayerReviveResult reviveResult =
        runtime.RevivePlayer(0x100);

    BAHAMUT_REQUIRE(reviveResult.Succeeded(), "revive should succeed");
    BAHAMUT_REQUIRE(!mob.enmity.TopTarget().has_value(), "revive should clear the corpse from mob enmity");
}

TEST_CASE("Reviving a player progresses Weakness to Brink", "[map][map-runtime-battle-ko]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::MapSession* session    = runtime.Sessions().GetSession(0x100);
    session->character->parameters.hp    = 5;
    session->character->parameters.hpMax = 100;
    session->character->actorState =
        bahamut::protocol::map::kSetActorStatePassive;

    bahamut::map::EventRuntimeResult weaknessSeed = runtime.AddActorStatusEffect(
        0x100, session->character->id, 223165U, 0U, 100U, 60000U, 0U);
    BAHAMUT_REQUIRE(weaknessSeed.Succeeded(), "precondition: weakness should seed");

    static_cast<void>(runtime.DamagePlayer(0x100, 0x200, 999, 1000));
    bahamut::map::MapPlayerReviveResult reviveResult =
        runtime.RevivePlayer(0x100);

    constexpr bahamut::map::EffectId kWeaknessEffectId =
        bahamut::map::ToEffectId(
            223165U - bahamut::map::kCharacterStatusEffectIdBase);
    constexpr bahamut::map::EffectId kBrinkEffectId =
        bahamut::map::ToEffectId(
            223197U - bahamut::map::kCharacterStatusEffectIdBase);

    bool foundBrinkRow   = false;
    bool brinkDurationOk = false;
    for (const bahamut::map::CharacterStatusEffect& row : session->character->statusEffects)
    {
        if (row.statusId == 223197U)
        {
            foundBrinkRow   = true;
            brinkDurationOk = row.duration == 180U;
            break;
        }
    }

    BAHAMUT_REQUIRE(reviveResult.Succeeded(), "revive should succeed");
    BAHAMUT_REQUIRE(!session->statusEffects.Has(kWeaknessEffectId), "revive should remove the carried Weakness");
    BAHAMUT_REQUIRE(session->statusEffects.Has(kBrinkEffectId), "revive should progress the penalty to Brink of Death");
    BAHAMUT_REQUIRE((foundBrinkRow && brinkDurationOk), "Brink of Death should last 180 seconds");
}

TEST_CASE("Revive Weakness lasts exactly 180 seconds", "[map][map-runtime-battle-ko]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;

    bahamut::map::MapSession* session    = runtime.Sessions().GetSession(0x100);
    session->character->parameters.hp    = 5;
    session->character->parameters.hpMax = 100;
    session->character->actorState =
        bahamut::protocol::map::kSetActorStatePassive;

    static_cast<void>(runtime.DamagePlayer(0x100, 0x200, 999, 1000));
    bahamut::map::MapPlayerReviveResult reviveResult =
        runtime.RevivePlayer(0x100);
    BAHAMUT_REQUIRE(reviveResult.Succeeded(), "revive should succeed");

    for (const bahamut::map::CharacterStatusEffect& row : session->character->statusEffects)
    {
        if (row.statusId == 223165U)
        {
            BAHAMUT_REQUIRE(row.duration == 180U, "a clean raise should persist 180 seconds of Weakness");
            constexpr auto kWeaknessEffectId = bahamut::map::ToEffectId(223165U - bahamut::map::kCharacterStatusEffectIdBase);
            const auto*    effect            = session->statusEffects.Get(kWeaknessEffectId);
            BAHAMUT_REQUIRE((effect != nullptr && effect->durationMs == 180000U), "the live Weakness timer should convert seconds once");
            const auto deadline = effect->ExpiresAt();
            static_cast<void>(runtime.TickStatusEffectsAt(session->sessionId, deadline - 1U));
            BAHAMUT_REQUIRE(session->statusEffects.Has(kWeaknessEffectId), "Weakness should remain immediately before 180 seconds");
            static_cast<void>(runtime.TickStatusEffectsAt(session->sessionId, deadline));
            BAHAMUT_REQUIRE(!session->statusEffects.Has(kWeaknessEffectId), "Weakness should expire exactly at 180 seconds");
            return;
        }
    }
    BAHAMUT_REQUIRE(false, "revive should leave a Weakness row");
}

TEST_CASE("Raise spell revives in place with Weakness", "[map][map-runtime-battle-ko]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(
        bahamut::test::TestChar::Create(MakeCharacter()));
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          zeroEffectRuntime;
    zeroEffectRuntime.raiseOfferSuppressesPenalty = [](const bahamut::map::BattleCommandDispatchStats&)
    {
        return false;
    };
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, zeroEffectRuntime);

    PrimeLoggedInRuntime(runtime);
    PrimeSecondSession(characterFixtures, runtime, 0x200);

    InstallAetheryteSpawns(runtime, {
                                        MakeAetheryteSpawn(1280001U, 23001U, 250.0, 5.0, -125.0),
                                    });

    bahamut::map::MapSession* caster    = runtime.Sessions().GetSession(0x100);
    caster->character->actorState       = bahamut::protocol::map::kSetActorStateActive;
    caster->character->parameters.hp    = 100U;
    caster->character->parameters.hpMax = 100U;
    BAHAMUT_REQUIRE((caster->Hp() > 0U && !caster->IsKO()), "spell fixture caster must be alive");

    bahamut::map::MapSession* target          = runtime.Sessions().GetSession(0x200);
    const auto                unweakenedHpMax = target->character->parameters.hpMax;
    const auto                unweakenedMpMax = target->character->parameters.mpMax;
    target->character->parameters.hp          = 5;
    target->character->parameters.mp          = 123;
    target->character->parameters.tp          = 2277;
    target->character->actorState =
        bahamut::protocol::map::kSetActorStatePassive;
    target->character->homepoint = 1280001U;

    static_cast<void>(runtime.DamagePlayer(0x200, 0x300, 999, 1000));
    BAHAMUT_REQUIRE(target->playerState == bahamut::map::PlayerLifeState::KO, "precondition: DamagePlayer should land KO on the target");
    const double koX = target->character->position.x;
    const double koZ = target->character->position.z;

    constexpr std::uint16_t                  kRaiseCommandId = 27349U;
    bahamut::map::MapCastBattleCommandResult castResult =
        runtime.CastBattleCommand(0x100, kRaiseCommandId, 0x200, 0U);
    BAHAMUT_REQUIRE(castResult.Succeeded(), "precondition: Raise cast should be accepted");

    bahamut::map::MapBattleCommandTickResult tickResult =
        runtime.TickBattleCommandsAt(0x100, 2600U);

    BAHAMUT_REQUIRE(tickResult.Succeeded(), "Raise resolve tick should succeed");
    BAHAMUT_REQUIRE(target->IsKO(), "Raise should keep the target KO until confirmation");
    BAHAMUT_REQUIRE(target->pendingRaiseOffer.has_value(), "Raise should publish an acceptance offer");
    const auto accepted = runtime.ResolveConfirmationOffer(0x200U, false, target->pendingRaiseOffer->variation, 1U);
    BAHAMUT_REQUIRE(accepted.error == bahamut::map::MapRuntimeError::None, "accepting the current Raise offer should not report an error");
    BAHAMUT_REQUIRE(!target->pendingRaiseOffer.has_value(), "accepting Raise should consume its offer");
    CHECK(RegainedRows(accepted.clientSends) == 1U);

    bool foundWeaknessRow = false;
    for (const bahamut::map::CharacterStatusEffect& row : target->character->statusEffects)
    {
        if (row.statusId == 223165U)
        {
            foundWeaknessRow = true;
            break;
        }
    }
    const std::uint16_t mpAfterRaise = target->character->parameters.mp;
    const std::uint16_t tpAfterRaise = target->character->parameters.tp;
    runtime.TickPassiveTpDecay(5600U);

    BAHAMUT_REQUIRE((mpAfterRaise == 123U && tpAfterRaise == 2277U), "Raise should keep the target's MP and TP");
    BAHAMUT_REQUIRE(target->character->parameters.tp == 2187U, "kept TP should decay by one passive tick after Raise");
    BAHAMUT_REQUIRE(target->playerState == bahamut::map::PlayerLifeState::Normal, "Raise should revive the KO target");
    BAHAMUT_REQUIRE((target->character->parameters.hpMax == unweakenedHpMax - unweakenedHpMax / 4U && target->character->parameters.mpMax == unweakenedMpMax - unweakenedMpMax / 4U), "Weakness should subtract a quarter of each derived pool");
    BAHAMUT_REQUIRE(target->character->parameters.hp == target->character->parameters.hpMax, "Raise should restore HP to the Weakness maximum");
    BAHAMUT_REQUIRE((target->character->position.x == koX && target->character->position.z == koZ), "Raise should revive in place despite an available homepoint warp");
    BAHAMUT_REQUIRE(foundWeaknessRow, "a clean Raise should apply Weakness");
}

TEST_CASE("Enhanced Raise spell suppresses Weakness", "[map][map-runtime-battle-ko]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(
        bahamut::test::TestChar::Create(MakeCharacter()));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime              zeroEffectRuntime;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, zeroEffectRuntime);

    PrimeLoggedInRuntime(runtime);
    PrimeSecondSession(characterFixtures, runtime, 0x200);

    bahamut::map::MapSession* caster    = runtime.Sessions().GetSession(0x100);
    caster->character->actorState       = bahamut::protocol::map::kSetActorStateActive;
    caster->character->parameters.hp    = 100U;
    caster->character->parameters.hpMax = 100U;
    BAHAMUT_REQUIRE((caster->Hp() > 0U && !caster->IsKO()), "spell fixture caster must be alive");
    caster->character->acquiredCommands.push_back(27363U);
    // The Raise leaf reads the caster's Enhanced Raise trait and passes it to the offer.
    zeroEffectRuntime.raiseOfferSuppressesPenalty = [caster](const bahamut::map::BattleCommandDispatchStats&)
    {
        return std::ranges::find(caster->character->acquiredCommands, 27363U) != caster->character->acquiredCommands.end();
    };

    bahamut::map::MapSession* target    = runtime.Sessions().GetSession(0x200);
    target->character->parameters.hp    = 5;
    target->character->parameters.hpMax = 100;
    target->character->actorState =
        bahamut::protocol::map::kSetActorStatePassive;

    static_cast<void>(runtime.DamagePlayer(0x200, 0x300, 999, 1000));
    BAHAMUT_REQUIRE(target->playerState == bahamut::map::PlayerLifeState::KO, "precondition: DamagePlayer should land KO on the target");

    constexpr std::uint16_t                  kRaiseCommandId = 27349U;
    bahamut::map::MapCastBattleCommandResult castResult =
        runtime.CastBattleCommand(0x100, kRaiseCommandId, 0x200, 0U);
    BAHAMUT_REQUIRE(castResult.Succeeded(), "precondition: Raise cast should be accepted");

    bahamut::map::MapBattleCommandTickResult tickResult =
        runtime.TickBattleCommandsAt(0x100, 2600U);

    BAHAMUT_REQUIRE(tickResult.Succeeded(), "Raise resolve tick should succeed");
    BAHAMUT_REQUIRE(target->IsKO(), "Raise should keep the target KO until confirmation");
    BAHAMUT_REQUIRE(target->pendingRaiseOffer.has_value(), "Raise should publish an acceptance offer");
    const auto accepted = runtime.ResolveConfirmationOffer(0x200U, false, target->pendingRaiseOffer->variation, 1U);
    BAHAMUT_REQUIRE(accepted.error == bahamut::map::MapRuntimeError::None, "accepting the current Raise offer should not report an error");
    BAHAMUT_REQUIRE(!target->pendingRaiseOffer.has_value(), "accepting Raise should consume its offer");
    CHECK(RegainedRows(accepted.clientSends) == 1U);

    constexpr bahamut::map::EffectId kWeaknessEffectId =
        bahamut::map::ToEffectId(
            223165U - bahamut::map::kCharacterStatusEffectIdBase);

    BAHAMUT_REQUIRE(target->playerState == bahamut::map::PlayerLifeState::Normal, "Enhanced Raise should still revive the KO target");
    BAHAMUT_REQUIRE(!target->statusEffects.Has(kWeaknessEffectId), "Enhanced Raise should suppress the Weakness penalty");
}

TEST_CASE("Natural recovery and TP use independent no-catch-up clocks", "[map][recovery][map-runtime-battle-ko]")
{
    using namespace bahamut::map;
    std::uint64_t hpMpTick = 1000U;
    std::uint64_t tpTick   = 1000U;
    REQUIRE(kNaturalRecoveryIntervalMs == 3000U);
    REQUIRE_FALSE(AdvanceRecoveryInterval(3999U, hpMpTick, kNaturalRecoveryIntervalMs));
    REQUIRE(AdvanceRecoveryInterval(4000U, tpTick, kPassiveTpDecayIntervalMs));
    REQUIRE(hpMpTick == 1000U);
    REQUIRE(AdvanceRecoveryInterval(4000U, hpMpTick, kNaturalRecoveryIntervalMs));
    REQUIRE_FALSE(AdvanceRecoveryInterval(4000U, hpMpTick, kNaturalRecoveryIntervalMs));
    REQUIRE(AdvanceRecoveryInterval(50000U, hpMpTick, kNaturalRecoveryIntervalMs));
    REQUIRE(hpMpTick == 50000U);
    REQUIRE_FALSE(AdvanceRecoveryInterval(52999U, hpMpTick, kNaturalRecoveryIntervalMs));
    REQUIRE(AdvanceRecoveryInterval(53000U, hpMpTick, kNaturalRecoveryIntervalMs));
    REQUIRE_FALSE(AdvanceRecoveryInterval(100U, hpMpTick, kNaturalRecoveryIntervalMs));
    REQUIRE(kRuntimeTickPollInterval == std::chrono::milliseconds{ 10 });
}

TEST_CASE("Natural recovery ramps out of combat in passive mode and preserves TP", "[map][recovery][map-runtime-battle-ko]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;
    auto*                     session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    auto& parameters               = session->character->parameters;
    parameters.hp                  = 1U;
    parameters.hpMax               = 160U;
    parameters.mp                  = 1U;
    parameters.mpMax               = 80U;
    parameters.tp                  = 1000U;
    session->character->actorState = bahamut::protocol::map::kSetActorStateActive;
    static_cast<void>(runtime.DrainPendingSessionSends(0x100));

    // Active mode recovers nothing.
    runtime.TickPassiveRegen(3000U);
    REQUIRE(parameters.hp == 1U);
    REQUIRE(parameters.mp == 1U);
    REQUIRE(runtime.DrainPendingSessionSends(0x100).empty());

    // 1.5, 2.5, 4.5 and 7.5 percent of max, floored.
    session->character->actorState = bahamut::protocol::map::kSetActorStatePassive;
    constexpr std::array<std::uint16_t, 5> kHpGains{ 2U, 4U, 7U, 12U, 12U };
    constexpr std::array<std::uint16_t, 5> kMpGains{ 1U, 2U, 3U, 6U, 6U };
    std::uint16_t                          expectedHp = 1U;
    std::uint16_t                          expectedMp = 1U;
    for (std::size_t tick = 0U; tick < kHpGains.size(); ++tick)
    {
        runtime.TickPassiveRegen(6000U + tick * 3000U);
        expectedHp = static_cast<std::uint16_t>(expectedHp + kHpGains[tick]);
        expectedMp = static_cast<std::uint16_t>(expectedMp + kMpGains[tick]);
        REQUIRE(parameters.hp == expectedHp);
        REQUIRE(parameters.mp == expectedMp);
        REQUIRE(parameters.tp == 1000U);
        const auto sends = runtime.DrainPendingSessionSends(0x100);
        REQUIRE(sends.size() == 1U);
        REQUIRE(HasOpcode(sends.front(), bahamut::protocol::MapServerOpcode::SetActorProperty));
        const auto hpProperty = FindProperty(sends.front(), "charaWork.parameterSave.hp[0]");
        const auto mpProperty = FindProperty(sends.front(), "charaWork.parameterSave.mp");
        REQUIRE(hpProperty.has_value());
        REQUIRE(mpProperty.has_value());
        REQUIRE(ReadUInt16At(sends.front().payload, hpProperty->valueOffset) == parameters.hp);
        REQUIRE(ReadUInt16At(sends.front().payload, mpProperty->valueOffset) == parameters.mp);
    }

    // Moving out of combat holds the first step.
    for (std::uint64_t tick = 0U; tick < 2U; ++tick)
    {
        session->naturalRecoveryMoved = true;
        runtime.TickPassiveRegen(30000U + tick * 3000U);
        expectedHp = static_cast<std::uint16_t>(expectedHp + 2U);
        REQUIRE(parameters.hp == expectedHp);
    }

    // A command since the last tick forfeits it out of combat too, and the
    // ramp restarts at its first step.
    session->naturalRecoveryInterrupted = true;
    runtime.TickPassiveRegen(36000U);
    REQUIRE(parameters.hp == expectedHp);
    runtime.TickPassiveRegen(37000U);
    expectedHp = static_cast<std::uint16_t>(expectedHp + 2U);
    REQUIRE(parameters.hp == expectedHp);

    // So does a hit.
    static_cast<void>(runtime.DamagePlayer(0x100, 0x999, 10U, 38000U));
    expectedHp = static_cast<std::uint16_t>(expectedHp - 10U);
    REQUIRE(parameters.hp == expectedHp);
    runtime.TickPassiveRegen(39000U);
    REQUIRE(parameters.hp == expectedHp);

    session->isAutoAttackEnabled = true;
    session->attackTarget        = 0x300U;
    runtime.TickPassiveRegen(40000U);
    REQUIRE(parameters.hp == expectedHp);
    // The engaged tick restarted the ramp: 1.5 percent clamps HP at max.
    session->isAutoAttackEnabled = false;
    parameters.hp                = 159U;
    parameters.mp                = 79U;
    runtime.TickPassiveRegen(43000U);
    REQUIRE(parameters.hp == 160U);
    REQUIRE(parameters.mp == 80U);
}

TEST_CASE("In-combat natural recovery ramps and resets on movement or hits", "[map][recovery][map-runtime-battle-ko]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;
    auto*                     session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    auto& parameters               = session->character->parameters;
    parameters.hp                  = 500U;
    parameters.hpMax               = 500U;
    parameters.mp                  = 0U;
    parameters.mpMax               = 3279U;
    session->character->actorState = bahamut::protocol::map::kSetActorStatePassive;

    bahamut::map::MobState& mob = runtime.Mobs().GetOrCreate(0x300);
    mob.actorId                 = 0x300;
    mob.zoneId                  = session->zoneId;
    mob.enmity.AddEnmity(session->character->id, 50.0);

    // Passive, still, in combat: 1, 3 and 6 percent at 3, 6 and 9 s.
    runtime.TickPassiveRegen(3000U);
    REQUIRE(parameters.mp == 32U);
    runtime.TickPassiveRegen(6000U);
    REQUIRE(parameters.mp == 130U);
    runtime.TickPassiveRegen(9000U);
    REQUIRE(parameters.mp == 326U);

    // Moving forfeits the next tick and restarts the ramp.
    session->naturalRecoveryMoved = true;
    runtime.TickPassiveRegen(12000U);
    REQUIRE(parameters.mp == 326U);
    runtime.TickPassiveRegen(15000U);
    REQUIRE(parameters.mp == 358U);

    // So does being hit.
    static_cast<void>(runtime.DamagePlayer(0x100, 0x300, 10U, 16000U));
    runtime.TickPassiveRegen(18000U);
    REQUIRE(parameters.mp == 358U);
    runtime.TickPassiveRegen(21000U);
    REQUIRE(parameters.mp == 390U);

    // Active mode recovers nothing.
    session->character->actorState = bahamut::protocol::map::kSetActorStateActive;
    runtime.TickPassiveRegen(24000U);
    REQUIRE(parameters.mp == 390U);
}

TEST_CASE("Natural recovery keeps zero increments and minimum HP locks", "[map][recovery][map-runtime-battle-ko]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;
    auto*                     session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    auto& parameters = session->character->parameters;
    parameters.hp    = 1U;
    parameters.hpMax = 15U;
    parameters.mp    = 1U;
    parameters.mpMax = 7U;
    runtime.TickPassiveRegen(5000U);
    REQUIRE(parameters.hp == 1U);
    REQUIRE(parameters.mp == 1U);
    parameters.hpMax = 160U;
    parameters.mpMax = 80U;
    session->actorModifiers.push_back({ session->character->id, 114U, 1 });
    runtime.TickPassiveRegen(10000U);
    REQUIRE(parameters.hp == 1U);
    REQUIRE(parameters.mp == 3U);
    session->playerState = bahamut::map::PlayerLifeState::KO;
    runtime.TickPassiveRegen(15000U);
    REQUIRE(parameters.hp == 1U);
    REQUIRE(parameters.mp == 3U);
}

TEST_CASE("Living login fills derived pools but normal recalculation preserves fractions", "[map][recovery][login][map-runtime-battle-ko]")
{
    auto character          = MakeCharacter();
    character.parameters.hp = 10U;
    character.parameters.mp = 5U;
    PrimedMapRuntime          primed(character);
    bahamut::map::MapRuntime& runtime = primed.runtime;
    auto*                     session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    auto& parameters = session->character->parameters;
    REQUIRE(parameters.hp == parameters.hpMax);
    REQUIRE(parameters.mp == parameters.mpMax);
    parameters.hp = parameters.hpMax / 2U;
    parameters.mp = parameters.mpMax / 2U;
    const auto hp = parameters.hp;
    const auto mp = parameters.mp;
    REQUIRE(runtime.RecalculatePlayerStats(*session));
    REQUIRE(parameters.hp == hp);
    REQUIRE(parameters.mp == mp);
    const auto login = BuildLanguageCodePacket(0x100, 1);
    REQUIRE(login.has_value());
    const auto bytes = MakeStream({ *login });
    REQUIRE(bytes.has_value());
    REQUIRE(runtime.ProcessClientPacketStream(*bytes).Succeeded());
    REQUIRE(parameters.hp == hp);
    REQUIRE(parameters.mp == mp);
}

TEST_CASE("Zero HP login does not revive or fill pools", "[map][recovery][login][map-runtime-battle-ko]")
{
    auto character          = MakeCharacter();
    character.parameters.hp = 0U;
    character.parameters.mp = 0U;
    PrimedMapRuntime          primed(character);
    bahamut::map::MapRuntime& runtime = primed.runtime;
    const auto*               session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    REQUIRE(session->character->parameters.hp == 0U);
    REQUIRE(session->character->parameters.mp == 0U);
}

TEST_CASE("Transfer registrations do not refill resources on login packets", "[map][recovery][login][map-runtime-battle-ko]")
{
    auto character                         = MakeCharacter();
    character.parameters.hp                = 10U;
    character.parameters.mp                = 5U;
    auto                           fixture = bahamut::test::TestChar::Create(character);
    auto                           zones   = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zones);
    const auto                     begin = runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, false });
    REQUIRE(begin.Succeeded());
    auto* session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    const auto hp    = session->character->parameters.hp;
    const auto mp    = session->character->parameters.mp;
    const auto login = BuildLanguageCodePacket(0x100, 1);
    REQUIRE(login.has_value());
    const auto bytes = MakeStream({ *login });
    REQUIRE(bytes.has_value());
    REQUIRE(runtime.ProcessClientPacketStream(*bytes).Succeeded());
    REQUIRE(session->character->parameters.hp == hp);
    REQUIRE(session->character->parameters.mp == mp);
}

TEST_CASE("Session end persists KO pools for a fresh begin", "[map][recovery][login][ko][map-runtime-battle-ko]")
{
    auto character          = MakeCharacter();
    character.parameters.hp = 10U;
    character.parameters.mp = 5U;
    PrimedMapRuntime          primed(character);
    bahamut::map::MapRuntime& runtime = primed.runtime;
    auto*                     session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    auto& parameters = session->character->parameters;
    REQUIRE(parameters.hpMax > 1U);
    REQUIRE(parameters.mpMax > 3U);
    parameters.mp = parameters.mpMax / 3U;
    const auto mp = parameters.mp;
    REQUIRE(runtime.DamagePlayer(0x100, 0x200, 60000U, 1000).Succeeded());
    REQUIRE(session->playerState == bahamut::map::PlayerLifeState::KO);
    REQUIRE(parameters.hp == 0U);

    REQUIRE(runtime.ProcessSessionEnd({ 0x100 }).Succeeded());
    const auto saved = bahamut::map::LoadCharacterCore(0x100);
    REQUIRE(saved.Succeeded());
    CHECK(saved.character->parameters.hp == 0U);
    CHECK(saved.character->parameters.mp == mp);
    CHECK(saved.character->actorState == bahamut::protocol::map::kSetActorStateDead);

    PrimeLoggedInRuntime(runtime);
    session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    CHECK(session->character->parameters.hp == 0U);
    CHECK(session->character->parameters.mp == mp);
    CHECK(session->playerState == bahamut::map::PlayerLifeState::KO);
    CHECK(session->character->actorState == bahamut::protocol::map::kSetActorStateDead);
}

TEST_CASE("Session end persists partial pools across transfer", "[map][recovery][login][ko][map-runtime-battle-ko]")
{
    auto character          = MakeCharacter();
    character.parameters.hp = 10U;
    character.parameters.mp = 5U;
    PrimedMapRuntime          primed(character);
    bahamut::map::MapRuntime& runtime = primed.runtime;
    auto*                     session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    auto& parameters = session->character->parameters;
    parameters.hp    = parameters.hpMax / 2U;
    parameters.mp    = parameters.mpMax / 3U;
    const auto hp    = parameters.hp;
    const auto mp    = parameters.mp;
    REQUIRE(hp > 0U);
    REQUIRE(hp < parameters.hpMax);

    const bahamut::ipc::ZoneTransferDestination destination{ 23001U, 2U, 1.0F, 2.0F, 3.0F, 0.0F };
    REQUIRE(runtime.ProcessSessionEnd(bahamut::ipc::SessionEnd{ 0x100, destination }).Succeeded());

    REQUIRE(runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, false }).Succeeded());
    session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    CHECK(session->character->parameters.hp == hp);
    CHECK(session->character->parameters.mp == mp);
    CHECK(session->playerState == bahamut::map::PlayerLifeState::Normal);
    CHECK(session->character->actorState != bahamut::protocol::map::kSetActorStateDead);
}

TEST_CASE("KO Return transfer arrives revived", "[map][recovery][login][ko][map-runtime-battle-ko]")
{
    auto character          = MakeCharacter();
    character.parameters.hp = 10U;
    character.parameters.mp = 5U;
    PrimedMapRuntime          primed(character);
    bahamut::map::MapRuntime& runtime = primed.runtime;
    auto*                     session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    REQUIRE(runtime.DamagePlayer(0x100, 0x200, 60000U, 1000).Succeeded());
    REQUIRE(session->playerState == bahamut::map::PlayerLifeState::KO);
    // The cross-map Return marks a KO player for a revival that runs after zone-in.
    session->returnRevivePending = true;

    const bahamut::ipc::ZoneTransferDestination destination{ 23001U, 2U, 1.0F, 2.0F, 3.0F, 0.0F };
    REQUIRE(runtime.ProcessSessionEnd(bahamut::ipc::SessionEnd{ 0x100, destination }).Succeeded());
    const auto savedReturn = bahamut::map::LoadCharacterCore(0x100);
    REQUIRE(savedReturn.Succeeded());
    CHECK(savedReturn.character->actorState == bahamut::map::kReturnRevivePendingActorState);
    REQUIRE(runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, false }).Succeeded());
    session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    CHECK(session->playerState == bahamut::map::PlayerLifeState::KO);
    CHECK(session->character->parameters.hp == 0U);
    CHECK(session->character->actorState == bahamut::protocol::map::kSetActorStateDead);
    REQUIRE(session->returnRevivePending);
    CHECK(session->returnReviveAtMs == 0U);

    const auto zoneIn = BuildZoneInCompletePacket(0x100, 1);
    REQUIRE(zoneIn.has_value());
    const auto bytes = MakeStream({ *zoneIn });
    REQUIRE(bytes.has_value());
    REQUIRE(runtime.ProcessClientPacketStream(*bytes).Succeeded());
    REQUIRE(session->returnReviveAtMs != 0U);
    REQUIRE(runtime.TickPlayerKOAt(0x100, session->returnReviveAtMs).Succeeded());
    CHECK_FALSE(session->returnRevivePending);
    CHECK(session->playerState == bahamut::map::PlayerLifeState::Normal);
    CHECK(session->character->parameters.hp == session->character->parameters.hpMax);
    CHECK(session->character->parameters.mp == session->character->parameters.mpMax);

    // A normal KO transfer carries no revival.
    REQUIRE(runtime.DamagePlayer(0x100, 0x200, 60000U, 2000).Succeeded());
    REQUIRE(runtime.ProcessSessionEnd(bahamut::ipc::SessionEnd{ 0x100, destination }).Succeeded());
    REQUIRE(runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, false }).Succeeded());
    session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    CHECK(session->playerState == bahamut::map::PlayerLifeState::KO);
    CHECK_FALSE(session->returnRevivePending);
}

TEST_CASE("Scripted Dead2 KO does not persist Return revival", "[map][recovery][login][ko][map-runtime-battle-ko]")
{
    auto character          = MakeCharacter();
    character.parameters.hp = 10U;
    character.parameters.mp = 5U;
    PrimedMapRuntime          primed(character);
    bahamut::map::MapRuntime& runtime = primed.runtime;
    auto*                     session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    REQUIRE(runtime.DamagePlayer(0x100, 0x200, 60000U, 1000).Succeeded());
    REQUIRE(session->playerState == bahamut::map::PlayerLifeState::KO);
    // The supported state change alone, with no Return in progress.
    REQUIRE(runtime.ChangePlayerState(0x100, bahamut::protocol::map::kSetActorStateDead2).Succeeded());
    REQUIRE(session->character->actorState == bahamut::protocol::map::kSetActorStateDead2);
    REQUIRE_FALSE(session->returnRevivePending);

    REQUIRE(runtime.ProcessSessionEnd({ 0x100 }).Succeeded());
    const auto saved = bahamut::map::LoadCharacterCore(0x100);
    REQUIRE(saved.Succeeded());
    CHECK(saved.character->parameters.hp == 0U);
    CHECK(saved.character->actorState == bahamut::protocol::map::kSetActorStateDead);

    PrimeLoggedInRuntime(runtime);
    session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    CHECK(session->playerState == bahamut::map::PlayerLifeState::KO);
    CHECK_FALSE(session->returnRevivePending);

    const auto zoneIn = BuildZoneInCompletePacket(0x100, 1);
    REQUIRE(zoneIn.has_value());
    const auto bytes = MakeStream({ *zoneIn });
    REQUIRE(bytes.has_value());
    REQUIRE(runtime.ProcessClientPacketStream(*bytes).Succeeded());
    CHECK(session->returnReviveAtMs == 0U);
    REQUIRE(runtime.TickPlayerKOAt(0x100, 60000U).Succeeded());
    CHECK(session->playerState == bahamut::map::PlayerLifeState::KO);
    CHECK(session->character->parameters.hp == 0U);
    CHECK(session->character->actorState == bahamut::protocol::map::kSetActorStateDead);
}

TEST_CASE("Persisted KO begin still revives", "[map][recovery][login][ko][map-runtime-battle-ko]")
{
    auto character          = MakeCharacter();
    character.parameters.hp = 10U;
    character.parameters.mp = 5U;
    PrimedMapRuntime          primed(character);
    bahamut::map::MapRuntime& runtime = primed.runtime;
    REQUIRE(runtime.DamagePlayer(0x100, 0x200, 60000U, 1000).Succeeded());
    REQUIRE(runtime.ProcessSessionEnd({ 0x100 }).Succeeded());
    PrimeLoggedInRuntime(runtime);
    auto* session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    REQUIRE(session->playerState == bahamut::map::PlayerLifeState::KO);

    REQUIRE(runtime.RevivePlayer(0x100).Succeeded());
    CHECK(session->playerState == bahamut::map::PlayerLifeState::Normal);
    CHECK(session->character->parameters.hp > 0U);
    CHECK(session->character->actorState != bahamut::protocol::map::kSetActorStateDead);
}

TEST_CASE("World error restores the origin of a rejected cross-zone homepoint warp", "[map][zone][ipc][map-runtime-battle-ko]")
{
    PrimedMapRuntime          primed(MakeCharacter());
    bahamut::map::MapRuntime& runtime = primed.runtime;
    InstallAetheryteSpawns(runtime, { MakeAetheryteSpawn(1280001U, 230U, -407.0, 42.5, 337.0) });

    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    REQUIRE(session->character.has_value());
    bahamut::map::CharacterCore& character = *session->character;
    character.parameters.hp                = 5;
    character.parameters.hpMax             = 100;
    character.homepoint                    = 1280001U;
    character.actorState                   = bahamut::protocol::map::kSetActorStatePassive;
    const bahamut::map::CharacterPosition origin{ 12.5, 3.0, -7.25, 1.5 };
    character.position = origin;
    static_cast<void>(runtime.DamagePlayer(0x100, 0x200, 999, 1000));
    REQUIRE(session->playerState == bahamut::map::PlayerLifeState::KO);

    const std::uint32_t originZoneId               = character.currentZoneId;
    const std::uint32_t originDestinationZoneId    = character.destinationZoneId;
    const std::uint8_t  originDestinationSpawnType = character.destinationSpawnType;
    const auto          revive                     = runtime.RevivePlayer(0x100);
    REQUIRE(revive.warpKind == bahamut::map::MapPlayerReviveWarpKind::CrossZone);
    REQUIRE(revive.backendSends.size() == 1);
    REQUIRE(character.destinationZoneId == 230U);
    REQUIRE(character.position.x == -407.0);
    const auto* request = std::get_if<bahamut::ipc::WorldRequestZoneChange>(&revive.backendSends[0]);
    REQUIRE(request != nullptr);
    const std::uint64_t generation = session->registrationGeneration;
    CHECK(request->sessionGeneration == generation);
    REQUIRE(request->requestId.Valid());
    REQUIRE(runtime.Movement().PublishZoneChangeRequest(*request));

    const auto stale = runtime.Movement().ProcessWorldError(
        bahamut::ipc::WorldError{ 0x100, bahamut::ipc::kWorldErrorZoneChangeMissingRoute, generation + 1, {}, request->requestId });
    CHECK(stale.error == bahamut::map::MapRuntimeError::None);
    CHECK(stale.clientSends.empty());
    CHECK(session->pendingZoneTransferOrigin.has_value());
    CHECK(character.destinationZoneId == 230U);
    CHECK(character.position.x == -407.0);

    const auto restored = runtime.Movement().ProcessWorldError(
        bahamut::ipc::WorldError{ 0x100, bahamut::ipc::kWorldErrorZoneChangeMissingRoute, generation, {}, request->requestId });

    CHECK(restored.error == bahamut::map::MapRuntimeError::None);
    CHECK(character.currentZoneId == originZoneId);
    CHECK(session->zoneId == originZoneId);
    CHECK(character.position.x == origin.x);
    CHECK(character.position.y == origin.y);
    CHECK(character.position.z == origin.z);
    CHECK(character.position.rotation == origin.rotation);
    CHECK(character.destinationZoneId == originDestinationZoneId);
    CHECK(character.destinationSpawnType == originDestinationSpawnType);
    CHECK_FALSE(session->pendingZoneTransferOrigin.has_value());
    CHECK(CountOpcode(restored.clientSends, bahamut::protocol::MapServerOpcode::SetActorPosition) == 1);
    CHECK(restored.backendSends.empty());

    // A later request in this same registration owns a different origin.
    character.position.x = 55.0;
    const auto newer     = runtime.Movement().CreateZoneChangeRequest(0x100, request->destination);
    REQUIRE(newer.requestId != request->requestId);
    REQUIRE(runtime.Movement().PublishZoneChangeRequest(newer));
    character.position.x = 99.0;
    const auto repeated  = runtime.Movement().ProcessWorldError(
        bahamut::ipc::WorldError{ 0x100, bahamut::ipc::kWorldErrorZoneChangeMissingRoute, generation, {}, request->requestId });
    CHECK(repeated.error == bahamut::map::MapRuntimeError::None);
    CHECK(repeated.clientSends.empty());
    CHECK(character.position.x == 99.0);
    CHECK(runtime.Movement().HasQueuedZoneRequest(0x100, generation));
    static_cast<void>(runtime.Movement().ProcessWorldError({ 0x100, bahamut::ipc::kWorldErrorZoneChangeMissingRoute, generation, {}, newer.requestId }));
    CHECK(character.position.x == 55.0);
    CHECK_FALSE(runtime.Movement().HasQueuedZoneRequest(0x100, generation));

    character.position.x = 11.0;
    const auto overlap1  = runtime.Movement().CreateZoneChangeRequest(0x100, request->destination);
    REQUIRE(runtime.Movement().PublishZoneChangeRequest(overlap1));
    character.position.x = 22.0;
    const auto retry     = runtime.Movement().CreateZoneChangeRequest(0x100, request->destination);
    CHECK(retry.requestId == overlap1.requestId);
    runtime.Movement().DiscardQueuedZoneChangeRequest(retry);
    CHECK(session->pendingZoneRequestId == overlap1.requestId);
    CHECK(runtime.Movement().HasQueuedZoneRequest(0x100, generation));
    auto changedDestination = request->destination;
    ++changedDestination.destinationZoneId;
    const auto refused = runtime.Movement().CreateZoneChangeRequest(0x100, changedDestination);
    CHECK_FALSE(refused.requestId.Valid());
    CHECK(character.position.x == 22.0);
    CHECK(session->pendingZoneRequestId == overlap1.requestId);
    static_cast<void>(runtime.Movement().ProcessWorldError({ 0x100, 1, generation, {}, overlap1.requestId }));
    CHECK(character.position.x == 11.0);
    CHECK_FALSE(runtime.Movement().HasQueuedZoneRequest(0x100, generation));
}

TEST_CASE("Busy cross-map Return leaves knockout resources and placement intact", "[map][zone][ipc][map-runtime-battle-ko]")
{
    PrimedMapRuntime primed(MakeCharacter());
    auto&            runtime = primed.runtime;
    InstallAetheryteSpawns(runtime, { MakeAetheryteSpawn(1280001U, 230U, -407.0, 42.5, 337.0) });
    auto* session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session);
    auto& character         = *session->character;
    character.homepoint     = 1280001U;
    character.parameters.hp = 5;
    static_cast<void>(runtime.DamagePlayer(0x100, 0x200, 999, 1000));
    REQUIRE(session->IsKO());
    const auto parameters  = character.parameters;
    const auto position    = character.position;
    const auto statusCount = character.statusEffects.size();
    const auto packages    = character.itemPackages;
    const auto pending     = runtime.Movement().CreateZoneChangeRequest(0x100, { 999, 1 });
    REQUIRE(pending.requestId.Valid());
    const auto refused = runtime.RevivePlayer(0x100);
    CHECK(refused.error == bahamut::map::MapPlayerReviveError::PendingZoneChange);
    CHECK(refused.clientSends.empty());
    CHECK(refused.backendSends.empty());
    CHECK(session->IsKO());
    CHECK(character.parameters == parameters);
    CHECK(character.position.x == position.x);
    CHECK(character.position.y == position.y);
    CHECK(character.position.z == position.z);
    CHECK(character.destinationZoneId == 0);
    CHECK(character.statusEffects.size() == statusCount);
    REQUIRE(character.itemPackages.size() == packages.size());
    for (std::size_t index = 0; index < packages.size(); ++index)
    {
        CHECK(character.itemPackages[index].items.size() == packages[index].items.size());
        for (std::size_t item = 0; item < packages[index].items.size(); ++item)
        {
            const auto& before = packages[index].items[item].modifiers;
            const auto& after  = character.itemPackages[index].items[item].modifiers;
            REQUIRE(before.has_value() == after.has_value());
            if (before)
            {
                CHECK(before->durability == after->durability);
            }
        }
    }
}

TEST_CASE("Death clears a Fists command stance, Well Fed, held Poison and hidden Search while Raise keeps them gone", "[map][lua][effects][fists][ko][raise][map-runtime-battle-ko]")
{
    using namespace bahamut::map;
    namespace fixtures = bahamut::test::map_lua_runtime;
    auto seed          = fixtures::MakeSession();
    seed.character->statusEffects.clear();
    seed.character->parameters.mainSkill = bahamut::ClassId::Pug;
    seed.character->classLevels.pug      = 50U;
    seed.character->currentJob           = bahamut::ClassId::Mnk;
    REQUIRE(RecalculatePlayerParameters(*seed.character));
    seed.character->parameters.hp = seed.character->parameters.hpMax;
    seed.character->parameters.mp = seed.character->parameters.mpMax;
    auto raiserSeed               = fixtures::MakeSession();
    raiserSeed.sessionId = raiserSeed.character->id = 0x200U;
    raiserSeed.character->name                      = "FistsRaiser";
    raiserSeed.character->statusEffects.clear();
    raiserSeed.character->parameters.mainSkill = bahamut::ClassId::Pug;
    raiserSeed.character->classLevels.pug      = 50U;
    REQUIRE(RecalculatePlayerParameters(*raiserSeed.character));
    // The fixture character starts at zero HP; the Raise sender must be alive.
    raiserSeed.character->parameters.hp = raiserSeed.character->parameters.hpMax;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(*seed.character);
    dbInterface.db.AddCharacter(*raiserSeed.character);
    auto                  zones = fixtures::MakeZoneRegistry();
    bahamut::lua::LuaHost host(fixtures::ProjectScriptsRoot());
    LuaHostMapRuntime     lua(host);
    SeededMapRuntime      runtime(zones, lua);
    REQUIRE(runtime.ProcessSessionBegin({ seed.sessionId, true }).Succeeded());
    REQUIRE(runtime.ProcessSessionBegin({ raiserSeed.sessionId, true }).Succeeded());
    auto* player = runtime.Sessions().GetSession(seed.sessionId);
    auto* raiser = runtime.Sessions().GetSession(raiserSeed.sessionId);
    REQUIRE(player != nullptr);
    REQUIRE(raiser != nullptr);
    for (MapSession* member : { player, raiser })
    {
        const auto login = PlanLoginZoneIn(*member, zones);
        REQUIRE(login.Succeeded());
        REQUIRE(runtime.Players().AddOrMovePlayer(*member, login).Succeeded());
    }
    REQUIRE(raiser->Hp() > 0U);
    player->character->actorState       = bahamut::protocol::map::kSetActorStateActive;
    player->character->acquiredCommands = { 27104U };
    player->character->hotbar.classId   = bahamut::ClassId::Pug;
    player->character->hotbar.entries   = { { 0U, 27104U, 0U } };
    runtime.Commands()                  = LoadCommandAcquisition();
    REQUIRE(runtime.RecalculatePlayerStats(*player));
    for (const auto& ability : LoadAbilitiesList())
    {
        REQUIRE(runtime.BattleCommands().Register(ability.id, ability.battle));
    }

    // Flag words are the status_effects seed values; Search is silent on loss.
    StatusEffectCatalog catalog;
    catalog.Add(223209U, { false, 30331 }, AddPolicy::Replace, 536872209U);
    catalog.Add(223011U, { false, 30331 }, AddPolicy::Replace, 21U);
    catalog.Add(223012U, { false, 30331 }, AddPolicy::Replace, 9U);
    catalog.Add(230106U, { true, 30331 }, AddPolicy::Replace, 536870921U);
    catalog.Add(223180U, { false, 30331 }, AddPolicy::Replace, 0U);
    catalog.Add(223999U, { false, 30331 }, AddPolicy::Replace, 9U);
    runtime.SetStatusEffectCatalog(std::move(catalog));

    const std::uint16_t baseAttack = player->character->parameters.attack;
    const auto          modifier   = [&](const std::uint32_t modifierId)
    {
        std::int32_t total = 0;
        for (const auto& row : player->actorModifiers)
        {
            if (row.actorId == player->ActorId() && row.modifierId == modifierId)
            {
                total += row.value;
            }
        }
        return total;
    };
    const auto lossRows = [](const auto& sends)
    {
        return std::count_if(sends.begin(), sends.end(), [](const auto& packet)
                             {
                                 return fixtures::HasOpcode(packet, bahamut::protocol::MapServerOpcode::CommandResultX01) &&
                                        ReadUInt16At(packet.payload, 0x2E) == 30331U;
                             });
    };
    const auto statusPresent = [&](const std::uint32_t id)
    {
        return player->statusEffects.Has(ToEffectId(id - kCharacterStatusEffectIdBase)) ||
               std::any_of(player->character->statusEffects.begin(), player->character->statusEffects.end(), [id](const CharacterStatusEffect& row)
                           {
                               return row.statusId == id;
                           });
    };

    // The stance comes from the real command; the other effects are installed
    // directly because their sources are separate features.
    player->activeBattleCommand.Cancel(1000000U);
    const auto started = runtime.ProcessCommandRequest(player->sessionId, 27104U, player->ActorId(), 1000000U);
    INFO(ToString(started.error));
    REQUIRE(started.Succeeded());
    REQUIRE(runtime.TickBattleCommandsAt(player->sessionId, 1010000U).Succeeded());
    REQUIRE(statusPresent(223209U));
    REQUIRE(player->character->parameters.attack != baseAttack);
    REQUIRE(runtime.AddActorStatusEffect(player->sessionId, player->ActorId(), 223011U, 1U, 7U, 300U, 0U).Succeeded());
    REQUIRE(runtime.AddActorStatusEffect(player->sessionId, player->ActorId(), 223012U, 1U, 0U, UINT32_MAX, 0U).Succeeded());
    REQUIRE(runtime.AddActorStatusEffect(player->sessionId, player->ActorId(), 230106U, 1U, 1U, UINT32_MAX, 0U).Succeeded());
    REQUIRE(runtime.AddActorStatusEffect(player->sessionId, player->ActorId(), 223180U, 1U, 1U, UINT32_MAX, 0U).Succeeded());
    REQUIRE(runtime.AddActorStatusEffect(player->sessionId, player->ActorId(), 223999U, 1U, 0U, UINT32_MAX, 0U).Succeeded());
    REQUIRE(modifier(128U) == 7);

    // A pending Cleanse transaction holds Poison and a second status through the KO.
    player->cleanseMedicinePending = true;
    player->cleanseMedicineStatusIds.push_back(223011U);
    player->cleanseMedicineStatusIds.push_back(223012U);

    const auto killed = runtime.DamagePlayer(player->sessionId, 0x300U, 65535U, 1000U);
    REQUIRE(killed.Succeeded());
    REQUIRE(player->IsKO());

    CHECK_FALSE(statusPresent(223209U));
    CHECK(player->character->parameters.attack == baseAttack);
    CHECK_FALSE(statusPresent(230106U));
    // The Fists stance and Well Fed each announce their loss.
    CHECK(lossRows(killed.clientSends) == 2);
    CHECK(statusPresent(223011U));
    CHECK(statusPresent(223012U));
    CHECK(modifier(128U) == 7);
    CHECK(statusPresent(223180U));
    CHECK_FALSE(statusPresent(223999U));

    const auto acceptRaise = [&]
    {
        REQUIRE(runtime.OfferRaise(player->sessionId, raiser->ActorId(), false));
        REQUIRE(player->pendingRaiseOffer.has_value());
        const auto accepted = runtime.ResolveConfirmationOffer(player->sessionId, false, player->pendingRaiseOffer->variation, 1U);
        REQUIRE(accepted.error == MapRuntimeError::None);
    };

    // A Raise cannot outrun the held cleanup: the player stays KO.
    acceptRaise();
    REQUIRE(player->IsKO());
    CHECK(statusPresent(223011U));
    CHECK(statusPresent(223012U));

    // The refusal path releases the hold on Poison without a death cleanup of
    // its own; the next status tick clears Poison and reverses its modifier
    // while the other status stays held.
    player->cleanseMedicineStatusIds.erase(player->cleanseMedicineStatusIds.begin());
    const auto tick = runtime.TickStatusEffectsAt(player->sessionId, 1010000U);
    REQUIRE(tick.Succeeded());
    CHECK_FALSE(statusPresent(223011U));
    CHECK(statusPresent(223012U));
    CHECK(modifier(128U) == 0);
    CHECK(lossRows(tick.clientSends) == 1);
    CHECK(statusPresent(223180U));
    CHECK_FALSE(statusPresent(223999U));

    // Once the hold clears, the Raise itself clears what the KO sweep could
    // not, because no KO tick follows a revive.
    acceptRaise();
    REQUIRE(player->IsKO());
    player->cleanseMedicinePending = false;
    player->cleanseMedicineStatusIds.clear();
    acceptRaise();
    REQUIRE_FALSE(player->IsKO());
    CHECK_FALSE(statusPresent(223012U));
    CHECK_FALSE(statusPresent(223209U));
    CHECK_FALSE(statusPresent(223011U));
    CHECK_FALSE(statusPresent(230106U));
    CHECK(modifier(128U) == 0);
    CHECK(player->character->parameters.attack == baseAttack);
    CHECK(statusPresent(223180U));
    CHECK_FALSE(statusPresent(223999U));
}

namespace
{

constexpr std::uint16_t kWornHelmLevel = 30U;

// Real helm 8011608 (equipment level 30) at the given condition in the helm
// slot, GLA at the helm level, with two Grade 1 Dark Matter beside it.
bahamut::map::CharacterCore MakeWornHelmCharacter(const std::uint32_t condition, const std::uint32_t experience = 0U)
{
    using namespace bahamut::map;
    auto character                      = MakeCharacter();
    character.tribe                     = 1U;
    character.parameters.mainSkill      = bahamut::ClassId::Gla;
    character.parameters.mainSkillLevel = character.classLevels.gla = kWornHelmLevel;
    character.classExperience.gla                                   = experience;
    character.restBonus                                             = 0U;
    character.currentJob                                            = bahamut::kNoClassId;
    character.statusEffects.clear();
    auto* normal = FindCharacterItemPackage(character, kCharacterItemPackageNormal);
    BAHAMUT_REQUIRE(normal != nullptr, "worn helm fixture must own Normal inventory");
    CharacterInventoryItem item;
    item.serverItemId = 7100U;
    item.itemId       = 8011608U;
    item.quantity = item.quality = 1U;
    item.modifiers.emplace();
    item.modifiers->durability = condition;
    CharacterInventoryItem material;
    material.serverItemId             = 7200U;
    material.itemId                   = 10013001U;
    material.quantity                 = 2U;
    material.quality                  = 1U;
    normal->items                     = { item, material };
    character.activeEquipment.entries = { { 8U, item.serverItemId, item.itemId, 0U } };
    return character;
}

bahamut::map::CharacterInventoryItem& WornHelm(bahamut::map::CharacterCore& character)
{
    auto* normal = FindCharacterItemPackage(character, bahamut::map::kCharacterItemPackageNormal);
    BAHAMUT_REQUIRE((normal != nullptr && !normal->items.empty()), "worn helm must stay in Normal inventory");
    return normal->items.front();
}

// Defense a fresh projection of the character inventory yields with the helm
// at the given condition.
std::uint16_t FreshDefense(
    bahamut::map::LuaHostMapRuntime& lua,
    bahamut::map::CharacterCore      character,
    const std::uint32_t              condition)
{
    using namespace bahamut::map;
    WornHelm(character).modifiers->durability = condition;
    const auto bonuses                        = lua.CalculateEquipmentBonuses(character);
    BAHAMUT_REQUIRE(bonuses.has_value(), "equipment projection must calculate");
    BAHAMUT_REQUIRE(RecalculatePlayerParameters(character, *bonuses), "fresh projection must calculate");
    return static_cast<std::uint16_t>(character.parameters.defense);
}

// The last Defense the client was told, or nothing if no stat packet was sent.
std::optional<std::uint16_t> LastPublishedDefense(const std::vector<bahamut::protocol::SubPacket>& sends)
{
    std::optional<std::uint16_t> defense;
    for (const auto& packet : sends)
    {
        if (const auto field = FindProperty(packet, "charaWork.battleTemp.generalParameter[18]"))
        {
            defense = ReadUInt16At(packet.payload, field->valueOffset);
        }
    }
    return defense;
}

// A solo kill at the given class experience breaks the worn helm (condition 1).
void ExpectKillWearReprojectsStats(const std::uint32_t startExperience, const bool levelsUp)
{
    using namespace bahamut::map;

    struct SettingsRestore
    {
        MapSettings previous = ActiveMapSettings();

        ~SettingsRestore()
        {
            SetActiveMapSettings(previous);
        }
    } restore;

    auto settings                       = restore.previous;
    settings.gearWearEnabled            = true;
    settings.gearWearMobKillLossPercent = 1.0;
    SetActiveMapSettings(settings);

    QueryItems query;
    const auto catalog = query.GetItems();
    BAHAMUT_REQUIRE(catalog.Succeeded(), "production equipment catalog must load");
    const auto helm = std::ranges::find(catalog.entries, 8011608U, &MapLuaItemEntry::itemId);
    BAHAMUT_REQUIRE((helm != catalog.entries.end() && helm->durability > 0 && helm->equipmentLevel >= 10 && helm->equipmentLevel <= kWornHelmLevel), "real helm must wear on a kill and count at the fixture level");

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(MakeWornHelmCharacter(1U, startExperience));
    auto                                                      zones = MakeZoneRegistry();
    bahamut::lua::LuaHost                                     host(bahamut::test::map_lua_runtime::ProjectScriptsRoot());
    LuaHostMapRuntime                                         lua(host, {}, {}, catalog.entries);
    SeededMapRuntime                                          runtime(zones, lua);
    runtime.SetLevelGrowth(MakeTestLevelGrowth());
    BAHAMUT_REQUIRE(runtime.ProcessSessionBegin({ 0x100U, true }).Succeeded(), "kill wear owner must load");
    auto* player = runtime.Sessions().GetSession(0x100U);
    BAHAMUT_REQUIRE((player != nullptr && player->character.has_value()), "kill wear owner must exist");
    BAHAMUT_REQUIRE(runtime.RecalculatePlayerStats(*player), "intact helm stats must project");
    const auto intactDefense = player->character->parameters.defense;
    BAHAMUT_REQUIRE(intactDefense == FreshDefense(lua, *player->character, 1U), "login projection must count the intact helm");
    BAHAMUT_REQUIRE(intactDefense > FreshDefense(lua, *player->character, 0U), "intact helm must contribute defense");
    static_cast<void>(runtime.ProcessDrainPendingSends(0x100U));

    auto& mob   = runtime.Mobs().GetOrCreate(0x550U);
    mob.actorId = 0x550U;
    mob.classId = 2100509U;
    mob.level   = kWornHelmLevel;
    mob.hpMax = mob.hp = 50U;
    mob.position       = player->character->position;
    mob.zoneId         = player->zoneId;
    mob.isHostile      = false;
    mob.allegiance     = kEnemyTargetingAllegiance;
    const auto kill    = runtime.DamageMob(0x550U, 0x100U, 50U);
    BAHAMUT_REQUIRE(kill.Succeeded(), "real lethal damage must reach kill wear");

    player = runtime.Sessions().GetSession(0x100U);
    BAHAMUT_REQUIRE(player != nullptr, "kill wear owner must remain");
    BAHAMUT_REQUIRE(WornHelm(*player->character).modifiers->durability == 0U, "kill must break the helm");
    BAHAMUT_REQUIRE(player->character->classLevels.gla == static_cast<std::uint16_t>(kWornHelmLevel + (levelsUp ? 1U : 0U)), "the kill must level the class only when expected");
    const auto brokenDefense = FreshDefense(lua, *player->character, 0U);
    BAHAMUT_REQUIRE(FreshDefense(lua, *player->character, 1U) > brokenDefense, "the broken helm must change the projection at the resulting level");
    BAHAMUT_REQUIRE(player->character->parameters.defense == brokenDefense, "character defense must drop with the break");
    BAHAMUT_REQUIRE(player->defense == brokenDefense, "battle entity must agree with the broken-helm stats");

    auto sends = kill.clientSends;
    for (auto& packet : runtime.ProcessDrainPendingSends(0x100U).clientSends)
    {
        sends.push_back(std::move(packet));
    }
    BAHAMUT_REQUIRE(LastPublishedDefense(sends) == brokenDefense, "the client must be told the broken-helm defense last");
}

} // namespace

TEST_CASE("Normal kill wear that breaks equipment reprojects stats", "[map][battle][inventory][lua][database][durability][map-runtime-battle-ko]")
{
    ExpectKillWearReprojectsStats(0U, false);
}

TEST_CASE("Leveling kill that breaks equipment keeps the broken projection", "[map][battle][inventory][lua][database][durability][map-runtime-battle-ko]")
{
    // One point short of level 31 in the test growth table (38000 to next).
    ExpectKillWearReprojectsStats(37999U, true);
}

TEST_CASE("Self repair of broken equipment reprojects stats", "[map][battle][inventory][lua][database][durability][map-runtime-battle-ko]")
{
    using namespace bahamut::map;
    QueryItems query;
    auto       catalog = query.GetItems();
    BAHAMUT_REQUIRE(catalog.Succeeded(), "production equipment catalog must load");
    const auto helm = std::ranges::find(catalog.entries, 8011608U, &MapLuaItemEntry::itemId);
    BAHAMUT_REQUIRE((helm != catalog.entries.end() && helm->durability > 0), "real helm must have a durability track");
    // The behavior under test is the stat join, so clear the class-level repair gate.
    helm->isRepairable       = true;
    helm->repairSkill        = 0;
    helm->repairLevel        = 0;
    helm->repairItem         = 10013001U;
    helm->repairItemQuantity = 1U;

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(MakeWornHelmCharacter(0U));
    auto                                                      zones = MakeZoneRegistry();
    bahamut::lua::LuaHost                                     host(bahamut::test::map_lua_runtime::ProjectScriptsRoot());
    LuaHostMapRuntime                                         lua(host, {}, {}, catalog.entries);
    SeededMapRuntime                                          runtime(zones, lua);
    BAHAMUT_REQUIRE(runtime.ProcessSessionBegin({ 0x100U, true }).Succeeded(), "repair owner must load");
    auto* player = runtime.Sessions().GetSession(0x100U);
    BAHAMUT_REQUIRE((player != nullptr && player->character.has_value()), "repair owner must exist");
    BAHAMUT_REQUIRE(runtime.RecalculatePlayerStats(*player), "broken helm stats must project");
    const auto brokenDefense = player->character->parameters.defense;
    const auto repairedValue = static_cast<std::uint32_t>(helm->durability);
    BAHAMUT_REQUIRE(brokenDefense == FreshDefense(lua, *player->character, 0U), "login projection must exclude the broken helm");
    const auto repairedDefense = FreshDefense(lua, *player->character, repairedValue);
    BAHAMUT_REQUIRE(repairedDefense > brokenDefense, "fixture must make the repaired projection differ");

    const auto repair = runtime.Inventory().ItemPackageRepairItem(0x100U, 0x100U, kCharacterItemPackageNormal, 0U);
    BAHAMUT_REQUIRE(repair.Succeeded(), "self repair must save");
    BAHAMUT_REQUIRE(WornHelm(*player->character).modifiers->durability == repairedValue, "repair must restore full condition");
    BAHAMUT_REQUIRE(player->character->parameters.defense == repairedDefense, "character defense must return with the repair");
    BAHAMUT_REQUIRE((player->defense == repairedDefense && player->HpMax() == player->character->parameters.hpMax), "battle entity must agree with the repaired stats");
    BAHAMUT_REQUIRE(LastPublishedDefense(repair.clientSends) == repairedDefense, "the client must be told the repaired defense");
}

// Well Fed and Medicated carry the death flag, so a KO clears them.
TEST_CASE("Death clears Well Fed and Medicated like an ordinary buff and keeps a status without the flag", "[map][status][ko][map-runtime-battle-ko]")
{
    using namespace bahamut::map;
    PrimedMapRuntime primed(MakeCharacter());
    auto&            runtime = primed.runtime;
    auto*            session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    REQUIRE(session->character.has_value());
    session->character->statusEffects.clear();
    session->statusEffects.RemoveAll();

    // Flag words are the sql/status_effects.sql values: the death and dispel
    // bits on Haste and both consumables, no flags on the kept status.
    StatusEffectCatalog catalog;
    for (const std::uint32_t id : { 223002U, 223998U, 223999U })
    {
        catalog.Add(id, { false, 30331 }, AddPolicy::Replace, 9U);
    }
    catalog.Add(223180U, { false, 30331 }, AddPolicy::Replace, 0U);
    runtime.SetStatusEffectCatalog(std::move(catalog));
    for (const std::uint32_t id : { 223002U, 223998U, 223999U, 223180U })
    {
        REQUIRE(runtime.AddActorStatusEffect(0x100, 0x100, id, 1U, 0U, UINT32_MAX, 0U).Succeeded());
    }

    session->character->parameters.hp = 5;
    static_cast<void>(runtime.DamagePlayer(0x100, 0x200, 999, 1000));
    REQUIRE(session->IsKO());

    const auto held = [&](const std::uint32_t id)
    {
        return session->statusEffects.Has(ToEffectId(id - kCharacterStatusEffectIdBase)) ||
               std::any_of(session->character->statusEffects.begin(), session->character->statusEffects.end(), [id](const CharacterStatusEffect& row)
                           {
                               return row.statusId == id;
                           });
    };
    CHECK_FALSE(held(223002U));
    CHECK_FALSE(held(223998U));
    CHECK_FALSE(held(223999U));
    CHECK(held(223180U));
}

namespace
{

// A KO with a consumable status held by a pending save: the ordinary buff is
// cleared, the consumable stays, and the revive is not delayed by it.
void RequireHeldConsumableOutlastsKo(const std::uint32_t consumableId, void (*holdSave)(bahamut::map::MapSession&))
{
    using namespace bahamut::map;
    PrimedMapRuntime primed(MakeCharacter());
    auto&            runtime = primed.runtime;
    auto*            session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    REQUIRE(session->character.has_value());
    session->character->statusEffects.clear();
    session->statusEffects.RemoveAll();

    StatusEffectCatalog catalog;
    for (const std::uint32_t id : { 223002U, consumableId })
    {
        catalog.Add(id, { false, 30331 }, AddPolicy::Replace, 9U);
    }
    runtime.SetStatusEffectCatalog(std::move(catalog));
    for (const std::uint32_t id : { 223002U, consumableId })
    {
        REQUIRE(runtime.AddActorStatusEffect(0x100, 0x100, id, 1U, 0U, UINT32_MAX, 0U).Succeeded());
    }
    holdSave(*session);

    session->character->parameters.hp = 5;
    static_cast<void>(runtime.DamagePlayer(0x100, 0x200, 999, 1000));
    REQUIRE(session->IsKO());

    const auto held = [&](const std::uint32_t id)
    {
        return std::any_of(session->character->statusEffects.begin(), session->character->statusEffects.end(), [id](const CharacterStatusEffect& row)
                           {
                               return row.statusId == id;
                           });
    };
    CHECK_FALSE(held(223002U));
    CHECK(held(consumableId));

    CHECK(runtime.RevivePlayer(0x100).Succeeded());
    CHECK_FALSE(session->IsKO());
    CHECK_FALSE(held(223002U));
    CHECK(held(consumableId));
}

} // namespace

TEST_CASE("A KO keeps Well Fed held by a pending food save and does not delay the revive", "[map][status][ko][raise][map-runtime-battle-ko]")
{
    RequireHeldConsumableOutlastsKo(223999U, [](bahamut::map::MapSession& session)
                                    {
                                        session.foodReloadPending = true;
                                    });
}

TEST_CASE("A KO keeps Medicated held by a pending medicine save and does not delay the revive", "[map][status][ko][raise][map-runtime-battle-ko]")
{
    RequireHeldConsumableOutlastsKo(223998U, [](bahamut::map::MapSession& session)
                                    {
                                        session.resourceMedicineSaving = true;
                                    });
}
