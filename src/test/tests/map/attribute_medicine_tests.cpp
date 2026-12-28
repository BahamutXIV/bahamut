#include "actor/actor_status_update.h"
#include "actor/attribute_medicine.h"
#include "harness/starter_actions.h"
#include "lua/items.h"
#include "map/map_runtime_movement.h"
#include "map_lua_runtime_tests_common.h"
#include "map_runtime_tests_common.h"
#include "map_static_data.h"
#include "mob/mob_state.h"
#include "utils/charutils.h"
#include "world/route/character_zone.h"
#include "zone/zone_in.h"

#include <algorithm>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <chrono>
#include <cmath>

namespace
{
namespace itemTest = bahamut::test::map_lua_runtime;
using namespace bahamut::map;

struct AttributeCase
{
    std::uint32_t item;
    std::uint32_t status;
    std::uint32_t percent;
    std::uint32_t cap;
    std::uint32_t secondaryPercent;
    std::uint32_t secondaryCap;
    std::uint32_t duration;
    std::uint32_t recast;
};

constexpr std::array<AttributeCase, 4> attributeCases = { {
    { 3020511U, 300014U, 5U, 250U, 0U, 0U, 600U, 900U },
    { 3020512U, 300007U, 22U, 20U, 26U, 45U, 30U, 220U },
    { 3020521U, 300010U, 22U, 20U, 24U, 40U, 30U, 220U },
    { 3020537U, 300015U, 22U, 90U, 20U, 60U, 40U, 230U },
} };

std::uint64_t AttributeTestNow()
{
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                          std::chrono::system_clock::now().time_since_epoch())
                                          .count());
}

std::uint32_t ExpectedAttributeAmount(std::uint16_t base, std::uint32_t percent, std::uint32_t cap)
{
    if (base == 0U || percent == 0U)
    {
        return 0U;
    }
    return std::min(cap, std::max(1U, static_cast<std::uint32_t>(base) * percent / 100U));
}

std::uint64_t ExpectedAttributePair(const AttributeCase& spec, const CharacterParameters& base)
{
    const auto primaryBase   = spec.status == 300014U ? base.hpMax : spec.status == 300007U ? base.strength
                                                                 : spec.status == 300010U   ? base.intelligence
                                                                                            : base.attack;
    const auto secondaryBase = spec.status == 300007U ? base.attack : base.attackMagicPotencyBonus;
    return ExpectedAttributeAmount(primaryBase, spec.percent, spec.cap) |
           (static_cast<std::uint64_t>(ExpectedAttributeAmount(secondaryBase, spec.secondaryPercent, spec.secondaryCap)) << 32U);
}

std::vector<MapLuaStaticActorEntry> AttributeItemActors()
{
    constexpr auto                        owner = kStaticActorIdBase | 21007U;
    const std::array<StaticActorEntry, 1> entries{ { { owner, "ItemCommand", StaticActorKind::Command } } };
    const auto                            built = BuildStaticActors(entries);
    REQUIRE(built.Succeeded());
    return BuildMapLuaStaticActorEntries(built.actors);
}

MapSession AttributeSeed(std::uint32_t item, const ItemsResult& catalog, bool withFood = false, std::uint8_t quality = 1U)
{
    auto seed = itemTest::MakeSession();
    seed.character->statusEffects.clear();
    seed.character->parameters.hp = seed.character->parameters.hpMax = 100U;
    seed.character->parameters.mainSkillLevel = seed.character->classLevels.gla = 10U;
    seed.character->itemPackages                                                = { { kCharacterItemPackageNormal,
                                                                                      { itemTest::MakeInventoryItem(9007199254740993ULL, item, 2U, quality) } } };
    const auto gear                                                             = std::find_if(catalog.entries.begin(), catalog.entries.end(), [](const auto& entry)
                                                                                               {
                                       return entry.itemId == 9040001U;
                                                                                               });
    REQUIRE(gear != catalog.entries.end());
    auto choker                  = itemTest::MakeInventoryItem(9007199254740994ULL, 9040001U, 1U, 1U);
    choker.modifiers             = CharacterItemModifiers{};
    choker.modifiers->durability = gear->durability;
    seed.character->itemPackages.front().items.push_back(choker);
    seed.character->activeEquipment.classId = bahamut::ClassId::Gla;
    seed.character->activeEquipment.entries = { { 16U, choker.serverItemId, choker.itemId, std::size_t{ 1 } } };
    if (withFood)
    {
        seed.character->itemPackages.front().items.push_back(
            itemTest::MakeInventoryItem(9007199254740995ULL, 3010003U, 2U, 1U));
    }
    return seed;
}

struct AttributeFixture
{
    ItemsResult                                               catalog;
    MapSession                                                seed;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface;
    ZoneRegistry                                              zones;
    bahamut::lua::LuaHost                                     host;
    LuaHostMapRuntime                                         lua;
    SeededMapRuntime                                          runtime;

    explicit AttributeFixture(std::uint32_t item, bool withFood = false, std::uint8_t quality = 1U)
    : catalog{ ItemsError::None, {}, bahamut::test::ProductionMapStaticData()->items }
    , seed(AttributeSeed(item, catalog, withFood, quality))
    , dbInterface(*seed.character)
    , zones(itemTest::MakeZoneRegistry())
    , host(itemTest::ProjectScriptsRoot())
    , lua(host, AttributeItemActors(), {}, catalog.entries)
    , runtime(zones, lua)
    {
        REQUIRE(catalog.Succeeded());
        REQUIRE(host.StartupSucceeded());
        REQUIRE(runtime.ProcessSessionBegin({ seed.sessionId, true }).Succeeded());
        REQUIRE(Player()->character->parameters.hp > 0U);
        REQUIRE(Player()->character->parameters.attack == 81U);
        REQUIRE(Player()->character->parameters.attackMagicPotencyBonus == 2U);
        static_cast<void>(runtime.ProcessDrainPendingSends(seed.sessionId));
    }

    MapSession* Player()
    {
        auto* player = runtime.Sessions().GetSession(seed.sessionId);
        REQUIRE(player);
        return player;
    }

    std::vector<bahamut::protocol::SubPacket> Use(std::uint16_t slot = 0U)
    {
        const auto                actor = Player()->ActorId();
        std::vector<std::uint8_t> params{ 0x07U, static_cast<std::uint8_t>(actor >> 24U), static_cast<std::uint8_t>(actor >> 16U), static_cast<std::uint8_t>(actor >> 8U), static_cast<std::uint8_t>(actor), static_cast<std::uint8_t>(slot >> 8U), static_cast<std::uint8_t>(slot), static_cast<std::uint8_t>(kCharacterItemPackageNormal) };
        itemTest::AppendLuaEnd(params);
        const auto packet = itemTest::BuildEventStartPacket(seed.sessionId, actor, kStaticActorIdBase | 21007U, 0U, 0U, 0U, "commandContent", params);
        REQUIRE(packet);
        auto result  = itemTest::ProcessClientSubPacket(runtime, *packet);
        auto pending = runtime.ProcessDrainPendingSends(seed.sessionId);
        result.clientSends.insert(result.clientSends.end(), pending.clientSends.begin(), pending.clientSends.end());
        return result.clientSends;
    }

    std::size_t QueryCount(std::string_view sql) const
    {
        const auto& calls = dbInterface.db.calls();
        return static_cast<std::size_t>(std::count_if(calls.begin(), calls.end(), [&](const auto& call)
                                                      {
                                                          return call.query == sql;
                                                      }));
    }
};

CharacterStatusEffect SelectedAttributeRow(const CharacterCore& character, std::uint32_t status)
{
    const auto found = std::find_if(character.statusEffects.begin(), character.statusEffects.end(), [&](const auto& row)
                                    {
                                        return row.statusId == status;
                                    });
    REQUIRE(found != character.statusEffects.end());
    CHECK(std::count_if(character.statusEffects.begin(), character.statusEffects.end(), [&](const auto& row)
                        {
                            return row.statusId == status;
                        }) == 1);
    return *found;
}

std::size_t AttributeAnimationCount(std::span<const bahamut::protocol::SubPacket> sends, std::uint32_t actor, std::uint64_t animation = 0x05FA1001U)
{
    std::size_t count = 0U;
    for (const auto& packet : sends)
    {
        if (itemTest::HasOpcode(packet, bahamut::protocol::MapServerOpcode::Unknown0xDA) &&
            packet.payload.size() >= 8U && itemTest::ReadUInt64At(packet.payload, 0U) == animation)
        {
            CHECK(packet.header.sourceId == actor);
            REQUIRE(packet.gameMessage);
            CHECK(packet.gameMessage->timestamp == 0U);
            ++count;
        }
    }
    return count;
}

void CheckAttributeProperty(std::span<const bahamut::protocol::SubPacket> sends,
                            std::uint32_t                                 actor,
                            std::string_view                              name,
                            std::uint32_t                                 expected)
{
    bool found = false;
    for (const auto& packet : sends)
    {
        if (itemTest::HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorProperty))
        {
            if (const auto property = ::FindProperty(packet, name))
            {
                found = true;
                CHECK(packet.header.sourceId == actor);
                CHECK(property->size == 2U);
                CHECK(::ReadUInt16At(packet.payload, property->valueOffset) == expected);
            }
        }
    }
    CHECK(found);
}

void CheckHiddenAttributeSnapshot(std::span<const bahamut::protocol::SubPacket> sends, std::uint32_t status)
{
    bool found = false;
    for (const auto& packet : sends)
    {
        if (itemTest::HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorStatusAll))
        {
            found = true;
            REQUIRE(packet.payload.size() >= 40U);
            bool medicated = false;
            for (std::size_t index = 0U; index < 20U; ++index)
            {
                const auto effect = itemTest::ReadUInt16At(packet.payload, index * 2U);
                CHECK(effect != static_cast<std::uint16_t>(status - kCharacterStatusEffectIdBase));
                medicated = medicated || effect == 23998U;
            }
            CHECK(medicated);
        }
    }
    CHECK(found);
}

MobState& EnmityMedicineMob(AttributeFixture& fixture, std::uint32_t id, double enmity, MobAIState state = MobAIState::Engaged)
{
    auto* player = fixture.Player();
    auto& mob    = fixture.runtime.Mobs().GetOrCreate(id);
    mob.zoneId   = player->zoneId;
    mob.position = mob.homePosition = player->character->position;
    mob.hp = mob.hpMax = 1000U;
    mob.isHostile      = true;
    mob.noAutoAttack   = true;
    mob.noCast         = true;
    mob.currentAIState = state;
    mob.enmity.AddEnmity(player->ActorId(), enmity);
    return mob;
}

} // namespace

TEST_CASE("Potion ItemCommand shows the drinker's new HP to a nearby player", "[map][lua][medicine][inventory][database][attribute-medicine]")
{
    using bahamut::protocol::MapServerOpcode;
    const bool       inParty = GENERATE(false, true);
    AttributeFixture fixture(3020001U);
    auto             observer = itemTest::MakeSession();
    observer.sessionId = observer.character->id = 0x200U;
    observer.character->name                    = "MedicineObserver";
    observer.character->statusEffects.clear();
    observer.character->itemPackages.clear();
    fixture.dbInterface.db.AddCharacter(*observer.character);
    REQUIRE(fixture.runtime.ProcessSessionBegin({ observer.sessionId, true }).Succeeded());
    const auto actor = fixture.Player()->ActorId();
    for (const auto id : { fixture.seed.sessionId, observer.sessionId })
    {
        auto* live = fixture.runtime.Sessions().GetSession(id);
        REQUIRE(live);
        live->zoneInComplete = true;
        live->updatesLocked  = false;
        if (inParty)
        {
            live->currentParty = MapPartyState{ 1U, actor, { actor, observer.sessionId } };
        }
        REQUIRE(fixture.runtime.Players().AddOrMovePlayer(*live, PlanLoginZoneIn(*live, fixture.zones)).Succeeded());
    }
    fixture.Player()->SetHp(1U);
    static_cast<void>(fixture.runtime.ProcessDrainPendingSends(fixture.seed.sessionId));
    static_cast<void>(fixture.runtime.ProcessDrainPendingSends(observer.sessionId));
    static_cast<void>(fixture.Use());
    REQUIRE(fixture.Player()->character->itemPackages.front().items.front().quantity == 1U);
    const auto  seen     = fixture.runtime.ProcessDrainPendingSends(observer.sessionId).clientSends;
    std::size_t vitals   = 0U;
    std::size_t statuses = 0U;
    for (const auto& packet : seen)
    {
        const auto opcode = packet.GameOpcode();
        REQUIRE(opcode);
        CHECK_FALSE((*opcode >= static_cast<std::uint16_t>(MapServerOpcode::InventorySetBegin) &&
                     *opcode <= static_cast<std::uint16_t>(MapServerOpcode::InventoryRemoveX64)));
        CHECK_FALSE(itemTest::HasOpcode(packet, MapServerOpcode::InventoryBeginChange));
        CHECK_FALSE(itemTest::HasOpcode(packet, MapServerOpcode::InventoryEndChange));
        if (packet.header.sourceId != actor)
        {
            continue;
        }
        if (itemTest::PayloadContainsString(packet, "charaWork/stateAtQuicklyForAll"))
        {
            ++vitals;
        }
        if (itemTest::HasOpcode(packet, MapServerOpcode::SetActorStatusAll))
        {
            ++statuses;
        }
    }
    CHECK(vitals == 1U);
    CHECK(statuses == (inParty ? 1U : 0U));
}

TEST_CASE("Enmity ItemCommand scales damage enmity until its status expires", "[map][lua][medicine][enmity][inventory][status][database][attribute-medicine]")
{
    const bool       maddening = GENERATE(true, false);
    AttributeFixture fixture(maddening ? 3020305U : 3020405U);
    auto*            player   = fixture.Player();
    const auto       actor    = player->ActorId();
    auto&            first    = EnmityMedicineMob(fixture, 0x40001001U, 150.0);
    const auto       statusId = maddening ? 223087U : 223192U;
    const auto       effectId = ToEffectId(statusId - kCharacterStatusEffectIdBase);
    player->currentTarget     = first.actorId;
    REQUIRE(fixture.runtime.DamageMob(first.actorId, actor, 100U).Succeeded());
    REQUIRE(first.enmity.EnmityForEntity(actor) == 250.0);
    const auto debits     = fixture.QueryCount(kUpdateServerItemQuantitySql);
    bool       committing = false;
    fixture.dbInterface.db.onNextCommit([&]
                                        {
                                            CHECK(player->resourceMedicineSaving);
                                            CHECK(first.enmity.EnmityForEntity(actor) == 250.0);
                                            CHECK_FALSE(player->statusEffects.Has(effectId));
                                            committing = true;
                                        });
    const auto began = AttributeTestNow();
    const auto sends = fixture.Use();
    const auto ended = AttributeTestNow();
    REQUIRE(committing);
    CHECK(first.enmity.EnmityForEntity(actor) == 250.0);
    const auto row = SelectedAttributeRow(*player->character, statusId);
    CHECK(row.duration == 60U);
    CHECK(row.magnitude == (maddening ? 100U : 80U));
    CHECK(row.tick == 0U);
    CHECK(row.tier == 1U);
    const auto* live = player->statusEffects.Get(effectId);
    REQUIRE(live);
    CHECK(live->durationMs == 60000U);
    CHECK(live->ExpiresAt() >= began + 60000U);
    CHECK(live->ExpiresAt() <= ended + 60000U);
    const auto expiry = live->ExpiresAt();
    const auto saved  = LoadCharacterCore(actor);
    REQUIRE(saved.Succeeded());
    CHECK(SameAttributeMedicineRow(SelectedAttributeRow(*saved.character, statusId), row));
    CHECK(player->character->itemPackages.front().items.front().quantity == 1U);
    CHECK(SelectedAttributeRow(*player->character, 223998U).duration == 60U);
    CHECK(player->statusEffects.Has(ToEffectId(23998U)));
    CHECK(player->resourceMedicineRecastUntil >= began + 240000U);
    CHECK(player->resourceMedicineRecastUntil <= ended + 240000U);
    CHECK(AttributeAnimationCount(sends, actor) == 1U);
    bool statusShown = false;
    for (const auto& packet : sends)
    {
        if (itemTest::HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorStatusAll))
        {
            REQUIRE(packet.payload.size() >= 40U);
            for (std::size_t index = 0U; index < 20U; ++index)
            {
                statusShown = statusShown || itemTest::ReadUInt16At(packet.payload, index * 2U) == statusId - kCharacterStatusEffectIdBase;
            }
        }
    }
    CHECK(statusShown);
    REQUIRE(fixture.runtime.DamageMob(first.actorId, actor, 100U).Succeeded());
    REQUIRE(first.enmity.EnmityForEntity(actor).has_value());
    CHECK(*first.enmity.EnmityForEntity(actor) == Catch::Approx(maddening ? 450.0 : 270.0));
    static_cast<void>(fixture.runtime.TickStatusEffectsAt(fixture.seed.sessionId, expiry));
    CHECK_FALSE(player->statusEffects.Has(effectId));
    REQUIRE(fixture.runtime.DamageMob(first.actorId, actor, 100U).Succeeded());
    REQUIRE(first.enmity.EnmityForEntity(actor).has_value());
    CHECK(*first.enmity.EnmityForEntity(actor) == Catch::Approx(maddening ? 550.0 : 370.0));
    CHECK(AttributeAnimationCount(fixture.Use(), actor) == 0U);
    CHECK(player->character->itemPackages.front().items.front().quantity == 1U);
    CHECK(fixture.QueryCount(kUpdateServerItemQuantitySql) == debits + 1U);
}

TEST_CASE("Enmity ItemCommand consumes medicine without an engaged enemy", "[map][lua][medicine][enmity][inventory][database][attribute-medicine]")
{
    const auto       item        = GENERATE(3020305U, 3020405U);
    const bool       highQuality = GENERATE(false, true);
    AttributeFixture fixture(item, false, static_cast<std::uint8_t>(highQuality ? 2U : 1U));
    auto*            player = fixture.Player();
    auto&            idle   = EnmityMedicineMob(fixture, 0x40001001U, 150.0, MobAIState::Idle);
    const auto       sends  = fixture.Use();
    CHECK(idle.enmity.EnmityForEntity(player->ActorId()) == 150.0);
    CHECK(idle.currentAIState == MobAIState::Idle);
    CHECK(player->character->itemPackages.front().items.front().quantity == 1U);
    CHECK(SelectedAttributeRow(*player->character, 223998U).duration == 60U);
    CHECK(player->statusEffects.Has(ToEffectId(23998U)));
    const auto row = SelectedAttributeRow(*player->character, item == 3020305U ? 223087U : 223192U);
    CHECK(row.duration == (highQuality ? 66U : 60U));
    CHECK(row.magnitude == (item == 3020305U ? (highQuality ? 110U : 100U) : (highQuality ? 88U : 80U)));
    CHECK(AttributeAnimationCount(sends, player->ActorId()) == 1U);
}

TEST_CASE("Enmity ItemCommand reload publishes only a saved debit once", "[map][lua][medicine][enmity][inventory][database][attribute-medicine]")
{
    const bool       maddening = GENERATE(true, false);
    const bool       lostAck   = GENERATE(true, false);
    AttributeFixture fixture(maddening ? 3020305U : 3020405U);
    auto*            player = fixture.Player();
    const auto       actor  = player->ActorId();
    auto&            mob    = EnmityMedicineMob(fixture, 0x40001001U, 150.0);
    player->currentTarget   = mob.actorId;
    auto&      newlyEngaged = EnmityMedicineMob(fixture, 0x40001002U, 40.0, MobAIState::Idle);
    const auto debits       = fixture.QueryCount(kUpdateServerItemQuantitySql);
    if (lostAck)
    {
        fixture.dbInterface.db.onNextCommit([&]
                                            {
                                                CHECK(mob.enmity.EnmityForEntity(actor) == 150.0);
                                                mob.enmity.AddEnmity(actor, 7.0);
                                                newlyEngaged.currentAIState = MobAIState::Engaged;
                                            },
                                            true);
    }
    else
    {
        fixture.dbInterface.db.onFailureOnce(std::string(kSavePlayerStatusEffectSql), 1U);
    }
    CHECK(AttributeAnimationCount(fixture.Use(), actor) == 0U);
    CHECK(mob.enmity.EnmityForEntity(actor) == (lostAck ? 157.0 : 150.0));
    CHECK(newlyEngaged.enmity.EnmityForEntity(actor) == 40.0);
    CHECK(player->character->itemPackages.front().items.front().quantity == 2U);
    CHECK(player->resourceMedicineInventoryUnknown == lostAck);
    fixture.runtime.TickMobMaintenance(1U);
    const auto recovered = fixture.runtime.ProcessDrainPendingSends(fixture.seed.sessionId);
    if (!lostAck)
    {
        CHECK(mob.enmity.EnmityForEntity(actor) == 150.0);
        CHECK(newlyEngaged.enmity.EnmityForEntity(actor) == 40.0);
        CHECK(player->character->itemPackages.front().items.front().quantity == 2U);
        CHECK_FALSE(player->statusEffects.Has(ToEffectId(23998U)));
        CHECK_FALSE(player->statusEffects.Has(ToEffectId((maddening ? 223087U : 223192U) - kCharacterStatusEffectIdBase)));
        CHECK_FALSE(player->resourceMedicineInventoryUnknown);
        CHECK(AttributeAnimationCount(recovered.clientSends, actor) == 0U);
        return;
    }
    CHECK(mob.enmity.EnmityForEntity(actor) == 157.0);
    CHECK(newlyEngaged.enmity.EnmityForEntity(actor) == 40.0);
    CHECK(player->character->itemPackages.front().items.front().quantity == 1U);
    CHECK(player->statusEffects.Has(ToEffectId(23998U)));
    CHECK_FALSE(player->resourceMedicineInventoryUnknown);
    const auto statusId = maddening ? 223087U : 223192U;
    const auto row      = SelectedAttributeRow(*player->character, statusId);
    CHECK(row.duration == 60U);
    CHECK(row.magnitude == (maddening ? 100U : 80U));
    const auto* live = player->statusEffects.Get(ToEffectId(statusId - kCharacterStatusEffectIdBase));
    REQUIRE(live);
    const auto generation = live->instanceGeneration;
    const auto saved      = LoadCharacterCore(actor);
    REQUIRE(saved.Succeeded());
    CHECK(SameAttributeMedicineRow(SelectedAttributeRow(*saved.character, statusId), row));
    CHECK(AttributeAnimationCount(recovered.clientSends, actor) == 1U);
    fixture.runtime.TickMobMaintenance(2U);
    CHECK(AttributeAnimationCount(fixture.runtime.ProcessDrainPendingSends(fixture.seed.sessionId).clientSends, actor) == 0U);
    CHECK(AttributeAnimationCount(fixture.Use(), actor) == 0U);
    CHECK(mob.enmity.EnmityForEntity(actor) == 157.0);
    CHECK(newlyEngaged.enmity.EnmityForEntity(actor) == 40.0);
    CHECK(SameAttributeMedicineRow(SelectedAttributeRow(*player->character, statusId), row));
    live = player->statusEffects.Get(ToEffectId(statusId - kCharacterStatusEffectIdBase));
    REQUIRE(live);
    CHECK(live->instanceGeneration == generation);
    CHECK(fixture.QueryCount(kUpdateServerItemQuantitySql) == debits + 1U);
}

TEST_CASE("Enmity selected slot admits only exact saved row shapes", "[map][lua][medicine][enmity][inventory][database][attribute-medicine]")
{
    const bool maddening = GENERATE(true, false);
    const auto field     = GENERATE(0U, 1U, 2U, 3U, 4U, 5U);
    CAPTURE(maddening, field);
    AttributeFixture      fixture(maddening ? 3020305U : 3020405U);
    auto*                 player = fixture.Player();
    CharacterStatusEffect row{ maddening ? 223087U : 223192U, 60U, maddening ? 100U : 80U, 0U, 1U, 0U };
    switch (field)
    {
        case 1U:
            ++row.duration;
            break;
        case 2U:
            ++row.magnitude;
            break;
        case 3U:
            ++row.tick;
            break;
        case 4U:
            ++row.tier;
            break;
        case 5U:
            ++row.extra;
            break;
        default:
            break;
    }
    REQUIRE(fixture.dbInterface.db.Execute(std::string(kSavePlayerStatusEffectSql),
                                           { player->ActorId(), row.statusId, row.magnitude, row.duration, row.tick, row.tier, row.extra }));
    const auto debits = fixture.QueryCount(kUpdateServerItemQuantitySql);
    const auto sends  = fixture.Use();
    CHECK(AttributeAnimationCount(sends, player->ActorId()) == (field == 0U ? 1U : 0U));
    CHECK(player->character->itemPackages.front().items.front().quantity == (field == 0U ? 1U : 2U));
    CHECK(fixture.QueryCount(kUpdateServerItemQuantitySql) == debits + (field == 0U ? 1U : 0U));
    CHECK_FALSE(player->resourceMedicineInventoryUnknown);
    const auto saved = LoadCharacterCore(player->ActorId());
    REQUIRE(saved.Succeeded());
    CHECK(SameAttributeMedicineRow(SelectedAttributeRow(*saved.character, row.statusId), row));
}

TEST_CASE("Enmity statuses hold operation and expiry during medicine settlement", "[map][medicine][enmity][status][database][attribute-medicine]")
{
    const bool       maddening = GENERATE(true, false);
    const bool       unknown   = GENERATE(true, false);
    AttributeFixture fixture(maddening ? 3020305U : 3020405U);
    auto*            player = fixture.Player();
    static_cast<void>(fixture.Use());
    const auto  statusId = maddening ? 223087U : 223192U;
    const auto  effectId = ToEffectId(statusId - kCharacterStatusEffectIdBase);
    const auto* live     = player->statusEffects.Get(effectId);
    REQUIRE(live);
    const auto expiry                        = live->ExpiresAt();
    const auto generation                    = live->instanceGeneration;
    player->resourceMedicineSaving           = !unknown;
    player->resourceMedicineInventoryUnknown = unknown;
    CHECK_FALSE(fixture.runtime.RemoveActorStatusEffect(player->sessionId, player->ActorId(), statusId).Succeeded());
    CHECK_FALSE(fixture.runtime.RemoveActorStatusEffect(player->sessionId, player->ActorId(), ToRawEffectId(effectId)).Succeeded());
    REQUIRE(fixture.runtime.TickStatusEffectsAt(player->sessionId, expiry).Succeeded());
    live = player->statusEffects.Get(effectId);
    REQUIRE(live);
    CHECK(live->instanceGeneration == generation);
    CHECK(SelectedAttributeRow(*player->character, statusId).duration == 60U);
    player->resourceMedicineSaving           = false;
    player->resourceMedicineInventoryUnknown = false;
    REQUIRE(fixture.runtime.TickStatusEffectsAt(player->sessionId, expiry + 1U).Succeeded());
    CHECK_FALSE(player->statusEffects.Has(effectId));
    CHECK(std::none_of(player->character->statusEffects.begin(), player->character->statusEffects.end(), [&](const auto& row)
                       {
                           return row.statusId == statusId;
                       }));
}

TEST_CASE("Attribute ItemCommand freezes four sourced profiles and publishes once", "[map][lua][Attribute][medicine][inventory][status][database][attribute-medicine]")
{
    using namespace bahamut::map;
    const auto       index = GENERATE(0U, 1U, 2U, 3U);
    const auto       spec  = attributeCases[index];
    AttributeFixture fixture(spec.item);
    auto*            player   = fixture.Player();
    const auto       before   = player->character->parameters;
    const auto       expected = ExpectedAttributePair(spec, before);
    const auto       saves    = fixture.QueryCount(kSavePlayerStatusEffectSql);
    const auto       debits   = fixture.QueryCount(kUpdateServerItemQuantitySql);
    const auto       began    = AttributeTestNow();
    const auto       sends    = fixture.Use();
    const auto       ended    = AttributeTestNow();
    player                    = fixture.Player();
    REQUIRE(player->character->itemPackages.front().items.front().quantity == 1U);
    const auto row = SelectedAttributeRow(*player->character, spec.status);
    CHECK(row.magnitude == expected);
    CHECK(row.duration == spec.duration);
    CHECK(row.tick == 0U);
    CHECK(row.tier == 1U);
    CHECK(row.extra >= began + spec.duration * 1000ULL);
    CHECK(row.extra <= ended + spec.duration * 1000ULL);
    CHECK(fixture.QueryCount(kSavePlayerStatusEffectSql) == saves + 2U);
    CHECK(fixture.QueryCount(kUpdateServerItemQuantitySql) == debits + 1U);
    REQUIRE(player->statusEffects.Has(ToEffectId(23998U)));
    CHECK(AttributeAnimationCount(sends, player->ActorId()) == 1U);
    CheckHiddenAttributeSnapshot(sends, spec.status);
    const auto requested = static_cast<std::uint32_t>(expected);
    if (spec.status == 300014U)
    {
        CHECK(player->character->parameters.hpMax == before.hpMax + requested);
        CheckAttributeProperty(sends, player->ActorId(), "charaWork.parameterSave.hpMax[0]", before.hpMax + requested);
    }
    if (spec.status == 300007U)
    {
        CHECK(player->character->parameters.strength == before.strength + requested);
        CheckAttributeProperty(sends, player->ActorId(), "charaWork.battleTemp.generalParameter[3]", before.strength + requested);
    }
    if (spec.status == 300010U)
    {
        CHECK(player->character->parameters.intelligence == before.intelligence + requested);
        CheckAttributeProperty(sends, player->ActorId(), "charaWork.battleTemp.generalParameter[6]", before.intelligence + requested);
    }
    const auto secondary = static_cast<std::uint32_t>(expected >> 32U);
    if (spec.status == 300007U)
    {
        REQUIRE(secondary > 0U);
        CHECK(player->character->parameters.attack == before.attack + secondary);
    }
    if (spec.status == 300010U)
    {
        REQUIRE(secondary > 0U);
        CHECK(player->character->parameters.attackMagicPotencyBonus == before.attackMagicPotencyBonus + secondary);
    }
    if (spec.status == 300015U)
    {
        REQUIRE(requested > 0U);
        REQUIRE(secondary > 0U);
        CHECK(player->character->parameters.attack == before.attack + requested);
        CHECK(player->character->parameters.attackMagicPotencyBonus == before.attackMagicPotencyBonus + secondary);
    }
    const auto applied = player->character->parameters;
    const auto bonuses = player->character->attributeMedicineBonuses;
    fixture.runtime.TickMobs(1U);
    CHECK(AttributeAnimationCount(fixture.runtime.ProcessDrainPendingSends(fixture.seed.sessionId).clientSends, player->ActorId()) == 0U);
    CHECK(AttributeAnimationCount(fixture.Use(), player->ActorId()) == 0U);
    CHECK(player->character->itemPackages.front().items.front().quantity == 1U);
    CHECK(fixture.QueryCount(kUpdateServerItemQuantitySql) == debits + 1U);
    CHECK(player->character->attributeMedicineBonuses == bonuses);
    const auto saved = LoadCharacterCore(player->ActorId());
    REQUIRE(saved.Succeeded());
    const auto savedRow = SelectedAttributeRow(*saved.character, spec.status);
    CHECK(savedRow.magnitude == row.magnitude);
    CHECK(savedRow.extra == row.extra);
    CHECK(savedRow.duration == row.duration);
    CHECK(savedRow.tick == row.tick);
    CHECK(savedRow.tier == row.tier);
    REQUIRE(fixture.runtime.ProcessSessionEnd({ fixture.seed.sessionId }).Succeeded());
    REQUIRE(fixture.runtime.ProcessSessionBegin({ fixture.seed.sessionId, true }).Succeeded());
    player = fixture.Player();
    CHECK(player->character->parameters.hpMax == applied.hpMax);
    CHECK(player->character->parameters.strength == applied.strength);
    CHECK(player->character->parameters.intelligence == applied.intelligence);
    CHECK(player->character->parameters.attack == applied.attack);
    CHECK(player->character->parameters.attackMagicPotencyBonus == applied.attackMagicPotencyBonus);
    CHECK(player->character->attributeMedicineBonuses == bonuses);
    REQUIRE(fixture.runtime.ProcessSessionBegin({ fixture.seed.sessionId, true }).Succeeded());
    player = fixture.Player();
    CHECK(player->character->attributeMedicineBonuses == bonuses);
    CHECK(player->character->itemPackages.front().items.front().quantity == 1U);
    const auto expired = fixture.runtime.TickStatusEffectsAt(fixture.seed.sessionId, row.extra);
    CHECK(player->character->parameters.hpMax == before.hpMax);
    CHECK(player->character->parameters.strength == before.strength);
    CHECK(player->character->parameters.intelligence == before.intelligence);
    CHECK(player->character->parameters.attack == before.attack);
    CHECK(player->character->parameters.attackMagicPotencyBonus == before.attackMagicPotencyBonus);
    CHECK(player->character->attributeMedicineBonuses == decltype(player->character->attributeMedicineBonuses){});
    if (spec.status == 300014U)
    {
        CheckAttributeProperty(expired.clientSends, player->ActorId(), "charaWork.parameterSave.hpMax[0]", before.hpMax);
    }
    static_cast<void>(fixture.runtime.TickStatusEffectsAt(fixture.seed.sessionId, row.extra + 1U));
    CHECK(player->character->parameters.hpMax == before.hpMax);
    CHECK(player->character->parameters.attack == before.attack);
}

TEST_CASE("Attribute packed reload keeps its frozen quote and one debit", "[map][lua][Attribute][medicine][inventory][database][attribute-medicine]")
{
    using namespace bahamut::map;
    const std::string_view mode = GENERATE("known-failure", "lost-ACK", "lost-ACK-live-change");
    const auto             spec = attributeCases[1];
    AttributeFixture       fixture(spec.item);
    auto*                  player   = fixture.Player();
    const auto             base     = player->character->parameters;
    const auto             expected = ExpectedAttributePair(spec, base);
    const auto             debits   = fixture.QueryCount(kUpdateServerItemQuantitySql);
    const auto             saves    = fixture.QueryCount(kSavePlayerStatusEffectSql);
    if (mode == "known-failure")
    {
        fixture.dbInterface.db.onFailureOnce(std::string(kSavePlayerStatusEffectSql), 1U);
    }
    else
    {
        fixture.dbInterface.db.onNextCommit([&]
                                            {
                                                CHECK_FALSE(fixture.runtime.ProcessSessionBegin({ fixture.seed.sessionId, true }).Succeeded());
                                                CHECK_FALSE(fixture.runtime.ProcessSessionEnd({ fixture.seed.sessionId }).Succeeded());
                                                if (mode == "lost-ACK-live-change")
                                                {
                                                    player->SetHp(2U);
                                                    player->character->parameters.strength += 20U;
                                                    player->character->parameters.attack += 30U;
                                                }
                                            },
                                            true);
    }
    const auto sends = fixture.Use();
    CHECK(AttributeAnimationCount(sends, player->ActorId()) == 0U);
    CHECK(player->character->itemPackages.front().items.front().quantity == 2U);
    CHECK(player->character->attributeMedicineBonuses == decltype(player->character->attributeMedicineBonuses){});
    if (mode == "known-failure")
    {
        CHECK_FALSE(player->resourceMedicineInventoryUnknown);
        fixture.runtime.TickMobs(1U);
        CHECK(player->character->itemPackages.front().items.front().quantity == 2U);
        const auto loaded = LoadCharacterCore(player->ActorId());
        REQUIRE(loaded.Succeeded());
        CHECK(loaded.character->statusEffects.empty());
        return;
    }
    CHECK(player->resourceMedicineInventoryUnknown);
    CHECK(fixture.QueryCount(kUpdateServerItemQuantitySql) == debits + 1U);
    CHECK(fixture.QueryCount(kSavePlayerStatusEffectSql) == saves + 2U);
    fixture.runtime.TickMobs(1U);
    const auto recovered = fixture.runtime.ProcessDrainPendingSends(fixture.seed.sessionId);
    player               = fixture.Player();
    CHECK_FALSE(player->resourceMedicineInventoryUnknown);
    CHECK(player->character->itemPackages.front().items.front().quantity == 1U);
    CHECK(SelectedAttributeRow(*player->character, spec.status).magnitude == expected);
    CHECK(AttributeAnimationCount(recovered.clientSends, player->ActorId()) == 1U);
    CHECK(fixture.QueryCount(kUpdateServerItemQuantitySql) == debits + 1U);
    CHECK(fixture.QueryCount(kSavePlayerStatusEffectSql) == saves + 2U);
    CheckAttributeProperty(recovered.clientSends, player->ActorId(), "charaWork.battleTemp.generalParameter[3]", base.strength + static_cast<std::uint32_t>(expected));
    if (mode == "lost-ACK-live-change")
    {
        CHECK(player->character->parameters.hp == 2U);
    }
    fixture.runtime.TickMobs(2U);
    CHECK(AttributeAnimationCount(fixture.runtime.ProcessDrainPendingSends(fixture.seed.sessionId).clientSends, player->ActorId()) == 0U);
    CHECK(AttributeAnimationCount(fixture.Use(), player->ActorId()) == 0U);
    CHECK(fixture.QueryCount(kUpdateServerItemQuantitySql) == debits + 1U);
}

TEST_CASE("Sent zone End retries after real Attribute medicine settlement", "[map][Attribute][medicine][inventory][database][ipc][attribute-medicine]")
{
    using namespace bahamut::map;
    AttributeFixture        fixture(attributeCases[1].item);
    constexpr std::uint64_t worldGeneration = 77;
    REQUIRE(fixture.runtime.ProcessSessionBegin({ fixture.seed.sessionId, true, 0, worldGeneration }).Succeeded());
    auto*                                       player     = fixture.Player();
    const auto                                  generation = player->registrationGeneration;
    const auto                                  expected   = ExpectedAttributePair(attributeCases[1], player->character->parameters);
    const auto                                  debits     = fixture.QueryCount(kUpdateServerItemQuantitySql);
    const bahamut::ipc::ZoneTransferDestination destination{ 184, 1, 2.25F, 3.5F, 4.75F, 0.5F };
    const auto                                  request = fixture.runtime.Movement().CreateZoneChangeRequest(fixture.seed.sessionId, destination);
    REQUIRE(request.requestId.Valid());
    REQUIRE(fixture.runtime.Movement().PublishZoneChangeRequest(request));
    const bahamut::ipc::SessionEnd end{ request.sessionId, request.destination, worldGeneration, request.airshipTransfer, request.requestId };
    bool                           heldDuringCommit = false;
    fixture.dbInterface.db.onNextCommit([&]
                                        {
                                            REQUIRE(player->resourceMedicineSaving);
                                            const auto held = fixture.runtime.ProcessSessionEnd(end);
                                            CHECK(held.error == MapRuntimeError::CharacterSaveFailed);
                                            CHECK(held.backendSends.empty());
                                            CHECK(fixture.Player()->registrationGeneration == generation);
                                            heldDuringCommit = true;
                                        },
                                        true);
    const auto sends = fixture.Use();
    REQUIRE(heldDuringCommit);
    CHECK(AttributeAnimationCount(sends, player->ActorId()) == 0U);
    REQUIRE(player->resourceMedicineInventoryUnknown);
    CHECK(fixture.QueryCount(kUpdateServerItemQuantitySql) == debits + 1U);
    fixture.runtime.TickMobs(1U);
    const auto recovered = fixture.runtime.ProcessDrainPendingSends(fixture.seed.sessionId);
    player               = fixture.Player();
    REQUIRE_FALSE(player->resourceMedicineInventoryUnknown);
    REQUIRE_FALSE(player->resourceMedicineSaving);
    CHECK(player->character->itemPackages.front().items.front().quantity == 1U);
    CHECK(SelectedAttributeRow(*player->character, attributeCases[1].status).magnitude == expected);
    CHECK(AttributeAnimationCount(recovered.clientSends, player->ActorId()) == 1U);
    CHECK(fixture.QueryCount(kUpdateServerItemQuantitySql) == debits + 1U);
    REQUIRE(fixture.runtime.Movement().HasQueuedZoneRequest(fixture.seed.sessionId, generation));

    SECTION("exact current Sent owner retries without accepting changed payloads")
    {
        for (unsigned field = 0; field < 8; ++field)
        {
            auto wrong = end;
            switch (field)
            {
                case 0:
                    ++wrong.destination.destinationZoneId;
                    break;
                case 1:
                    ++wrong.destination.destinationSpawnType;
                    break;
                case 2:
                    wrong.destination.destinationX += 1.0F;
                    break;
                case 3:
                    wrong.destination.destinationY += 1.0F;
                    break;
                case 4:
                    wrong.destination.destinationZ += 1.0F;
                    break;
                case 5:
                    wrong.destination.destinationRot += 1.0F;
                    break;
                case 6:
                    wrong.airshipTransfer = { request.sessionId, 1, 2, 3, 4, 5 };
                    break;
                case 7:
                    ++wrong.worldRegistrationGeneration;
                    break;
            }
            const auto calls    = fixture.dbInterface.db.calls().size();
            const auto rejected = fixture.runtime.ProcessSessionEnd(wrong);
            CHECK(rejected.error == MapRuntimeError::PacketProcessorFailed);
            CHECK(rejected.backendSends.empty());
            CHECK(fixture.Player()->registrationGeneration == generation);
            CHECK(fixture.dbInterface.db.calls().size() == calls);
        }
        const auto endResult = fixture.runtime.ProcessSessionEnd(end);
        REQUIRE(endResult.error == MapRuntimeError::None);
        REQUIRE_FALSE(fixture.runtime.Sessions().Contains(fixture.seed.sessionId));
        REQUIRE(endResult.backendSends.size() == 1);
        const auto* confirm = std::get_if<bahamut::ipc::SessionEndConfirm>(&endResult.backendSends.front());
        REQUIRE(confirm);
        CHECK(confirm->errorCode == 0);
        CHECK(confirm->requestId == request.requestId);
        CHECK(confirm->worldRegistrationGeneration == worldGeneration);
        CHECK(confirm->destinationZone == destination.destinationZoneId);
        CHECK(fixture.runtime.Movement().HasQueuedZoneRequest(fixture.seed.sessionId, generation));
    }
    SECTION("old Sent owner cannot end a replacement in the same World registration")
    {
        REQUIRE(fixture.runtime.ProcessSessionBegin({ fixture.seed.sessionId, true, 0, worldGeneration }).Succeeded());
        const auto replacement = fixture.Player()->registrationGeneration;
        REQUIRE(replacement != generation);
        const auto calls = fixture.dbInterface.db.calls().size();
        const auto stale = fixture.runtime.ProcessSessionEnd(end);
        CHECK(stale.error == MapRuntimeError::PacketProcessorFailed);
        CHECK(stale.backendSends.empty());
        CHECK(fixture.Player()->registrationGeneration == replacement);
        CHECK(fixture.Player()->worldRegistrationGeneration == worldGeneration);
        CHECK(fixture.dbInterface.db.calls().size() == calls);
        CHECK(fixture.runtime.Movement().HasQueuedZoneRequest(fixture.seed.sessionId, generation));
    }
}

TEST_CASE("Attribute preflight refusal cannot leave a delayed debit", "[map][lua][Attribute][medicine][inventory][database][attribute-medicine]")
{
    using namespace bahamut::map;
    AttributeFixture fixture(attributeCases[1].item);
    auto*            player = fixture.Player();
    for (std::size_t index = 0U; index < 41U; ++index)
    {
        player->character->statusEffects.push_back({ 223005U, 10U, 0U, 0U, 1U, 0U });
    }
    const auto debits  = fixture.QueryCount(kUpdateServerItemQuantitySql);
    const auto saves   = fixture.QueryCount(kSavePlayerStatusEffectSql);
    const auto refused = fixture.Use();
    CHECK(AttributeAnimationCount(refused, player->ActorId()) == 0U);
    CHECK_FALSE(player->resourceMedicineInventoryUnknown);
    CHECK(player->character->itemPackages.front().items.front().quantity == 2U);
    std::erase_if(player->character->statusEffects, [](const auto& row)
                  {
                      return row.statusId == 223005U;
                  });
    fixture.runtime.TickMobs(1U);
    fixture.runtime.TickMobs(2U);
    CHECK(AttributeAnimationCount(fixture.runtime.ProcessDrainPendingSends(fixture.seed.sessionId).clientSends, player->ActorId()) == 0U);
    CHECK(player->character->itemPackages.front().items.front().quantity == 2U);
    CHECK(player->character->attributeMedicineBonuses == decltype(player->character->attributeMedicineBonuses){});
    CHECK(fixture.QueryCount(kUpdateServerItemQuantitySql) == debits);
    CHECK(fixture.QueryCount(kSavePlayerStatusEffectSql) == saves);
}

TEST_CASE("Attribute HP expiry publishes clipped values before selected cleanup", "[map][Attribute][medicine][status][database][attribute-medicine]")
{
    const std::string_view mode = GENERATE("known-failure", "lost-ACK", "lost-ACK-read-failure");
    AttributeFixture       fixture(3020511U);
    auto*                  player = fixture.Player();
    const auto             base   = player->character->parameters;
    static_cast<void>(fixture.Use());
    const auto old = SelectedAttributeRow(*player->character, 300014U);
    REQUIRE(player->character->parameters.hpMax > base.hpMax);
    player->SetHp(player->character->parameters.hpMax);
    constexpr std::string_view selectedDelete =
        "DELETE FROM chara_status_effects WHERE character_id=? AND status_id=? AND duration=? AND magnitude=? AND tick=? AND tier=? AND extra=?";
    constexpr std::string_view selectedRead =
        "SELECT status_id,duration,magnitude,tick,tier,extra FROM chara_status_effects WHERE character_id=? AND status_id IN (?,?,?) ORDER BY status_id FOR UPDATE";
    const auto deletes = fixture.QueryCount(selectedDelete);
    const auto debits  = fixture.QueryCount(kUpdateServerItemQuantitySql);
    const auto saves   = fixture.QueryCount(kSavePlayerStatusEffectSql);
    if (mode == "known-failure")
    {
        fixture.dbInterface.db.onFailureOnce(std::string(selectedDelete), 1U);
    }
    else
    {
        fixture.dbInterface.db.onNextCommit([]
                                            {
                                            },
                                            true);
    }
    const auto expired = fixture.runtime.TickStatusEffectsAt(fixture.seed.sessionId, old.extra);
    CHECK(player->character->parameters.hpMax == base.hpMax);
    CHECK(player->character->parameters.hp == base.hpMax);
    CHECK(player->character->attributeMedicineBonuses == decltype(player->character->attributeMedicineBonuses){});
    CheckAttributeProperty(expired.clientSends, player->ActorId(), "charaWork.parameterSave.hp[0]", base.hpMax);
    CheckAttributeProperty(expired.clientSends, player->ActorId(), "charaWork.parameterSave.hpMax[0]", base.hpMax);
    CHECK(fixture.QueryCount(selectedDelete) == deletes + 1U);
    if (mode == "lost-ACK-read-failure")
    {
        fixture.dbInterface.db.onFailureOnce(std::string(selectedRead), 1U);
        static_cast<void>(fixture.runtime.TickStatusEffectsAt(fixture.seed.sessionId, old.extra + 1U));
        CHECK(fixture.QueryCount(selectedDelete) == deletes + 1U);
        CHECK(player->character->parameters.hpMax == base.hpMax);
    }
    static_cast<void>(fixture.runtime.TickStatusEffectsAt(fixture.seed.sessionId, old.extra + 2U));
    CHECK(fixture.QueryCount(selectedDelete) == deletes + (mode == "known-failure" ? 2U : 1U));
    const auto saved = LoadCharacterCore(player->ActorId());
    REQUIRE(saved.Succeeded());
    CHECK(std::none_of(saved.character->statusEffects.begin(), saved.character->statusEffects.end(), [](const auto& row)
                       {
                           return row.statusId == 300014U;
                       }));
    CHECK(std::none_of(player->character->statusEffects.begin(), player->character->statusEffects.end(), [](const auto& row)
                       {
                           return row.statusId == 300014U;
                       }));
    static_cast<void>(fixture.runtime.TickStatusEffectsAt(fixture.seed.sessionId, old.extra + 3U));
    CHECK(player->character->parameters.hp == base.hpMax);
    CHECK(player->character->parameters.hpMax == base.hpMax);
    CHECK(fixture.QueryCount(kUpdateServerItemQuantitySql) == debits);
    CHECK(fixture.QueryCount(kSavePlayerStatusEffectSql) == saves);
    CHECK(AttributeAnimationCount(expired.clientSends, player->ActorId()) == 0U);
}

TEST_CASE("Attribute stale cleanup preserves a newer full owned row", "[map][Attribute][medicine][status][database][attribute-medicine]")
{
    AttributeFixture fixture(3020511U);
    auto*            player = fixture.Player();
    static_cast<void>(fixture.Use());
    const auto old   = SelectedAttributeRow(*player->character, 300014U);
    auto       newer = old;
    newer.extra += static_cast<std::uint64_t>(newer.duration) * 1000U;
    const auto                 effectId = ToEffectId(newer.statusId - kCharacterStatusEffectIdBase);
    constexpr std::string_view selectedDelete =
        "DELETE FROM chara_status_effects WHERE character_id=? AND status_id=? AND duration=? AND magnitude=? AND tick=? AND tier=? AND extra=?";
    const auto    deletes       = fixture.QueryCount(selectedDelete);
    const auto    debits        = fixture.QueryCount(kUpdateServerItemQuantitySql);
    std::uint64_t newGeneration = 0U;
    fixture.dbInterface.db.onNextCommit([&]
                                        {
                                            const auto written = fixture.dbInterface.db.Execute(std::string(kSavePlayerStatusEffectSql),
                                                                                                { player->ActorId(), newer.statusId, newer.magnitude, newer.duration, newer.tick, newer.tier, newer.extra });
                                            REQUIRE(written);
                                            const auto selected = std::find_if(player->character->statusEffects.begin(), player->character->statusEffects.end(), [&](const auto& row)
                                                                               {
                                                                                   return row.statusId == newer.statusId;
                                                                               });
                                            REQUIRE(selected != player->character->statusEffects.end());
                                            *selected = newer;
                                            REQUIRE(player->statusEffects.Add(StatusEffect::FromCharacterRow(newer, old.extra)) == AddResult::Applied);
                                            const auto* installed = player->statusEffects.Get(effectId);
                                            REQUIRE(installed);
                                            newGeneration = installed->instanceGeneration;
                                        },
                                        true);
    static_cast<void>(fixture.runtime.TickStatusEffectsAt(fixture.seed.sessionId, old.extra));
    REQUIRE(newGeneration != 0U);
    static_cast<void>(fixture.runtime.TickStatusEffectsAt(fixture.seed.sessionId, old.extra + 1U));
    const auto saved = LoadCharacterCore(player->ActorId());
    REQUIRE(saved.Succeeded());
    CHECK(SameAttributeMedicineRow(SelectedAttributeRow(*saved.character, newer.statusId), newer));
    CHECK(SameAttributeMedicineRow(SelectedAttributeRow(*player->character, newer.statusId), newer));
    REQUIRE(player->statusEffects.Get(effectId));
    CHECK(player->statusEffects.Get(effectId)->instanceGeneration == newGeneration);
    static_cast<void>(fixture.runtime.TickStatusEffectsAt(fixture.seed.sessionId, old.extra + 2U));
    CHECK(fixture.QueryCount(selectedDelete) == deletes + 1U);
    CHECK(fixture.QueryCount(kUpdateServerItemQuantitySql) == debits);
    CHECK(SameAttributeMedicineRow(SelectedAttributeRow(*player->character, newer.statusId), newer));
}

TEST_CASE("Consumables refresh full magic potency while retaining combat bonuses", "[map][Attribute][medicine][stats][attribute-medicine]")
{
    for (const bool brink : { false, true })
    {
        INFO("Level 50 Conjurer with INT 205, gear potency 102, Brink " << brink);
        auto character                 = *itemTest::MakeSession().character;
        character.tribe                = 1U;
        character.parameters.mainSkill = bahamut::ClassId::Cnj;
        character.classLevels.cnj      = 50U;
        character.currentJob           = bahamut::kNoClassId;
        character.attributeAllocation  = {};
        character.statusEffects.clear();
        if (brink)
        {
            character.statusEffects.push_back({ 223197U, 180U, 100U, 0U, 0U, 0U });
        }
        PlayerEquipmentBonuses equipment;
        equipment.attackMagicPotency = 102;
        REQUIRE(RecalculatePlayerParameters(character, equipment));
        const auto base = character.parameters;
        REQUIRE(base.intelligence == 205U);
        REQUIRE(base.attackMagicPotency == (brink ? 197U : 393U));
        REQUIRE(PlayerFoodParameter(base, 23U) == (brink ? 51U : 102U));
        const std::array<CharacterFoodBonus, 2> food{ { { 6U, 4 }, { 23U, 5 } } };
        REQUIRE(ApplyPlayerFoodBonuses(character, food, base));
        REQUIRE(character.parameters.attackMagicPotency == (brink ? 203U : 399U));
        REQUIRE(character.battleTemp.generalParameters[23] == character.parameters.attackMagicPotency);
        REQUIRE(PlayerFoodParameter(character.parameters, 23U) == (brink ? 56U : 107U));
        const auto fed      = character.parameters;
        const auto medicine = MakeAttributeMedicineRow(300010U, { 20U, 7U }, 1000U);
        REQUIRE(medicine);
        character.statusEffects.push_back(*medicine);
        REQUIRE(ApplyPlayerAttributeMedicineBonuses(character, fed, 1000U));
        REQUIRE(character.parameters.intelligence == 229U);
        REQUIRE(character.parameters.attackMagicPotency == (brink ? 215U : 411U));
        REQUIRE(character.battleTemp.generalParameters[23] == character.parameters.attackMagicPotency);
        REQUIRE(PlayerFoodParameter(character.parameters, 23U) == (brink ? 63U : 114U));
        ClearPlayerAttributeMedicineBonuses(character);
        REQUIRE(character.parameters == fed);
        ClearPlayerFoodBonuses(character);
        REQUIRE(character.parameters == base);
    }
}

TEST_CASE("Attribute clipping reverses installed increments with overlapping Food", "[map][Attribute][medicine][status][attribute-medicine]")
{
    auto character = *itemTest::MakeSession().character;
    character.statusEffects.clear();
    character.parameters.mainSkillLevel = character.classLevels.gla = 10U;
    REQUIRE(RecalculatePlayerParameters(character));
    const auto             normal = character.parameters;
    PlayerEquipmentBonuses equipment;
    equipment.strength           = 65530 - static_cast<std::int32_t>(normal.strength);
    equipment.attack             = 65530 - static_cast<std::int32_t>(normal.attack);
    equipment.attackMagicPotency = 65530;
    REQUIRE(RecalculatePlayerParameters(character, equipment));
    REQUIRE(character.parameters.strength == 65530U);
    REQUIRE(character.parameters.attack == 65530U);
    REQUIRE(character.parameters.attackMagicPotencyBonus == 65530U);
    REQUIRE(character.parameters.attackMagicPotency == 65535U);
    const auto                              base = character.parameters;
    const std::array<CharacterFoodBonus, 3> food = { { { 3U, 2 }, { 17U, 2 }, { 23U, 2 } } };
    REQUIRE(ApplyPlayerFoodBonuses(character, food, base));
    REQUIRE(character.parameters.strength == 65532U);
    REQUIRE(character.parameters.attack == 65532U);
    REQUIRE(character.parameters.attackMagicPotencyBonus == 65532U);
    REQUIRE(character.parameters.attackMagicPotency == 65535U);
    const auto fed      = character.parameters;
    const auto now      = AttributeTestNow();
    const auto strength = MakeAttributeMedicineRow(300007U, { 20U, 45U }, now);
    const auto bravery  = MakeAttributeMedicineRow(300015U, { 90U, 60U }, now);
    REQUIRE(strength);
    REQUIRE(bravery);
    character.statusEffects = { *strength, *bravery };
    REQUIRE(ApplyPlayerAttributeMedicineBonuses(character, fed, now));
    CHECK(character.parameters.strength == 65535U);
    CHECK(character.parameters.attack == 65535U);
    CHECK(character.parameters.attackMagicPotencyBonus == 65535U);
    const auto strBonus   = character.attributeMedicineBonuses[1];
    const auto braveBonus = character.attributeMedicineBonuses[7];
    CHECK(strBonus.primaryRequested == 20U);
    CHECK(strBonus.secondaryRequested == 45U);
    CHECK(strBonus.primaryApplied == 3U);
    CHECK(strBonus.secondaryApplied == 3U);
    CHECK(braveBonus.primaryRequested == 90U);
    CHECK(braveBonus.secondaryRequested == 60U);
    CHECK(braveBonus.primaryApplied == 0U);
    CHECK(braveBonus.secondaryApplied == 3U);
    ClearPlayerAttributeMedicineBonuses(character);
    CHECK(character.parameters.strength == 65532U);
    CHECK(character.parameters.attack == 65532U);
    CHECK(character.parameters.attackMagicPotencyBonus == 65532U);
    REQUIRE(character.parameters.attackMagicPotency == 65535U);
    std::erase_if(character.statusEffects, [](const auto& row)
                  {
                      return row.statusId == 300007U;
                  });
    REQUIRE(ApplyPlayerAttributeMedicineBonuses(character, fed, now));
    CHECK(character.attributeMedicineBonuses[7].primaryRequested == 90U);
    CHECK(character.attributeMedicineBonuses[7].primaryApplied == 3U);
    CHECK(character.attributeMedicineBonuses[7].secondaryApplied == 3U);
    CHECK(character.parameters.strength == 65532U);
    CHECK(character.parameters.attack == 65535U);
    ClearPlayerAttributeMedicineBonuses(character);
    ClearPlayerFoodBonuses(character);
    CHECK(character.parameters.strength == 65530U);
    CHECK(character.parameters.attack == 65530U);
    CHECK(character.parameters.attackMagicPotencyBonus == 65530U);
    REQUIRE(character.parameters.attackMagicPotency == 65535U);
    CHECK(character.parameters.hp == base.hp);
    CHECK(character.parameters.mp == base.mp);
}

TEST_CASE("Attribute ItemCommand accepts every supported profile", "[map][lua][Attribute][medicine][inventory][database][attribute-medicine]")
{
    constexpr std::array<AttributeCase, 21> profiles = { {
        { 3020511U, 300014U, 5U, 250U, 0U, 0U, 600U, 900U },
        { 3020512U, 300007U, 22U, 20U, 26U, 45U, 30U, 220U },
        { 3020513U, 300007U, 18U, 30U, 22U, 90U, 30U, 230U },
        { 3020514U, 300007U, 14U, 40U, 18U, 125U, 30U, 240U },
        { 3020515U, 300008U, 22U, 20U, 26U, 45U, 60U, 220U },
        { 3020516U, 300008U, 18U, 30U, 22U, 90U, 60U, 230U },
        { 3020517U, 300008U, 14U, 40U, 18U, 125U, 60U, 240U },
        { 3020518U, 300009U, 22U, 20U, 24U, 40U, 40U, 220U },
        { 3020519U, 300009U, 18U, 30U, 20U, 60U, 40U, 230U },
        { 3020520U, 300009U, 14U, 40U, 16U, 80U, 40U, 240U },
        { 3020521U, 300010U, 22U, 20U, 24U, 40U, 30U, 220U },
        { 3020522U, 300010U, 18U, 30U, 20U, 60U, 30U, 230U },
        { 3020523U, 300010U, 14U, 40U, 16U, 80U, 30U, 240U },
        { 3020524U, 300005U, 22U, 20U, 24U, 40U, 60U, 220U },
        { 3020525U, 300005U, 18U, 30U, 20U, 60U, 60U, 230U },
        { 3020526U, 300005U, 14U, 40U, 16U, 80U, 60U, 240U },
        { 3020527U, 300011U, 22U, 20U, 24U, 40U, 60U, 220U },
        { 3020528U, 300011U, 18U, 30U, 20U, 60U, 60U, 230U },
        { 3020529U, 300011U, 14U, 40U, 16U, 80U, 60U, 240U },
        { 3020536U, 300014U, 6U, 300U, 0U, 0U, 600U, 600U },
        { 3020537U, 300015U, 22U, 90U, 20U, 60U, 40U, 230U },
    } };
    for (const auto& spec : profiles)
    {
        CAPTURE(spec.item, spec.status);
        AttributeFixture fixture(spec.item);
        auto*            player    = fixture.Player();
        const auto       base      = player->character->parameters;
        auto             expected  = base;
        std::uint16_t*   primary   = nullptr;
        std::uint16_t*   secondary = nullptr;
        std::string_view property;
        switch (spec.status)
        {
            case 300014U:
                primary  = &expected.hpMax;
                property = "charaWork.parameterSave.hpMax[0]";
                break;
            case 300007U:
                primary   = &expected.strength;
                secondary = &expected.attack;
                property  = "charaWork.battleTemp.generalParameter[3]";
                break;
            case 300008U:
                primary   = &expected.vitality;
                secondary = &expected.defense;
                property  = "charaWork.battleTemp.generalParameter[4]";
                break;
            case 300009U:
                primary   = &expected.dexterity;
                secondary = &expected.accuracy;
                property  = "charaWork.battleTemp.generalParameter[5]";
                break;
            case 300010U:
                primary   = &expected.intelligence;
                secondary = &expected.attackMagicPotencyBonus;
                property  = "charaWork.battleTemp.generalParameter[6]";
                break;
            case 300005U:
                primary   = &expected.mind;
                secondary = &expected.healingMagicPotency;
                property  = "charaWork.battleTemp.generalParameter[7]";
                break;
            case 300011U:
                primary   = &expected.piety;
                secondary = &expected.magicEvasion;
                property  = "charaWork.battleTemp.generalParameter[8]";
                break;
            case 300015U:
                primary   = &expected.attack;
                secondary = &expected.attackMagicPotencyBonus;
                break;
            default:
                FAIL("unsupported test profile status");
        }
        REQUIRE(primary);
        const auto first  = ExpectedAttributeAmount(*primary, spec.percent, spec.cap);
        const auto second = secondary ? ExpectedAttributeAmount(*secondary, spec.secondaryPercent, spec.secondaryCap) : 0U;
        REQUIRE(first > 0U);
        REQUIRE(static_cast<std::uint32_t>(*primary) + first <= 65535U);
        *primary = static_cast<std::uint16_t>(*primary + first);
        if (spec.status == 300014U)
        {
            REQUIRE(expected.hpMax <= 32767U);
            if (base.hpMax == 0U || base.hp == 0U)
            {
                expected.hp = std::min(base.hp, expected.hpMax);
            }
            else
            {
                expected.hp = static_cast<std::uint16_t>(std::clamp<std::uint64_t>(
                    (static_cast<std::uint64_t>(base.hp) * expected.hpMax + base.hpMax / 2U) / base.hpMax,
                    1U,
                    expected.hpMax));
            }
        }
        if (secondary)
        {
            REQUIRE(static_cast<std::uint32_t>(*secondary) + second <= 65535U);
            *secondary = static_cast<std::uint16_t>(*secondary + second);
        }
        expected.attackMagicPotency = static_cast<std::uint16_t>(
            base.attackMagicPotency + expected.attackMagicPotencyBonus - base.attackMagicPotencyBonus +
            std::floor(4.8 * base.mainSkillLevel + expected.intelligence / 4.0 + 0.5) -
            std::floor(4.8 * base.mainSkillLevel + base.intelligence / 4.0 + 0.5));
        const auto debits = fixture.QueryCount(kUpdateServerItemQuantitySql);
        const auto saves  = fixture.QueryCount(kSavePlayerStatusEffectSql);
        const auto began  = AttributeTestNow();
        const auto sends  = fixture.Use();
        const auto ended  = AttributeTestNow();
        player            = fixture.Player();
        const auto row    = SelectedAttributeRow(*player->character, spec.status);
        CHECK(row.magnitude == (first | (static_cast<std::uint64_t>(second) << 32U)));
        CHECK(row.duration == spec.duration);
        CHECK(row.tick == 0U);
        CHECK(row.tier == 1U);
        CHECK(row.extra >= began + spec.duration * 1000ULL);
        CHECK(row.extra <= ended + spec.duration * 1000ULL);
        CHECK(player->resourceMedicineRecastUntil >= began + spec.recast * 1000ULL);
        CHECK(player->resourceMedicineRecastUntil <= ended + spec.recast * 1000ULL);
        CHECK(player->character->parameters == expected);
        CHECK(player->dexterity == expected.dexterity);
        CHECK(player->accuracy == expected.accuracy);
        CHECK(player->attack == expected.attack);
        CHECK(player->defense == expected.defense);
        CHECK(player->attackMagicPotencyBonus == expected.attackMagicPotencyBonus);
        REQUIRE(player->attackMagicPotency == expected.attackMagicPotency);
        CHECK(player->healingMagicPotency == expected.healingMagicPotency);
        CHECK(player->magicEvasion == expected.magicEvasion);
        CHECK(player->character->itemPackages.front().items.front().quantity == 1U);
        CHECK(fixture.QueryCount(kUpdateServerItemQuantitySql) == debits + 1U);
        CHECK(fixture.QueryCount(kSavePlayerStatusEffectSql) == saves + 2U);
        CHECK(player->character->statusEffects.size() == 2U);
        CHECK(player->statusEffects.Has(ToEffectId(23998U)));
        CHECK(AttributeAnimationCount(sends, player->ActorId()) == 1U);
        CheckHiddenAttributeSnapshot(sends, spec.status);
        if (!property.empty())
        {
            CheckAttributeProperty(sends, player->ActorId(), property, *primary);
        }
        if (spec.status == 300008U)
        {
            CheckAttributeProperty(sends, player->ActorId(), "charaWork.battleTemp.generalParameter[18]", expected.defense);
        }
        if (spec.status == 300009U)
        {
            CheckAttributeProperty(sends, player->ActorId(), "charaWork.battleTemp.generalParameter[15]", expected.accuracy);
        }
        const auto saved = LoadCharacterCore(player->ActorId());
        REQUIRE(saved.Succeeded());
        CHECK(SameAttributeMedicineRow(SelectedAttributeRow(*saved.character, spec.status), row));
    }
}

TEST_CASE("HQ attribute medicine raises its percent, cap and duration", "[map][lua][Attribute][medicine][inventory][database][attribute-medicine]")
{
    // HQ percent and cap round up from the NQ profile; the duration is 110 percent.
    constexpr std::array<AttributeCase, 3> profiles = { {
        { 3020512U, 300007U, 25U, 22U, 29U, 50U, 33U, 220U },
        { 3020514U, 300007U, 16U, 44U, 20U, 138U, 33U, 240U },
        { 3020537U, 300015U, 22U, 90U, 20U, 60U, 44U, 230U }, // no HQ effect step
    } };
    const auto                             spec     = profiles[GENERATE(0U, 1U, 2U)];
    CAPTURE(spec.item);
    AttributeFixture fixture(spec.item, false, 2U);
    auto*            player        = fixture.Player();
    const auto       base          = player->character->parameters;
    const auto       primaryBase   = spec.status == 300007U ? base.strength : base.attack;
    const auto       secondaryBase = spec.status == 300007U ? base.attack : base.attackMagicPotencyBonus;
    const auto       first         = ExpectedAttributeAmount(primaryBase, spec.percent, spec.cap);
    const auto       second        = ExpectedAttributeAmount(secondaryBase, spec.secondaryPercent, spec.secondaryCap);
    const auto       began         = AttributeTestNow();
    static_cast<void>(fixture.Use());
    player = fixture.Player();
    REQUIRE(player->character->itemPackages.front().items.front().quantity == 1U);
    const auto row = SelectedAttributeRow(*player->character, spec.status);
    CHECK(row.magnitude == (first | (static_cast<std::uint64_t>(second) << 32U)));
    CHECK(row.duration == spec.duration);
    CHECK(row.extra >= began + spec.duration * 1000ULL);
    const auto applied = player->character->parameters;
    REQUIRE(fixture.runtime.ProcessSessionEnd({ fixture.seed.sessionId }).Succeeded());
    REQUIRE(fixture.runtime.ProcessSessionBegin({ fixture.seed.sessionId, true }).Succeeded());
    player = fixture.Player();
    CHECK(player->character->parameters.strength == applied.strength);
    CHECK(player->character->parameters.attack == applied.attack);
    CHECK(player->character->parameters.attackMagicPotencyBonus == applied.attackMagicPotencyBonus);
    static_cast<void>(fixture.runtime.TickStatusEffectsAt(fixture.seed.sessionId, row.extra));
    CHECK(player->character->parameters.attack == base.attack);
    CHECK(player->character->parameters.strength == base.strength);
}

TEST_CASE("HQ consumable rounding and HQ-only attribute caps", "[map][Attribute][food][medicine][attribute-medicine]")
{
    CHECK(HqConsumableAmount(5U, 110U) == 6U);
    CHECK(HqConsumableAmount(40U, 110U) == 44U);
    CHECK(HqConsumableAmount(40U, 100U) == 40U);
    CHECK(HqConsumableAmount(0U, 150U) == 0U);
    CHECK(HqConsumableDuration(1800U) == 1980U);
    CHECK(HqConsumableEffectPercent(3010003U) == 110U);
    CHECK(HqConsumableEffectPercent(3010419U) == 100U);
    CHECK(HqConsumableEffectPercent(3020537U) == 100U);
    CHECK_FALSE(IsHighQualityConsumable(1U));
    CHECK(IsHighQualityConsumable(2U));
    const auto highQuality = MakeAttributeMedicineRow(300007U, { 44U, 138U }, 1000U, true);
    REQUIRE(highQuality);
    CHECK(highQuality->duration == 33U);
    CHECK_FALSE(MakeAttributeMedicineRow(300007U, { 41U, 125U }, 1000U));
    CHECK_FALSE(MakeAttributeMedicineRow(300007U, { 45U, 138U }, 1000U, true));
}

TEST_CASE("DEX medicine keeps both stats across relog until it expires", "[map][lua][Attribute][medicine][inventory][database][attribute-medicine]")
{
    const auto       item = GENERATE(3020518U, 3020519U, 3020520U);
    AttributeFixture fixture(item);
    auto*            player = fixture.Player();
    const auto       base   = player->character->parameters;
    static_cast<void>(fixture.Use());
    player = fixture.Player();
    REQUIRE(player->character->itemPackages.front().items.front().quantity == 1U);
    const auto row     = SelectedAttributeRow(*player->character, 300009U);
    const auto applied = player->character->parameters;
    CHECK(row.duration == 40U);
    REQUIRE(applied.dexterity > base.dexterity);
    REQUIRE(applied.accuracy > base.accuracy);
    REQUIRE(fixture.runtime.ProcessSessionEnd({ fixture.seed.sessionId }).Succeeded());
    REQUIRE(fixture.runtime.ProcessSessionBegin({ fixture.seed.sessionId, true }).Succeeded());
    player = fixture.Player();
    CHECK(player->character->parameters.dexterity == applied.dexterity);
    CHECK(player->character->parameters.accuracy == applied.accuracy);
    static_cast<void>(fixture.runtime.TickStatusEffectsAt(fixture.seed.sessionId, row.extra));
    CHECK(player->character->parameters.dexterity == base.dexterity);
    CHECK(player->character->parameters.accuracy == base.accuracy);
    CHECK(MakeAttributeMedicineRow(300009U, { 40U, 80U }, 1000U));
    CHECK_FALSE(MakeAttributeMedicineRow(300009U, { 41U, 80U }, 1000U));
    CHECK_FALSE(MakeAttributeMedicineRow(300009U, { 40U, 81U }, 1000U));
}

TEST_CASE("Real Food and HP medicine keep independent reload and expiry owners", "[map][lua][Attribute][food][medicine][inventory][status][database][attribute-medicine]")
{
    AttributeFixture fixture(3020511U, true);
    auto*            player     = fixture.Player();
    const auto       base       = player->character->parameters;
    const auto       foodAmount = ExpectedAttributeAmount(base.hpMax, 15U, 30U);
    const auto       foodSends  = fixture.Use(2U);
    REQUIRE(player->character->parameters.hpMax == base.hpMax + foodAmount);
    REQUIRE(player->character->foodBonuses.size() == 1U);
    CHECK(player->character->foodBonuses.front().modifierId == 0U);
    CHECK(player->character->foodBonuses.front().amount == static_cast<std::int32_t>(foodAmount));
    CHECK(player->character->itemPackages.front().items[2].quantity == 1U);
    CHECK(AttributeAnimationCount(foodSends, player->ActorId(), 0x05FA3065U) == 1U);
    const auto food = SelectedAttributeRow(*player->character, 223999U);
    CHECK(food.duration == 1800U);
    CHECK(food.magnitude == 3U);
    CHECK(food.tick == 0U);
    CHECK(food.tier == 1U);
    CHECK(food.extra == 3010003U);
    const auto requested = ExpectedAttributeAmount(player->character->parameters.hpMax, 5U, 250U);
    REQUIRE(base.hpMax + foodAmount + requested <= 32767U);
    const auto began         = AttributeTestNow();
    const auto medicineSends = fixture.Use();
    const auto ended         = AttributeTestNow();
    const auto row           = SelectedAttributeRow(*player->character, 300014U);
    CHECK(row.magnitude == requested);
    CHECK(row.duration == 600U);
    CHECK(row.tick == 0U);
    CHECK(row.tier == 1U);
    CHECK(row.extra >= began + 600000U);
    CHECK(row.extra <= ended + 600000U);
    CHECK(player->character->parameters.hpMax == base.hpMax + foodAmount + requested);
    CHECK(player->character->itemPackages.front().items.front().quantity == 1U);
    CHECK(AttributeAnimationCount(medicineSends, player->ActorId()) == 1U);
    CheckHiddenAttributeSnapshot(medicineSends, 300014U);
    const auto bonuses = player->character->attributeMedicineBonuses;
    const auto saved   = LoadCharacterCore(player->ActorId());
    REQUIRE(saved.Succeeded());
    CHECK(SameAttributeMedicineRow(SelectedAttributeRow(*saved.character, 300014U), row));
    CHECK(SameAttributeMedicineRow(SelectedAttributeRow(*saved.character, 223999U), food));
    REQUIRE(fixture.runtime.ProcessSessionEnd({ fixture.seed.sessionId }).Succeeded());
    REQUIRE(fixture.runtime.ProcessSessionBegin({ fixture.seed.sessionId, true }).Succeeded());
    player = fixture.Player();
    CHECK(SameAttributeMedicineRow(SelectedAttributeRow(*player->character, 300014U), row));
    CHECK(player->character->parameters.hpMax == base.hpMax + foodAmount + requested);
    CHECK(player->character->attributeMedicineBonuses == bonuses);
    REQUIRE(player->character->foodBonuses.size() == 1U);
    CHECK(player->character->foodBonuses.front().amount == static_cast<std::int32_t>(foodAmount));
    CHECK(player->character->itemPackages.front().items.front().quantity == 1U);
    CHECK(player->character->itemPackages.front().items[2].quantity == 1U);
    const auto reload = fixture.runtime.ProcessDrainPendingSends(fixture.seed.sessionId);
    CHECK(AttributeAnimationCount(reload.clientSends, player->ActorId()) == 0U);
    CHECK(AttributeAnimationCount(reload.clientSends, player->ActorId(), 0x05FA3065U) == 0U);
    REQUIRE(fixture.runtime.ProcessSessionBegin({ fixture.seed.sessionId, true }).Succeeded());
    player = fixture.Player();
    CHECK(player->character->parameters.hpMax == base.hpMax + foodAmount + requested);
    CHECK(player->character->attributeMedicineBonuses == bonuses);
    const auto* liveFood = player->statusEffects.Get(ToEffectId(23999U));
    REQUIRE(liveFood);
    const auto foodExpiry = liveFood->ExpiresAt();
    REQUIRE(row.extra < foodExpiry);
    player->SetHp(player->character->parameters.hpMax);
    constexpr std::string_view selectedDelete =
        "DELETE FROM chara_status_effects WHERE character_id=? AND status_id=? AND duration=? AND magnitude=? AND tick=? AND tier=? AND extra=?";
    const auto deletes = fixture.QueryCount(selectedDelete);
    const auto debits  = fixture.QueryCount(kUpdateServerItemQuantitySql);
    static_cast<void>(fixture.runtime.TickStatusEffectsAt(fixture.seed.sessionId, row.extra - 1U));
    CHECK(player->character->parameters.hpMax == base.hpMax + foodAmount + requested);
    const auto attributeExpired = fixture.runtime.TickStatusEffectsAt(fixture.seed.sessionId, row.extra);
    CHECK(player->character->parameters.hpMax == base.hpMax + foodAmount);
    CHECK(player->Hp() == base.hpMax + foodAmount);
    CHECK(player->character->attributeMedicineBonuses == decltype(player->character->attributeMedicineBonuses){});
    REQUIRE(player->character->foodBonuses.size() == 1U);
    CHECK(player->character->foodBonuses.front().amount == static_cast<std::int32_t>(foodAmount));
    CHECK(fixture.QueryCount(selectedDelete) == deletes + 1U);
    CheckAttributeProperty(attributeExpired.clientSends, player->ActorId(), "charaWork.parameterSave.hp[0]", base.hpMax + foodAmount);
    CheckAttributeProperty(attributeExpired.clientSends, player->ActorId(), "charaWork.parameterSave.hpMax[0]", base.hpMax + foodAmount);
    const auto afterAttribute = LoadCharacterCore(player->ActorId());
    REQUIRE(afterAttribute.Succeeded());
    CHECK(SameAttributeMedicineRow(SelectedAttributeRow(*afterAttribute.character, 223999U), food));
    CHECK(std::none_of(afterAttribute.character->statusEffects.begin(), afterAttribute.character->statusEffects.end(), [](const auto& effect)
                       {
                           return effect.statusId == 300014U;
                       }));
    const auto foodExpired = fixture.runtime.TickStatusEffectsAt(fixture.seed.sessionId, foodExpiry);
    CHECK_FALSE(player->statusEffects.Has(ToEffectId(23999U)));
    CHECK(player->character->foodBonuses.empty());
    CHECK(player->character->parameters.hpMax == base.hpMax);
    CHECK(player->Hp() == base.hpMax);
    CHECK(player->character->attributeMedicineBonuses == decltype(player->character->attributeMedicineBonuses){});
    CheckAttributeProperty(foodExpired.clientSends, player->ActorId(), "charaWork.parameterSave.hp[0]", base.hpMax);
    CheckAttributeProperty(foodExpired.clientSends, player->ActorId(), "charaWork.parameterSave.hpMax[0]", base.hpMax);
    CHECK(AttributeAnimationCount(attributeExpired.clientSends, player->ActorId()) == 0U);
    CHECK(AttributeAnimationCount(foodExpired.clientSends, player->ActorId()) == 0U);
    CHECK(AttributeAnimationCount(foodExpired.clientSends, player->ActorId(), 0x05FA3065U) == 0U);
    CHECK(fixture.QueryCount(kUpdateServerItemQuantitySql) == debits);
    CHECK(player->character->itemPackages.front().items.front().quantity == 1U);
    CHECK(player->character->itemPackages.front().items[2].quantity == 1U);
}

TEST_CASE("Return refills MP and adds five percent wear after KO", "[map][Return][inventory][database][attribute-medicine]")
{
    using namespace bahamut::map;
    AttributeFixture fixture(attributeCases[1].item);
    auto*            player = fixture.Player();
    const auto       gear   = std::find_if(fixture.catalog.entries.begin(), fixture.catalog.entries.end(), [](const auto& entry)
                                           {
                                       return entry.itemId == 9040001U;
                                           });
    REQUIRE(gear != fixture.catalog.entries.end());
    REQUIRE(gear->durability >= 10U);
    auto& character                     = *player->character;
    character.parameters.mainSkillLevel = character.classLevels.gla = 20U;
    character.parameters.hp                                         = 5U;
    character.parameters.hpMax                                      = 100U;
    character.parameters.mp                                         = 123U;
    character.parameters.mpMax                                      = 500U;
    character.parameters.tp                                         = 2277U;
    character.actorState                                            = bahamut::protocol::map::kSetActorStatePassive;
    const auto durabilityOf                                         = [&]
    {
        for (const auto& item : character.itemPackages.front().items)
        {
            if (item.serverItemId == 9007199254740994ULL)
            {
                REQUIRE(item.modifiers.has_value());
                return item.modifiers->durability;
            }
        }
        FAIL("equipped item missing");
        return 0U;
    };
    REQUIRE(durabilityOf() == gear->durability);

    const std::uint32_t loss = (gear->durability + 19U) / 20U;
    static_cast<void>(fixture.runtime.DamagePlayer(player->sessionId, 0x200U, 9999U, 1000U));
    REQUIRE(player->playerState == PlayerLifeState::KO);
    REQUIRE(character.parameters.mpMax == 500U);
    CHECK(character.parameters.mp == 123U);
    CHECK(durabilityOf() == gear->durability - loss);

    const auto revived = fixture.runtime.RevivePlayer(player->sessionId);
    REQUIRE(revived.Succeeded());
    CHECK(player->playerState == PlayerLifeState::Normal);
    CHECK(character.parameters.hp == 100U);
    CHECK(character.parameters.mpMax == 199U);
    CHECK(character.parameters.mp == 199U);
    CHECK(player->statusEffects.Has(ToEffectId(223165U - kCharacterStatusEffectIdBase)));
    CHECK(character.parameters.tp == 2277U);
    CHECK(durabilityOf() == gear->durability - 2U * loss);
    CHECK(character.itemPackages.front().items.size() == 2U);
}

TEST_CASE("Superseded login settles a retained medicine transaction", "[map][Attribute][medicine][inventory][database][session][attribute-medicine]")
{
    using namespace bahamut::map;
    AttributeFixture fixture(attributeCases[1].item);
    fixture.runtime.EnableCharacterSessionOwnership();
    constexpr std::uint64_t oldWorld = 77;
    const auto              claim    = [&](std::uint8_t fill)
    {
        bahamut::crypto::CharacterSessionKey key{};
        key.fill(fill);
        REQUIRE(bahamut::db::PreparedStmt(std::string(bahamut::world::kClaimCharacterSessionSql), fixture.seed.sessionId, key) != nullptr);
    };
    // World claims the row for each login; this Map applies the key it loads.
    claim(1);
    REQUIRE(fixture.runtime.ProcessSessionEnd({ fixture.seed.sessionId }).Succeeded());
    REQUIRE(fixture.runtime.ProcessSessionBegin({ fixture.seed.sessionId, true, 0, oldWorld }).Succeeded());
    static_cast<void>(fixture.runtime.ProcessDrainPendingSends(fixture.seed.sessionId));
    const auto expected = ExpectedAttributePair(attributeCases[1], fixture.Player()->character->parameters);

    // The ACK is lost and the outage outlasts the release, so no retry settles it first.
    fixture.dbInterface.db.onNextCommit([]
                                        {
                                        },
                                        true);
    static_cast<void>(fixture.Use());
    REQUIRE(fixture.Player()->resourceMedicineInventoryUnknown);
    claim(2);

    const auto confirms = [](const MapRuntimeResult& result)
    {
        return std::any_of(result.backendSends.begin(), result.backendSends.end(), [](const auto& message)
                           {
                               const auto* confirm = std::get_if<bahamut::ipc::SessionEndConfirm>(&message);
                               return confirm != nullptr && confirm->errorCode == 0;
                           });
    };
    const bahamut::ipc::SessionEnd oldEnd{ fixture.seed.sessionId, {}, oldWorld };

    SECTION("replacement on the same Map")
    {
        REQUIRE(fixture.runtime.ProcessSessionBegin({ fixture.seed.sessionId, true, 0, oldWorld + 1 }).Succeeded());
        auto* player = fixture.Player();
        CHECK(player->worldRegistrationGeneration == oldWorld + 1);
        CHECK_FALSE(player->resourceMedicineInventoryUnknown);
        CHECK(player->character->itemPackages.front().items.front().quantity == 1U);
        CHECK(SelectedAttributeRow(*player->character, attributeCases[1].status).magnitude == expected);

        const auto ended = fixture.runtime.ProcessSessionEnd(oldEnd);
        CHECK(ended.Succeeded());
        CHECK(confirms(ended));
        CHECK(fixture.Player()->worldRegistrationGeneration == oldWorld + 1);
    }
    SECTION("old Map ends after the replacement started elsewhere")
    {
        const auto ended = fixture.runtime.ProcessSessionEnd(oldEnd);
        CHECK(ended.Succeeded());
        CHECK(confirms(ended));
        CHECK_FALSE(fixture.runtime.Sessions().Contains(fixture.seed.sessionId));
    }
}
