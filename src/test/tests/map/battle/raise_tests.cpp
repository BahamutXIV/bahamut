#include <catch2/catch_test_macros.hpp>

#include "harness/require.h"
#include "harness/starter_actions.h"
#include <catch2/generators/catch_generators.hpp>

#include "actor/actor_status_update.h"
#include "actor/attribute_medicine.h"
#include "actor/character_state.h"
#include "battle/raise.h"
#include "db/database.h"
#include "hash/murmur2.h"
#include "lua/items.h"
#include "map/map_lua_runtime_tests_common.h"
#include "protocol/game/s2c/0x0137_set_actor_property.h"
#include "protocol/game/support/lua_params.h"
#include "utils/charutils.h"

#include <sol/sol.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace
{

TEST_CASE("A clean raise applies Weakness", "[map][raise]")
{
    const bahamut::map::RaisePenaltyPlan plan =
        bahamut::map::GetRaisePenaltyPlan(false, false, false, 17U, false);
    BAHAMUT_REQUIRE((!plan.removeWeakness && !plan.removeBrinkOfDeath), "a clean raise should remove nothing");
    BAHAMUT_REQUIRE(plan.status == bahamut::map::RaisePenaltyStatus::Weakness, "a clean raise should apply Weakness");
    BAHAMUT_REQUIRE(plan.durationSeconds == 180U, "a clean raise should last the retail 180 seconds");
}

TEST_CASE("A raise on a weakened target progresses Weakness to Brink", "[map][raise]")
{
    const bahamut::map::RaisePenaltyPlan plan =
        bahamut::map::GetRaisePenaltyPlan(false, true, false, 17U, false);
    BAHAMUT_REQUIRE((plan.removeWeakness && !plan.removeBrinkOfDeath), "a weakened raise should clear Weakness first");
    BAHAMUT_REQUIRE(plan.status == bahamut::map::RaisePenaltyStatus::BrinkOfDeath, "a weakened raise should progress to Brink of Death");
    BAHAMUT_REQUIRE(plan.durationSeconds == 180U, "the progressed penalty should keep the full duration");
}

TEST_CASE("A raise on a Brink target stays at Brink", "[map][raise]")
{
    const bahamut::map::RaisePenaltyPlan plan =
        bahamut::map::GetRaisePenaltyPlan(false, false, true, 17U, false);
    BAHAMUT_REQUIRE((!plan.removeWeakness && !plan.removeBrinkOfDeath), "a brink raise should remove nothing");
    BAHAMUT_REQUIRE(plan.status == bahamut::map::RaisePenaltyStatus::BrinkOfDeath, "a brink raise should stay at Brink of Death");
}

TEST_CASE("A suppressed raise clears carried Weakness and applies no new penalty", "[map][raise]")
{
    const bahamut::map::RaisePenaltyPlan plan =
        bahamut::map::GetRaisePenaltyPlan(true, true, false, 17U, false);
    BAHAMUT_REQUIRE((plan.removeWeakness && !plan.removeBrinkOfDeath), "a suppressed raise should clear the carried Weakness");
    BAHAMUT_REQUIRE(plan.status == bahamut::map::RaisePenaltyStatus::None, "a suppressed raise should apply no new penalty");
}

TEST_CASE("Revival durability loss scales by level and rounds up", "[map][raise]")
{
    using bahamut::map::RevivalDurabilityLoss;
    BAHAMUT_REQUIRE(bahamut::map::kKoDurabilityLossPercent == 5U, "KO and Return should each wear five percent");
    BAHAMUT_REQUIRE(RevivalDurabilityLoss(2400U, 9U) == 0U, "levels below ten should lose no durability");
    BAHAMUT_REQUIRE((RevivalDurabilityLoss(2400U, 10U) == 60U && RevivalDurabilityLoss(2400U, 19U) == 60U), "levels ten through nineteen should halve wear");
    BAHAMUT_REQUIRE(RevivalDurabilityLoss(2400U, 20U) == 120U, "level twenty should lose the full five percent");
    BAHAMUT_REQUIRE(RevivalDurabilityLoss(87840U, 50U) == 4392U, "a large maximum should lose five percent");
    BAHAMUT_REQUIRE(RevivalDurabilityLoss(2405U, 50U) == 121U, "fractional durability loss should round up");
    BAHAMUT_REQUIRE(RevivalDurabilityLoss(2405U, 10U, 20) == 49U, "reduction should apply before rounding");
    BAHAMUT_REQUIRE((RevivalDurabilityLoss(2400U, 50U, 100) == 0U && RevivalDurabilityLoss(2400U, 50U, 150) == 0U), "full reduction should prevent wear");
    BAHAMUT_REQUIRE(RevivalDurabilityLoss(5U, 50U) == 1U, "a tiny maximum should still lose one point");
    BAHAMUT_REQUIRE(RevivalDurabilityLoss(0U, 50U) == 0U, "an item without a durability track should lose nothing");
}

TEST_CASE("Level ten with the trait halves the Weakness duration", "[map][raise]")
{
    const bahamut::map::RaisePenaltyPlan halved =
        bahamut::map::GetRaisePenaltyPlan(false, false, false, 10U, true);
    const bahamut::map::RaisePenaltyPlan kept =
        bahamut::map::GetRaisePenaltyPlan(false, false, false, 11U, true);
    const bahamut::map::RaisePenaltyPlan untraited =
        bahamut::map::GetRaisePenaltyPlan(false, false, false, 10U, false);

    BAHAMUT_REQUIRE(halved.durationSeconds == 90U, "level 10 with the trait should halve Weakness to 90 seconds");
    BAHAMUT_REQUIRE(kept.durationSeconds == 180U, "level 11 should keep the full duration");
    BAHAMUT_REQUIRE(untraited.durationSeconds == 180U, "level 10 without the trait should keep the full duration");
}

} // namespace

TEST_CASE("Raise penalty plans project Weakness then Brink resource maxima", "[map][raise][stats]")
{
    using namespace bahamut::map;
    CharacterCore character;
    character.tribe                = 1U;
    character.parameters.mainSkill = bahamut::ClassId::Pug;
    character.classLevels.pug      = 50U;
    character.currentJob           = bahamut::ClassId::Mnk;
    const auto apply               = [&](const RaisePenaltyPlan& plan)
    {
        std::erase_if(character.statusEffects, [&](const auto& row)
                      {
                          return (plan.removeWeakness && row.statusId == 223165U) ||
                                 (plan.removeBrinkOfDeath && row.statusId == 223197U);
                      });
        if (plan.status != RaisePenaltyStatus::None)
        {
            CharacterStatusEffect row;
            row.statusId = plan.status == RaisePenaltyStatus::Weakness ? 223165U : 223197U;
            row.duration = plan.durationSeconds;
            character.statusEffects.push_back(row);
        }
        REQUIRE(RecalculatePlayerParameters(character));
    };
    apply(GetRaisePenaltyPlan(false, false, false, 50U, false));
    CHECK(character.parameters.hpMax == 1695U);
    CHECK(character.parameters.mpMax == 1380U);
    CHECK(character.parameters.attack == 340U);
    apply(GetRaisePenaltyPlan(false, true, false, 50U, false));
    REQUIRE(character.statusEffects.size() == 1U);
    CHECK(character.parameters.hpMax == 1130U);
    CHECK(character.parameters.mpMax == 920U);
    CHECK(character.parameters.attack == 170U);
    apply(GetRaisePenaltyPlan(true, false, true, 50U, false));
    CHECK(character.statusEffects.empty());
    CHECK(character.parameters.hpMax == 2259U);
    CHECK(character.parameters.mpMax == 1839U);
    CHECK(character.parameters.attack == 340U);
}

namespace
{

void CheckTonicRaiseProjection(const bool brink, const std::string_view pendingChange = {}, const bool shiftedTimer = false)
{
    using namespace bahamut::map;
    using namespace bahamut::test::map_lua_runtime;
    const std::string_view mode = GENERATE("known", "lostAck", "reload");
    auto                   seed = MakeSession();
    seed.character->statusEffects.clear();
    seed.character->parameters.hp = seed.character->parameters.hpMax = 100U;
    seed.character->itemPackages                                     = { { kCharacterItemPackageNormal,
                                                                           { MakeInventoryItem(9007199254740993ULL, 3020412U, 2U, 1U) } } };
    auto recipientSeed                                               = MakeSession();
    recipientSeed.sessionId = recipientSeed.character->id = 0x200U;
    recipientSeed.character->name                         = "TonicRecipient";
    recipientSeed.character->statusEffects.clear();
    recipientSeed.character->itemPackages.clear();
    recipientSeed.character->parameters.hp = recipientSeed.character->parameters.hpMax = 100U;
    recipientSeed.character->parameters.mainSkillLevel = recipientSeed.character->classLevels.gla = 25U;
    if (brink)
    {
        recipientSeed.character->statusEffects.push_back({ 223165U, 180U, 100U, 0U, 0U, 0U });
    }
    const bool                           hpMedicineExpiredAtPrepare = pendingChange == "hpMedicineExpiredAtPrepare";
    const bool                           hpMedicineExpiry           = pendingChange == "hpMedicineExpiry" || hpMedicineExpiredAtPrepare;
    const bool                           foodExpiry                 = pendingChange == "foodExpiry";
    std::uint64_t                        expiredAt                  = 0U;
    std::optional<CharacterStatusEffect> medicine;
    if (pendingChange == "strengthExpiry" || hpMedicineExpiry)
    {
        const auto now = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                                        std::chrono::system_clock::now().time_since_epoch())
                                                        .count());
        medicine       = MakeAttributeMedicineRow(hpMedicineExpiry ? 300014U : 300007U, { 20U, 0U }, now);
        REQUIRE(medicine);
        recipientSeed.character->statusEffects.push_back(*medicine);
    }
    if (foodExpiry)
    {
        recipientSeed.character->statusEffects.push_back({ 223999U, 1800U, 3U, 0U, 1U, 3010003U });
    }
    const auto projectExpected = [&](CharacterCore& character)
    {
        character.statusEffects = { { brink ? 223197U : 223165U, 180U, 100U, 0U, 0U, 0U } };
        character.foodBonuses.clear();
        character.attributeMedicineBonuses = {};
        REQUIRE(RecalculatePlayerParameters(character));
        const auto                              foodPrevious = character.parameters;
        const std::array<CharacterFoodBonus, 1> bonuses{ { { 0U, 30 } } };
        REQUIRE(ApplyPlayerFoodBonuses(character, std::span<const CharacterFoodBonus>(bonuses).first(foodExpiry ? 1U : 0U), foodPrevious));
        if (hpMedicineExpiry)
        {
            character.statusEffects.push_back(*medicine);
            const auto previous = character.parameters;
            REQUIRE(ApplyPlayerAttributeMedicineBonuses(character, previous, 0U));
        }
    };
    auto projected = *recipientSeed.character;
    projectExpected(projected);
    const std::uint16_t hpBonus = hpMedicineExpiry ? 20U : foodExpiry ? 30U
                                                                      : 0U;
    const std::uint16_t hpMax   = static_cast<std::uint16_t>((brink ? 354U : 531U) + hpBonus);
    const std::uint16_t mpMax   = brink ? 169U : 254U;
    CHECK(projected.parameters.hpMax == hpMax);
    CHECK(projected.parameters.mpMax == mpMax);
    CHECK(projected.battleTemp.generalParameters[0] == hpMax);
    CHECK(projected.battleTemp.generalParameters[1] == mpMax);
    CHECK(projected.parameters.attack == (brink ? 72U : 143U));
    CHECK(projected.parameters.healingMagicPotency == (brink ? 71U : 141U));
    CHECK(projected.parameters.fireResistance == (brink ? 8U : 16U));

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(*seed.character);
    dbInterface.db.AddCharacter(*recipientSeed.character);
    const auto catalog = QueryItems{}.GetItems();
    REQUIRE(catalog.Succeeded());
    auto                  zones = MakeZoneRegistry();
    bahamut::lua::LuaHost host(ProjectScriptsRoot());
    REQUIRE(host.StartupSucceeded());
    const auto                            owner = kStaticActorIdBase | 21007U;
    const std::array<StaticActorEntry, 1> actors{ { { owner, "ItemCommand", StaticActorKind::Command } } };
    const auto                            built = BuildStaticActors(actors);
    REQUIRE(built.Succeeded());
    LuaHostMapRuntime lua(host, BuildMapLuaStaticActorEntries(built.actors), {}, catalog.entries);
    SeededMapRuntime  runtime(zones, lua);
    REQUIRE(runtime.ProcessSessionBegin({ seed.sessionId, true }).Succeeded());
    REQUIRE(runtime.ProcessSessionBegin({ recipientSeed.sessionId, true }).Succeeded());
    auto* source    = runtime.Sessions().GetSession(seed.sessionId);
    auto* recipient = runtime.Sessions().GetSession(recipientSeed.sessionId);
    REQUIRE(source);
    REQUIRE(recipient);
    recipient->SetHp(5U);
    REQUIRE(runtime.DamagePlayer(recipientSeed.sessionId, 0x300U, 999999U, 1000U).Succeeded());
    REQUIRE(recipient->playerState == PlayerLifeState::KO);
    const std::uint16_t pendingMp = mode == "known" ? 100U : recipient->character->parameters.mpMax;
    REQUIRE(runtime.SetActorMp(recipientSeed.sessionId, pendingMp).Succeeded());
    if (hpMedicineExpiredAtPrepare)
    {
        expiredAt      = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                                        std::chrono::system_clock::now().time_since_epoch())
                                                        .count()) -
                         1U;
        const auto row = std::find_if(recipient->character->statusEffects.begin(), recipient->character->statusEffects.end(), [](const auto& value)
                                      {
                                          return value.statusId == 300014U;
                                      });
        REQUIRE(row != recipient->character->statusEffects.end());
        const auto advanced = bahamut::db::PreparedStmt(
            "UPDATE chara_status_effects SET extra=? WHERE character_id=? AND status_id=? AND extra=?",
            expiredAt,
            recipient->ActorId(),
            row->statusId,
            row->extra);
        REQUIRE(advanced);
        REQUIRE(advanced->RowsAffected() == 1U);
        row->extra = expiredAt;
        CHECK_FALSE(AttributeMedicineRowIsActive(*row, expiredAt + 1U));
        CHECK(recipient->character->parameters.hpMax == 728U);
        CHECK(std::any_of(recipient->character->attributeMedicineBonuses.begin(), recipient->character->attributeMedicineBonuses.end(), [](const auto& bonus)
                          {
                              return bonus.statusId == 300014U && bonus.primaryApplied == 20U;
                          }));
    }
    std::uint32_t shiftedExpiry = 0U;
    if (shiftedTimer)
    {
        // Sits behind Weakness, so removing Weakness moves it down a slot.
        REQUIRE(runtime.AddActorStatusEffect(recipientSeed.sessionId, recipient->ActorId(), 223129U, 0U, 0U, 600U, 0U).Succeeded());
        const auto  effectId = ToEffectId(23129U);
        const auto* held     = recipient->statusEffects.Get(effectId);
        REQUIRE(held);
        REQUIRE(recipient->statusEffects.RefreshTime(effectId, held->appliedAt - 300000U));
        shiftedExpiry = static_cast<std::uint32_t>(recipient->statusEffects.Get(effectId)->ExpiresAt() / 1000U);
    }
    const auto parametersBefore = recipient->character->parameters;
    const auto generalBefore    = recipient->character->battleTemp.generalParameters;
    CHECK(parametersBefore.attack == 143U);
    CHECK(parametersBefore.healingMagicPotency == 141U);
    CHECK(parametersBefore.fireResistance == 16U);
    projected = *recipient->character;
    projectExpected(projected);
    source->currentTarget = recipient->ActorId();
    static_cast<void>(runtime.ProcessDrainPendingSends(seed.sessionId));
    static_cast<void>(runtime.ProcessDrainPendingSends(recipientSeed.sessionId));
    if (mode != "known" || !pendingChange.empty())
    {
        dbInterface.db.onNextCommit([&]
                                    {
                                        CHECK(recipient->tonicMedicineRaisePending);
                                        CHECK(recipient->character->parameters.hp == 0U);
                                        CHECK(recipient->character->parameters.mp == pendingMp);
                                        CHECK(recipient->character->parameters.hpMax == (brink ? 531U : 708U) + hpBonus);
                                        CHECK(recipient->character->parameters.mpMax == (brink ? 254U : 338U));
                                        CHECK(recipient->character->parameters == parametersBefore);
                                        CHECK(recipient->character->battleTemp.generalParameters == generalBefore);
                                        if ((medicine || foodExpiry) && !hpMedicineExpiredAtPrepare)
                                        {
                                            const auto now = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                                                                            std::chrono::system_clock::now().time_since_epoch())
                                                                                            .count());
                                            expiredAt      = now;
                                            if (medicine)
                                            {
                                                const auto row = std::find_if(recipient->character->statusEffects.begin(), recipient->character->statusEffects.end(), [&](const auto& value)
                                                                              {
                                                                                  return value.statusId == medicine->statusId;
                                                                              });
                                                REQUIRE(row != recipient->character->statusEffects.end());
                                                // Expire at the application clock rather than projecting into its future.
                                                if (hpMedicineExpiry)
                                                {
                                                    const auto advanced = bahamut::db::PreparedStmt(
                                                        "UPDATE chara_status_effects SET extra=? WHERE character_id=? AND status_id=? AND extra=?",
                                                        now,
                                                        recipient->ActorId(),
                                                        row->statusId,
                                                        row->extra);
                                                    REQUIRE(advanced);
                                                    REQUIRE(advanced->RowsAffected() == 1U);
                                                }
                                                row->extra = now;
                                            }
                                            else
                                            {
                                                const auto* live = recipient->statusEffects.Get(ToEffectId(23999U));
                                                REQUIRE(live);
                                                auto elapsed      = *live;
                                                elapsed.appliedAt = now - elapsed.durationMs;
                                                REQUIRE(recipient->statusEffects.UpdateFields(elapsed));
                                            }
                                            const auto expired = runtime.TickStatusEffectsAt(recipientSeed.sessionId, now);
                                            REQUIRE(expired.Succeeded());
                                            if (hpMedicineExpiry || foodExpiry)
                                            {
                                                CHECK(expired.clientSends.empty());
                                                CHECK(recipient->character->parameters == parametersBefore);
                                                CHECK(recipient->character->battleTemp.generalParameters == generalBefore);
                                                if (hpMedicineExpiry)
                                                {
                                                    CHECK(std::any_of(recipient->character->attributeMedicineBonuses.begin(), recipient->character->attributeMedicineBonuses.end(), [](const auto& bonus)
                                                                      {
                                                                          return bonus.statusId == 300014U && bonus.primaryApplied == 20U;
                                                                      }));
                                                }
                                                else
                                                {
                                                    CHECK(recipient->statusEffects.Has(ToEffectId(23999U)));
                                                    REQUIRE(recipient->character->foodBonuses.size() == 1U);
                                                    CHECK(recipient->character->foodBonuses.front().amount == 30);
                                                }
                                            }
                                            else
                                            {
                                                CHECK_FALSE(expired.clientSends.empty());
                                            }
                                            CHECK(recipient->character->parameters.strength == 85U);
                                            CHECK(recipient->character->battleTemp.generalParameters[3] == 85U);
                                        }
                                        else if (pendingChange == "battleTemp")
                                        {
                                            recipient->character->battleTemp.generalParameters[3] = 86U;
                                        }
                                        else if (pendingChange == "poolMaximum")
                                        {
                                            ++recipient->character->parameters.hpMax;
                                        }
                                        else if (pendingChange == "poolProjection")
                                        {
                                            recipient->character->attributeAllocation.vitality += 4U;
                                            auto changed          = *recipient->character;
                                            changed.statusEffects = { { 223165U, 180U, 100U, 0U, 0U, 0U } };
                                            REQUIRE(RecalculatePlayerParameters(changed));
                                            CHECK(changed.parameters.hpMax == 534U);
                                            CHECK(changed.parameters.mpMax == 254U);
                                        }
                                        if (mode == "reload")
                                        {
                                            REQUIRE(runtime.Sessions().ApplySessionBegin({ seed.sessionId, true, 0U, 0x100000002ULL }, zones).Succeeded());
                                        }
                                    },
                                    mode != "known");
    }
    const auto                actor = source->ActorId();
    std::vector<std::uint8_t> params{ 0x07U, static_cast<std::uint8_t>(actor >> 24U), static_cast<std::uint8_t>(actor >> 16U), static_cast<std::uint8_t>(actor >> 8U), static_cast<std::uint8_t>(actor), 0U, 0U, static_cast<std::uint8_t>(kCharacterItemPackageNormal) };
    AppendLuaEnd(params);
    const auto packet = BuildEventStartPacket(seed.sessionId, actor, owner, 0U, 0U, 0U, "commandContent", params);
    REQUIRE(packet);
    static_cast<void>(ProcessClientSubPacket(runtime, *packet));
    if (pendingChange == "poolMaximum" || pendingChange == "poolProjection")
    {
        const auto changedParameters  = recipient->character->parameters;
        const auto changedGeneral     = recipient->character->battleTemp.generalParameters;
        auto       expectedParameters = parametersBefore;
        if (pendingChange == "poolMaximum")
        {
            ++expectedParameters.hpMax;
        }
        CHECK(changedParameters == expectedParameters);
        CHECK(changedGeneral == generalBefore);
        for (const auto tick : { 1U, 2U })
        {
            runtime.TickMobs(tick);
            CHECK(recipient->tonicMedicineRaisePending);
            CHECK(recipient->playerState == PlayerLifeState::KO);
            CHECK(recipient->character->parameters == changedParameters);
            CHECK(recipient->character->battleTemp.generalParameters == changedGeneral);
            if (pendingChange == "poolProjection")
            {
                CHECK(recipient->character->attributeAllocation.vitality == 4U);
            }
            CHECK_FALSE(recipient->statusEffects.Has(ToEffectId(23165U)));
            CHECK(runtime.ProcessDrainPendingSends(recipientSeed.sessionId).clientSends.empty());
            CHECK(runtime.RevivePlayer(recipientSeed.sessionId).error == MapPlayerReviveError::PendingMedicine);
            if (mode != "reload")
            {
                CHECK(source->resourceMedicineInventoryUnknown);
            }
        }
        return;
    }
    if (mode != "known")
    {
        CHECK(recipient->tonicMedicineRaisePending);
        CHECK(recipient->character->parameters.hp == 0U);
        auto expectedParameters = parametersBefore;
        auto expectedGeneral    = generalBefore;
        if (pendingChange == "strengthExpiry")
        {
            expectedParameters.strength = 85U;
            expectedGeneral[3]          = 85U;
        }
        else if (pendingChange == "battleTemp")
        {
            expectedGeneral[3] = 86U;
        }
        CHECK(recipient->character->parameters == expectedParameters);
        CHECK(recipient->character->battleTemp.generalParameters == expectedGeneral);
        runtime.TickMobs(1U);
    }
    const auto sends = runtime.ProcessDrainPendingSends(recipientSeed.sessionId);
    source           = runtime.Sessions().GetSession(seed.sessionId);
    REQUIRE(source);
    CHECK_FALSE(source->resourceMedicineInventoryUnknown);
    CHECK_FALSE(recipient->tonicMedicineRaisePending);
    CHECK(recipient->playerState == PlayerLifeState::Normal);
    CHECK(recipient->character->parameters.hpMax == hpMax);
    CHECK(recipient->character->parameters.mpMax == mpMax);
    CHECK(recipient->character->parameters.hp == hpMax);
    const auto mp = std::min(pendingMp, mpMax);
    CHECK(recipient->character->parameters.mp == mp);
    CHECK(recipient->character->parameters.tp == parametersBefore.tp);
    projected.parameters.hp = hpMax;
    projected.parameters.mp = mp;
    CHECK(recipient->character->parameters == projected.parameters);
    CHECK(recipient->character->battleTemp.generalParameters == projected.battleTemp.generalParameters);
    if (!pendingChange.empty())
    {
        CHECK(recipient->character->parameters.strength == 85U);
        CHECK(recipient->character->battleTemp.generalParameters[3] == 85U);
        CHECK(recipient->strength == 85U);
        if (pendingChange == "strengthExpiry")
        {
            CHECK(std::none_of(recipient->character->attributeMedicineBonuses.begin(), recipient->character->attributeMedicineBonuses.end(), [](const auto& bonus)
                               {
                                   return bonus.statusId == 300007U;
                               }));
        }
    }
    CHECK(recipient->character->parameters.attack == (brink ? 72U : 143U));
    CHECK(recipient->character->parameters.healingMagicPotency == (brink ? 71U : 141U));
    CHECK(recipient->character->parameters.fireResistance == (brink ? 8U : 16U));
    CHECK(recipient->character->battleTemp.generalParameters[17] == (brink ? 72U : 143U));
    CHECK(recipient->character->battleTemp.generalParameters[24] == (brink ? 71U : 141U));
    CHECK(recipient->character->battleTemp.generalParameters[9] == (brink ? 8U : 16U));
    CHECK(recipient->attack == (brink ? 72U : 143U));
    CHECK(recipient->healingMagicPotency == (brink ? 71U : 141U));
    CHECK(recipient->fireResistance == (brink ? 8U : 16U));
    CHECK(recipient->statusEffects.Has(ToEffectId(brink ? 23197U : 23165U)));
    CHECK_FALSE(recipient->statusEffects.Has(ToEffectId(brink ? 23165U : 23197U)));
    const auto saved = LoadCharacterCore(recipient->ActorId());
    REQUIRE(saved.Succeeded());
    CHECK(saved.character->parameters.hp == hpMax);
    CHECK(saved.character->parameters.mp == mp);
    const std::array<bahamut::protocol::map::SetActorPropertyValue, 5> values{
        bahamut::protocol::map::MakeSetActorPropertyUInt16(bahamut::hash::MurmurHash2("charaWork.parameterSave.hp[0]"), hpMax),
        bahamut::protocol::map::MakeSetActorPropertyUInt16(bahamut::hash::MurmurHash2("charaWork.parameterSave.hpMax[0]"), hpMax),
        bahamut::protocol::map::MakeSetActorPropertyUInt16(bahamut::hash::MurmurHash2("charaWork.parameterSave.mp"), mp),
        bahamut::protocol::map::MakeSetActorPropertyUInt16(bahamut::hash::MurmurHash2("charaWork.parameterSave.mpMax"), mpMax),
        bahamut::protocol::map::MakeSetActorPropertyUInt16(bahamut::hash::MurmurHash2("charaWork.parameterTemp.tp"), recipient->character->parameters.tp),
    };
    const auto pools = bahamut::protocol::map::BuildSetActorPropertyValuesPacket(recipient->ActorId(), "charaWork/stateAtQuicklyForAll", values);
    REQUIRE(pools);
    CHECK(std::count_if(sends.clientSends.begin(), sends.clientSends.end(), [&](const auto& sent)
                        {
                            return sent.header.sourceId == recipient->ActorId() && sent.GameOpcode() == pools->GameOpcode() &&
                                   sent.payload == pools->payload;
                        }) == 1);
    if (shiftedTimer)
    {
        const auto shifted = BuildActorStatusUpdatePlan(recipient->ActorId(), 0U, 23129U, shiftedExpiry);
        REQUIRE(shifted.Succeeded());
        for (const auto& entry : shifted.entries)
        {
            REQUIRE(entry.packet);
            CHECK(std::count_if(sends.clientSends.begin(), sends.clientSends.end(), [&](const auto& sent)
                                {
                                    return sent.header.sourceId == recipient->ActorId() && sent.GameOpcode() == entry.packet->GameOpcode() &&
                                           sent.payload == entry.packet->payload;
                                }) == 1);
        }
    }
    std::vector<bahamut::protocol::SubPacket> statProperties;
    REQUIRE(runtime.AppendPlayerStatProperties(statProperties, recipient->ActorId()));
    for (const auto& expected : statProperties)
    {
        CHECK(std::count_if(sends.clientSends.begin(), sends.clientSends.end(), [&](const auto& sent)
                            {
                                return sent.header.sourceId == recipient->ActorId() && sent.GameOpcode() == expected.GameOpcode() &&
                                       sent.payload == expected.payload;
                            }) == 1);
    }
    runtime.TickMobs(2U);
    CHECK(runtime.ProcessDrainPendingSends(recipientSeed.sessionId).clientSends.empty());
    CHECK(recipient->character->parameters == projected.parameters);
    CHECK(recipient->character->battleTemp.generalParameters == projected.battleTemp.generalParameters);
    if (hpMedicineExpiry || foodExpiry)
    {
        const auto expired = runtime.TickStatusEffectsAt(recipientSeed.sessionId, expiredAt + 1U);
        REQUIRE(expired.Succeeded());
        CHECK(recipient->character->parameters.hpMax == 531U);
        CHECK(recipient->character->parameters.hp == 531U);
        CHECK(recipient->character->parameters.mpMax == 254U);
        CHECK(recipient->character->parameters.mp == mp);
        CHECK(recipient->character->battleTemp.generalParameters[0] == 531U);
        CHECK(recipient->character->attributeMedicineBonuses == decltype(recipient->character->attributeMedicineBonuses){});
        CHECK(recipient->character->foodBonuses.empty());
        if (hpMedicineExpiry)
        {
            CHECK_FALSE(recipient->statusEffects.Has(ToEffectId(100014U)));
            CHECK(std::none_of(recipient->character->statusEffects.begin(), recipient->character->statusEffects.end(), [](const auto& row)
                               {
                                   return row.statusId == 300014U;
                               }));
            const auto expiredSaved = LoadCharacterCore(recipient->ActorId());
            REQUIRE(expiredSaved.Succeeded());
            CHECK(std::none_of(expiredSaved.character->statusEffects.begin(), expiredSaved.character->statusEffects.end(), [](const auto& row)
                               {
                                   return row.statusId == 300014U;
                               }));
        }
        if (foodExpiry)
        {
            CHECK_FALSE(recipient->statusEffects.Has(ToEffectId(23999U)));
        }
        std::vector<bahamut::protocol::SubPacket> expiredProperties;
        REQUIRE(runtime.AppendPlayerStatProperties(expiredProperties, recipient->ActorId()));
        for (const auto& expected : expiredProperties)
        {
            CHECK(std::any_of(expired.clientSends.begin(), expired.clientSends.end(), [&](const auto& sent)
                              {
                                  return sent.header.sourceId == recipient->ActorId() && sent.GameOpcode() == expected.GameOpcode() &&
                                         sent.payload == expected.payload;
                              }));
        }
    }
}

} // namespace

TEST_CASE("Tonic Raise publishes Weakness post-penalty pools", "[map][lua][Tonic][raise][stats][database]")
{
    CheckTonicRaiseProjection(false);
}

TEST_CASE("Tonic Raise applies and publishes Brink stat projection", "[map][lua][Tonic][raise][stats][database]")
{
    CheckTonicRaiseProjection(true);
}

TEST_CASE("Tonic Raise keeps the expiry of a shifted status", "[map][lua][Tonic][raise][status][database]")
{
    CheckTonicRaiseProjection(true, {}, true);
}

TEST_CASE("Tonic Raise reprojects stale pending non-pool stats", "[map][lua][Tonic][raise][stats][database]")
{
    const std::string_view pendingChange = GENERATE("strengthExpiry", "battleTemp");
    CheckTonicRaiseProjection(false, pendingChange);
}

TEST_CASE("Tonic Raise defers changed pending pool maxima", "[map][lua][Tonic][raise][stats][database]")
{
    const std::string_view pendingChange = GENERATE("poolMaximum", "poolProjection");
    CheckTonicRaiseProjection(false, pendingChange);
}

TEST_CASE("Tonic Raise applies held medicine and food expiry", "[map][lua][Tonic][raise][stats][database]")
{
    const std::string_view pendingChange = GENERATE("hpMedicineExpiry", "foodExpiry", "hpMedicineExpiredAtPrepare");
    CheckTonicRaiseProjection(false, pendingChange);
}

TEST_CASE("Raise item use checks the requested target through ItemCommand", "[map][lua][raise][inventory][database]")
{
    using namespace bahamut::map;
    using namespace bahamut::test::map_lua_runtime;
    const std::string_view scenario = GENERATE("valid", "failed-roll", "other-zone", "out-of-range", "malformed-chance");
    CAPTURE(scenario);
    const bool refused = scenario != "valid" && scenario != "failed-roll";
    auto       seed    = MakeSession();
    seed.character->statusEffects.clear();
    seed.character->parameters.hp = seed.character->parameters.hpMax = 100U;
    seed.character->itemPackages                                     = { { kCharacterItemPackageNormal,
                                                                           { MakeInventoryItem(9007199254740993ULL, 3020411U, 2U, 1U) } } };
    auto recipientSeed                                               = MakeSession();
    recipientSeed.sessionId = recipientSeed.character->id = 0x200U;
    recipientSeed.character->name                         = "RaiseRecipient";
    recipientSeed.character->statusEffects.clear();
    recipientSeed.character->itemPackages.clear();
    recipientSeed.character->parameters.hp = recipientSeed.character->parameters.hpMax = 100U;

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(*seed.character);
    dbInterface.db.AddCharacter(*recipientSeed.character);
    const auto catalog = QueryItems{}.GetItems();
    REQUIRE(catalog.Succeeded());
    auto                  zones = MakeZoneRegistry();
    bahamut::lua::LuaHost host(ProjectScriptsRoot());
    REQUIRE(host.StartupSucceeded());
    const auto                            owner = kStaticActorIdBase | 21007U;
    const std::array<StaticActorEntry, 1> actors{ { { owner, "ItemCommand", StaticActorKind::Command } } };
    const auto                            built = BuildStaticActors(actors);
    REQUIRE(built.Succeeded());
    LuaHostMapRuntime lua(host, BuildMapLuaStaticActorEntries(built.actors), {}, catalog.entries);
    SeededMapRuntime  runtime(zones, lua);
    REQUIRE(runtime.ProcessSessionBegin({ seed.sessionId, true }).Succeeded());
    REQUIRE(runtime.ProcessSessionBegin({ recipientSeed.sessionId, true }).Succeeded());
    auto* source    = runtime.Sessions().GetSession(seed.sessionId);
    auto* recipient = runtime.Sessions().GetSession(recipientSeed.sessionId);
    REQUIRE(source);
    REQUIRE(recipient);
    source->character->actorState    = bahamut::protocol::map::kSetActorStatePassive;
    source->character->parameters.hp = source->character->parameters.hpMax = 100U;
    recipient->SetHp(5U);
    REQUIRE(runtime.DamagePlayer(recipientSeed.sessionId, 0x300U, 999999U, 1000U).Succeeded());
    REQUIRE(recipient->IsKO());
    source->knownPlayerActorIds = { recipient->ActorId() };
    if (scenario == "other-zone")
    {
        // A forged request can name a player this client never spawned.
        ++recipient->zoneId;
        source->knownPlayerActorIds.clear();
    }
    else if (scenario == "out-of-range")
    {
        recipient->character->position.x += 40.0F;
    }
    else if (scenario == "malformed-chance")
    {
        REQUIRE(host.RequireModule("globals/items/consumables").Succeeded());
        sol::state_view(host.RawState()).script("bahamut.consumableCatalog[3020411].effects[1].chance = 'high'");
    }
    std::uint32_t draws = 0U;
    runtime.SetRaiseItemDraw([&]
                             {
                                 ++draws;
                                 return scenario == "valid" ? 0.0 : 0.99;
                             });

    const auto                actor = source->ActorId();
    std::vector<std::uint8_t> params{ 0x07U, static_cast<std::uint8_t>(actor >> 24U), static_cast<std::uint8_t>(actor >> 16U), static_cast<std::uint8_t>(actor >> 8U), static_cast<std::uint8_t>(actor), 0U, 0U, static_cast<std::uint8_t>(kCharacterItemPackageNormal) };
    AppendLuaNil(params);
    AppendLuaNumber(params, 1);
    AppendLuaNil(params);
    bahamut::protocol::game::support::AppendLuaActor(params, recipient->ActorId());
    AppendLuaEnd(params);
    const auto packet = BuildEventStartPacket(seed.sessionId, actor, owner, 0U, 0U, 0U, "commandContent", params);
    REQUIRE(packet);
    static_cast<void>(ProcessClientSubPacket(runtime, *packet));

    const auto bag = std::find_if(source->character->itemPackages.begin(), source->character->itemPackages.end(), [](const auto& package)
                                  {
                                      return package.packageId == kCharacterItemPackageNormal;
                                  });
    REQUIRE(bag != source->character->itemPackages.end());
    REQUIRE(bag->items.size() == 1U);
    CHECK(bag->items.front().quantity == (refused ? 2U : 1U));
    CHECK(source->statusEffects.Has(ToEffectId(23998U)) != refused);
    CHECK(recipient->IsKO() == (scenario != "valid"));
    CHECK(draws == (refused ? 0U : 1U));
    CHECK(source->currentEventOwner == 0U);
}

namespace
{

bahamut::map::CharacterCore ConfirmationCharacter(const std::uint32_t id, const std::string& name)
{
    auto character = *bahamut::test::map_lua_runtime::MakeSession().character;
    character.id   = id;
    character.name = name;
    character.statusEffects.clear();
    character.scenarioQuests.clear();
    character.parameters.hp = character.parameters.hpMax = 100U;
    character.unlockedAetherytes                         = { 1280001U, 1280002U };
    return character;
}

struct ConfirmationFixture
{
    bahamut::map::CharacterCore                               source = ConfirmationCharacter(0x100U, "OfferSender");
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface{ source };
    bahamut::map::ZoneRegistry                                zones = bahamut::test::map_lua_runtime::MakeZoneRegistry();
    bahamut::lua::LuaHost                                     host{ bahamut::test::map_lua_runtime::ProjectScriptsRoot() };
    bahamut::map::LuaHostMapRuntime                           lua{ host, bahamut::test::map_lua_runtime::ProjectStaticActors() };
    bahamut::map::SeededMapRuntime                            runtime;

    explicit ConfirmationFixture(bahamut::map::IMapLuaRuntime* recordedLua = nullptr)
    : runtime(zones, recordedLua ? *recordedLua : lua)
    {
        dbInterface.db.AddCharacter(ConfirmationCharacter(0x200U, "OfferTarget"));
        dbInterface.db.AddCharacter(ConfirmationCharacter(0x300U, "NewSender"));
        for (const auto id : { 0x100U, 0x200U, 0x300U })
        {
            REQUIRE(runtime.ProcessSessionBegin({ id, true }).Succeeded());
            auto* session = runtime.Sessions().GetSession(id);
            REQUIRE(session);
            REQUIRE(session->character);
            session->character->actorState    = bahamut::protocol::map::kSetActorStatePassive;
            session->character->parameters.hp = session->character->parameters.hpMax = 100U;
        }
        bahamut::map::MapPartyState party;
        party.groupId                                       = 123U;
        party.ownerActorId                                  = 0x100U;
        party.memberActorIds                                = { 0x100U, 0x200U };
        runtime.Sessions().GetSession(0x100U)->currentParty = party;
        runtime.Sessions().GetSession(0x200U)->currentParty = party;
        bahamut::map::AetheryteSpawnRegistry spawns;
        spawns.Install({ 1280001U, 24002U, { 9.0, 8.0, 7.0, 1.5 } });
        spawns.Install({ 1280002U, 24002U, { 19.0, 8.0, 7.0, 1.5 } });
        runtime.SetAetheryteSpawns(std::move(spawns));
    }

    bahamut::map::MapSession& Target()
    {
        return *runtime.Sessions().GetSession(0x200U);
    }

    void KnockOutTarget()
    {
        REQUIRE(runtime.DamagePlayer(0x200U, 0x400U, 999999U, 1000U).Succeeded());
        REQUIRE(Target().IsKO());
    }
};

std::uint32_t ConfirmationUInt32(const std::vector<std::uint8_t>& bytes, const std::size_t offset)
{
    REQUIRE(offset + 4U <= bytes.size());
    return static_cast<std::uint32_t>(bytes[offset]) |
           (static_cast<std::uint32_t>(bytes[offset + 1U]) << 8U) |
           (static_cast<std::uint32_t>(bytes[offset + 2U]) << 16U) |
           (static_cast<std::uint32_t>(bytes[offset + 3U]) << 24U);
}

void CheckConfirmationWork(ConfirmationFixture& fixture, const bool warp, const std::uint32_t variation)
{
    using namespace bahamut::protocol;
    const std::array<std::uint32_t, 5> hashes = warp
                                                    ? std::array<std::uint32_t, 5>{ 0x8B84C602U, 0x10231510U, 0xF14D3D60U, 0x24620683U, 0x229A12A1U }
                                                    : std::array<std::uint32_t, 5>{ 0xB9DE1CD4U, 0x1A368F0BU, 0x4AAD1980U, 0xB1A26543U, 0U };
    const auto                         sends  = fixture.runtime.DrainPendingSessionSends(0x200U);
    const auto                         packet = std::find_if(sends.begin(), sends.end(), [&](const auto& sent)
                                                             {
                                         return sent.GameOpcode() == static_cast<std::uint16_t>(MapServerOpcode::SetActorProperty) &&
                                                sent.payload.size() >= 10U && ConfirmationUInt32(sent.payload, 2U) == hashes[0];
                                                             });
    REQUIRE(packet != sends.end());
    CHECK(packet->header.sourceId == 0x200U);
    CHECK(packet->header.targetId == 0x200U);
    CHECK(packet->payload[1] == 4U);
    CHECK(ConfirmationUInt32(packet->payload, 6U) == variation);
    std::size_t offset = 1U;
    for (std::size_t index = 0U; index < (warp ? 5U : 4U); ++index)
    {
        const auto width = packet->payload[offset];
        REQUIRE(ConfirmationUInt32(packet->payload, offset + 1U) == hashes[index]);
        if (index == 1U)
        {
            REQUIRE(width > 0U);
            CHECK(packet->payload[offset + 4U + width] == 0U);
            const std::string name(packet->payload.begin() + offset + 5U, packet->payload.begin() + offset + 4U + width);
            CHECK(name == (variation != 0U ? "OfferSender" : ""));
        }
        else
        {
            CHECK(width == (index == 3U ? 1U : 4U));
        }
        if (index == 2U)
        {
            CHECK(ConfirmationUInt32(packet->payload, offset + 5U) == 0U);
        }
        if (index == 3U)
        {
            CHECK(packet->payload[offset + 5U] == (variation != 0U ? 1U : 0U));
        }
        if (index == 4U)
        {
            CHECK(ConfirmationUInt32(packet->payload, offset + 5U) == (variation != 0U ? 1280001U : 0U));
        }
        offset += 5U + width;
    }
    const std::string group = warp ? "playerWork/confirmWarpCommand" : "playerWork/confirmRaiseCommand";
    CHECK(packet->payload[offset++] == 0x82U + group.size());
    REQUIRE(offset + group.size() <= packet->payload.size());
    CHECK(std::string(packet->payload.begin() + offset, packet->payload.begin() + offset + group.size()) == group);
}

} // namespace

TEST_CASE("Confirmation offers publish declared self-player work and zero clears", "[map][confirm][raise]")
{
    const bool          warp = GENERATE(false, true);
    ConfirmationFixture fixture;
    if (warp)
    {
        REQUIRE(fixture.runtime.OfferPartyTeleport(0x100U, 1280001U) == 1U);
    }
    else
    {
        fixture.KnockOutTarget();
        REQUIRE(fixture.runtime.OfferRaise(0x200U, 0x100U, false));
    }
    const auto variation = warp ? fixture.Target().pendingWarpOffer->variation : fixture.Target().pendingRaiseOffer->variation;
    CheckConfirmationWork(fixture, warp, variation);
    REQUIRE(fixture.runtime.ResolveConfirmationOffer(0x200U, warp, variation, 2U).error == bahamut::map::MapRuntimeError::None);
    CheckConfirmationWork(fixture, warp, 0U);
    CHECK_FALSE(fixture.Target().pendingWarpOffer);
    CHECK_FALSE(fixture.Target().pendingRaiseOffer);
    CHECK(fixture.Target().IsKO() == !warp);
}

TEST_CASE("Raise offers replace senders and apply the saved effect only on acceptance", "[map][confirm][raise]")
{
    ConfirmationFixture fixture;
    fixture.KnockOutTarget();
    REQUIRE(fixture.runtime.OfferRaise(0x200U, 0x100U, false));
    const auto old = fixture.Target().pendingRaiseOffer->variation;
    REQUIRE(fixture.runtime.OfferRaise(0x200U, 0x300U, true));
    const auto current = fixture.Target().pendingRaiseOffer->variation;
    REQUIRE(current != old);
    REQUIRE(fixture.runtime.ResolveConfirmationOffer(0x200U, false, old, 1U).error == bahamut::map::MapRuntimeError::None);
    CHECK(fixture.Target().IsKO());
    REQUIRE(fixture.Target().pendingRaiseOffer);
    REQUIRE(fixture.runtime.ResolveConfirmationOffer(0x200U, false, current, 1U).error == bahamut::map::MapRuntimeError::None);
    CHECK_FALSE(fixture.Target().IsKO());
    CHECK_FALSE(fixture.Target().pendingRaiseOffer);
    CHECK(fixture.Target().Hp() > 0U);
    CHECK_FALSE(fixture.Target().statusEffects.Has(bahamut::map::ToEffectId(3165U)));
    CHECK(fixture.Target().raiseCommandLockUntilMs != 0U);
    REQUIRE(fixture.runtime.ResolveConfirmationOffer(0x200U, false, current, 1U).error == bahamut::map::MapRuntimeError::None);
}

TEST_CASE("Confirmation cancel and third answers leave the current offer pending", "[map][confirm][raise]")
{
    const bool          warp   = GENERATE(false, true);
    const std::uint32_t answer = GENERATE(0U, 3U);
    ConfirmationFixture fixture;
    if (warp)
    {
        REQUIRE(fixture.runtime.OfferPartyTeleport(0x100U, 1280001U) == 1U);
    }
    else
    {
        fixture.KnockOutTarget();
        REQUIRE(fixture.runtime.OfferRaise(0x200U, 0x100U, false));
    }
    const auto variation = warp ? fixture.Target().pendingWarpOffer->variation : fixture.Target().pendingRaiseOffer->variation;
    const auto result    = fixture.runtime.ResolveConfirmationOffer(0x200U, warp, variation, answer);
    CHECK(result.error == bahamut::map::MapRuntimeError::None);
    CHECK(result.backendSends.empty());
    CHECK((warp ? fixture.Target().pendingWarpOffer : fixture.Target().pendingRaiseOffer));
    CHECK(fixture.Target().IsKO() == !warp);
}

TEST_CASE("Party warp replaces destinations and accepts once without recipient cost", "[map][confirm][warp][raise]")
{
    ConfirmationFixture fixture;
    REQUIRE(fixture.runtime.OfferPartyTeleport(0x100U, 1280001U) == 1U);
    const auto old = fixture.Target().pendingWarpOffer->variation;
    REQUIRE(fixture.runtime.OfferPartyTeleport(0x100U, 1280002U) == 1U);
    const auto current = fixture.Target().pendingWarpOffer->variation;
    const auto anima   = fixture.Target().character->anima;
    CHECK(fixture.runtime.ResolveConfirmationOffer(0x200U, true, old, 1U).backendSends.empty());
    REQUIRE(fixture.Target().pendingWarpOffer);
    const auto accepted = fixture.runtime.ResolveConfirmationOffer(0x200U, true, current, 1U);
    REQUIRE(accepted.error == bahamut::map::MapRuntimeError::None);
    REQUIRE(accepted.backendSends.size() == 1U);
    const auto* transfer = std::get_if<bahamut::ipc::WorldRequestZoneChange>(&accepted.backendSends.front());
    REQUIRE(transfer);
    CHECK(transfer->sessionId == 0x200U);
    CHECK(transfer->destination.destinationZoneId == 24002U);
    CHECK(transfer->destination.destinationX == 19.0F);
    CHECK(fixture.Target().character->anima == anima);
    CHECK_FALSE(fixture.Target().pendingWarpOffer);
    CHECK(fixture.runtime.ResolveConfirmationOffer(0x200U, true, current, 1U).backendSends.empty());
}

TEST_CASE("Party warp survives the sender leaving the runtime and accepts", "[map][confirm][warp][raise]")
{
    ConfirmationFixture fixture;
    REQUIRE(fixture.runtime.OfferPartyTeleport(0x100U, 1280001U) == 1U);
    const auto variation = fixture.Target().pendingWarpOffer->variation;
    const auto anima     = fixture.Target().character->anima;
    static_cast<void>(fixture.runtime.DrainPendingSessionSends(0x200U));
    REQUIRE(fixture.runtime.Sessions().ApplySessionEnd({ 0x100U }).Succeeded());
    REQUIRE(fixture.runtime.Sessions().GetSession(0x100U) == nullptr);
    REQUIRE(fixture.runtime.TickBattleCommandsAt(0x200U, 1000U).Succeeded());
    REQUIRE(fixture.Target().pendingWarpOffer);
    CHECK(fixture.runtime.DrainPendingSessionSends(0x200U).empty());
    const auto accepted = fixture.runtime.ResolveConfirmationOffer(0x200U, true, variation, 1U);
    REQUIRE(accepted.error == bahamut::map::MapRuntimeError::None);
    REQUIRE(accepted.backendSends.size() == 1U);
    const auto* transfer = std::get_if<bahamut::ipc::WorldRequestZoneChange>(&accepted.backendSends.front());
    REQUIRE(transfer);
    CHECK(transfer->sessionId == 0x200U);
    CHECK(transfer->destination.destinationZoneId == 24002U);
    CHECK(transfer->destination.destinationX == 9.0F);
    CHECK(fixture.Target().character->anima == anima);
    CHECK_FALSE(fixture.Target().pendingWarpOffer);
}

TEST_CASE("Party warp refuses recipients in private or content areas", "[map][confirm][warp][raise]")
{
    const std::string_view area = GENERATE("private", "content");
    ConfirmationFixture    fixture;
    for (const auto id : { 0x100U, 0x200U })
    {
        auto& character = *fixture.runtime.Sessions().GetSession(id)->character;
        if (area == "private")
        {
            character.currentPrivateArea     = "GuildleveArea";
            character.currentPrivateAreaType = 2U;
        }
        else
        {
            character.currentContentInstanceId = 1U;
        }
    }
    static_cast<void>(fixture.runtime.DrainPendingSessionSends(0x200U));
    using namespace bahamut::test::map_lua_runtime;
    const auto start = BuildEventStartPacket(0x100U, 0x100U, bahamut::map::kStaticActorIdBase | 24220U, 0x30400000U, 0U, 0U, "commandContent", LuaNumberTail({ 0 }));
    REQUIRE(start);
    REQUIRE(ProcessClientSubPacket(fixture.runtime, *start).Succeeded());
    bahamut::map::MapRuntimeResult traveled;
    for (const std::int32_t choice : { 1, 1, 1 })
    {
        const auto update = BuildEventUpdatePacket(0x100U, 0x100U, 0x30400000U, 0U, 0U, 0U, LuaNumberTail({ choice }));
        REQUIRE(update);
        traveled = ProcessClientSubPacket(fixture.runtime, *update);
        REQUIRE(traveled.Succeeded());
    }
    REQUIRE(traveled.backendSends.size() == 1U);
    const auto* transfer = std::get_if<bahamut::ipc::WorldRequestZoneChange>(&traveled.backendSends.front());
    REQUIRE(transfer);
    CHECK(transfer->sessionId == 0x100U);
    CHECK_FALSE(fixture.Target().pendingWarpOffer);
    CHECK(fixture.runtime.DrainPendingSessionSends(0x200U).empty());
    CHECK(fixture.Target().character->currentPrivateArea.has_value() == (area == "private"));
    CHECK(fixture.Target().character->currentContentInstanceId == (area == "content" ? 1U : 0U));
}

TEST_CASE("Aetheryte gate travel publishes no party warp offer", "[map][confirm][warp][raise]")
{
    using namespace bahamut::map;
    using namespace bahamut::test::map_lua_runtime;

    class GateTravelRuntime final : public IMapLuaRuntime
    {
    public:
        MapLuaRuntimeStatus CallPlayerHook(MapLuaHookKind, MapSession&, std::uint32_t, std::string_view) override
        {
            return {};
        }

        MapLuaRuntimeStatus CallEventStartedHook(MapSession& session, std::uint32_t zoneId, std::string_view zoneName) override
        {
            auto status     = IMapLuaRuntime::CallEventStartedHook(session, zoneId, zoneName);
            status.executed = true;
            MapLuaRuntimeAction action;
            action.kind              = MapLuaRuntimeActionKind::WorldManagerWarpToAetheryte;
            action.actorId           = session.ActorId();
            action.aetheryteId       = 1280002U;
            action.sourceAetheryteId = 1280007U;
            status.runtimeActions.push_back(action);
            return status;
        }
    } lua;

    ConfirmationFixture fixture(&lua);
    fixture.runtime.Sessions().GetSession(0x100U)->character->unlockedAetherytes.push_back(1280007U);
    static_cast<void>(fixture.runtime.DrainPendingSessionSends(0x200U));
    const auto start = BuildEventStartPacket(0x100U, 0x100U, kStaticActorIdBase | 24220U, 0x30400000U, 0U, 0U, "commandContent", LuaNumberTail({ 0 }));
    REQUIRE(start);
    const auto result = ProcessClientSubPacket(fixture.runtime, *start);
    REQUIRE(result.Succeeded());
    REQUIRE(result.backendSends.size() == 1U);
    const auto* transfer = std::get_if<bahamut::ipc::WorldRequestZoneChange>(&result.backendSends.front());
    REQUIRE(transfer);
    CHECK(transfer->sessionId == 0x100U);
    CHECK(transfer->destination.destinationZoneId == 24002U);
    CHECK(transfer->destination.destinationX == 19.0F);
    CHECK_FALSE(fixture.Target().pendingWarpOffer);
    CHECK(fixture.runtime.DrainPendingSessionSends(0x200U).empty());
}

TEST_CASE("Confirmation offers persist without a deadline and clear when invalid", "[map][confirm][raise]")
{
    const bool             warp         = GENERATE(false, true);
    const std::string_view invalidation = GENERATE("senderGone", "senderReused", "zoned", "life", "party");
    if ((!warp && invalidation == "party") ||
        (warp && (invalidation == "senderGone" || invalidation == "senderReused")))
    {
        return;
    }
    ConfirmationFixture fixture;
    if (warp)
    {
        REQUIRE(fixture.runtime.OfferPartyTeleport(0x100U, 1280001U) == 1U);
    }
    else
    {
        fixture.KnockOutTarget();
        REQUIRE(fixture.runtime.OfferRaise(0x200U, 0x100U, false));
    }
    REQUIRE(bahamut::map::kConfirmationOfferTimeoutMillis == 0U);
    REQUIRE(fixture.runtime.TickBattleCommandsAt(0x200U, UINT64_MAX / 2U).Succeeded());
    REQUIRE((warp ? fixture.Target().pendingWarpOffer : fixture.Target().pendingRaiseOffer));
    if (invalidation == "senderGone")
    {
        REQUIRE(fixture.runtime.Sessions().ApplySessionEnd({ 0x100U }).Succeeded());
    }
    else if (invalidation == "senderReused")
    {
        ++fixture.runtime.Sessions().GetSession(0x100U)->registrationGeneration;
    }
    else if (invalidation == "zoned")
    {
        ++fixture.Target().zoneInArrivalCount;
    }
    else if (invalidation == "life")
    {
        fixture.Target().playerState = warp ? bahamut::map::PlayerLifeState::KO : bahamut::map::PlayerLifeState::Normal;
    }
    else
    {
        fixture.Target().currentParty->memberActorIds.push_back(0x300U);
    }
    REQUIRE(fixture.runtime.TickBattleCommandsAt(0x200U, 1000U).Succeeded());
    CHECK_FALSE(fixture.Target().pendingRaiseOffer);
    CHECK_FALSE(fixture.Target().pendingWarpOffer);
}

TEST_CASE("Real Lua confirmation commands consume the nine-slot answer tuple", "[map][confirm][lua][raise]")
{
    using namespace bahamut::test::map_lua_runtime;
    const bool          warp   = GENERATE(false, true);
    const std::uint32_t answer = GENERATE(1U, 2U);
    ConfirmationFixture fixture;
    if (warp)
    {
        REQUIRE(fixture.runtime.OfferPartyTeleport(0x100U, 1280001U) == 1U);
    }
    else
    {
        fixture.KnockOutTarget();
        REQUIRE(fixture.runtime.OfferRaise(0x200U, 0x100U, false));
    }
    const auto                variation = warp ? fixture.Target().pendingWarpOffer->variation : fixture.Target().pendingRaiseOffer->variation;
    std::vector<std::uint8_t> tail;
    AppendLuaNumber(tail, static_cast<std::int32_t>(variation));
    AppendLuaNumber(tail, static_cast<std::int32_t>(answer));
    for (unsigned index = 0U; index < 7U; ++index)
    {
        AppendLuaNil(tail);
    }
    AppendLuaEnd(tail);
    const auto start = BuildEventStartPacket(0x200U, 0x200U, bahamut::map::kStaticActorIdBase | (warp ? 24304U : 24306U), 0U, 0U, 0U, "commandRequest", tail);
    REQUIRE(start);
    const auto result = ProcessClientSubPacket(fixture.runtime, *start);
    REQUIRE(result.Succeeded());
    CHECK_FALSE(fixture.Target().pendingRaiseOffer);
    CHECK_FALSE(fixture.Target().pendingWarpOffer);
    if (warp)
    {
        CHECK(result.backendSends.empty() == (answer == 2U));
    }
    else
    {
        CHECK(fixture.Target().IsKO() == (answer == 2U));
    }
}

TEST_CASE("Real TeleportCommand publishes party offers after successful travel", "[map][confirm][lua][warp][raise]")
{
    using namespace bahamut::test::map_lua_runtime;
    const std::int32_t  answer = GENERATE(1, 2);
    ConfirmationFixture fixture;
    const auto          senderAnima    = fixture.runtime.Sessions().GetSession(0x100U)->character->anima;
    const auto          recipientAnima = fixture.Target().character->anima;
    const auto          start          = BuildEventStartPacket(0x100U, 0x100U, bahamut::map::kStaticActorIdBase | 24220U, 0x30400000U, 0U, 0U, "commandContent", LuaNumberTail({ 0 }));
    REQUIRE(start);
    REQUIRE(ProcessClientSubPacket(fixture.runtime, *start).Succeeded());
    for (const std::int32_t choice : { 1, 1, answer })
    {
        CHECK_FALSE(fixture.Target().pendingWarpOffer);
        const auto update = BuildEventUpdatePacket(0x100U, 0x100U, 0x30400000U, 0U, 0U, 0U, LuaNumberTail({ choice }));
        REQUIRE(update);
        REQUIRE(ProcessClientSubPacket(fixture.runtime, *update).Succeeded());
    }
    if (answer == 1)
    {
        REQUIRE(fixture.Target().pendingWarpOffer);
        CHECK(fixture.Target().pendingWarpOffer->place == 1280001U);
        CHECK(fixture.Target().pendingWarpOffer->senderName == "OfferSender");
        CHECK(fixture.runtime.Sessions().GetSession(0x100U)->character->anima <= senderAnima);
    }
    else
    {
        CHECK_FALSE(fixture.Target().pendingWarpOffer);
        CHECK(fixture.runtime.Sessions().GetSession(0x100U)->character->anima == senderAnima);
    }
    CHECK(fixture.Target().character->anima == recipientAnima);
}
