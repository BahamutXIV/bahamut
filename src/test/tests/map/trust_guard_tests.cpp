// Reward and persistence guards for trusts (client-less player sessions
// with no database rows). A trust counts in the party but earns and saves nothing.

#include "battle/experience_points.h"
#include "harness/character_interface_database.h"
#include "harness/require.h"
#include "inventory/item_persistence.h"
#include "map_runtime_tests_common.h"
#include "map_settings.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <utility>

namespace
{

using namespace bahamut::map;

constexpr std::uint32_t kGearItemId = 4030010U;

CharacterCore MakeGearedCharacter(const std::uint32_t id, const std::uint64_t serverItemId)
{
    auto character                = MakeCharacter();
    character.id                  = id;
    character.classLevels.thm     = 17U;
    character.classExperience.thm = 0U;
    character.restBonus           = 0U;
    CharacterInventoryItem item;
    item.serverItemId = serverItemId;
    item.itemId       = kGearItemId;
    item.quantity     = 1U;
    item.quality      = 1U;
    item.modifiers.emplace();
    item.modifiers->durability = 1000U;
    auto* normal               = FindCharacterItemPackage(character, kCharacterItemPackageNormal);
    REQUIRE(normal != nullptr);
    normal->items.push_back(item);
    character.activeEquipment.entries = { { 0U, item.serverItemId, item.itemId, normal->items.size() - 1U } };
    return character;
}

MapLuaItemEntry MakeGearCatalog()
{
    MapLuaItemEntry catalog;
    catalog.itemId         = kGearItemId;
    catalog.durability     = 2405U;
    catalog.equipmentLevel = 17;
    return catalog;
}

std::uint32_t SavedSpiritbind(const std::uint32_t characterId, const std::uint64_t serverItemId)
{
    const auto saved = LoadCharacterCore(characterId);
    REQUIRE(saved.Succeeded());
    const auto* normal = FindCharacterItemPackage(*saved.character, kCharacterItemPackageNormal);
    REQUIRE(normal != nullptr);
    for (const auto& item : normal->items)
    {
        if (item.serverItemId == serverItemId && item.modifiers.has_value())
        {
            return item.modifiers->spiritbind;
        }
    }
    FAIL("saved gear row is missing");
    return 0U;
}

// A leader (0x100) with a trust (0x200) beside it and a hostile mob in reach.
struct TrustClaimFixture
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface;
    ZoneRegistry                                              zones = MakeZoneRegistry();
    FakeMapLuaRuntime                                         lua;
    SeededMapRuntime                                          runtime;
    static constexpr std::uint32_t                            kMobId = 0x550U;

    explicit TrustClaimFixture(const std::uint32_t leaderSessionId = 0x100U)
    : dbInterface(MakeGearedCharacter(0x100U, 7100U))
    , runtime(zones, lua)
    {
        dbInterface.db.AddCharacter(MakeGearedCharacter(0x200U, 7101U));
        runtime.SetLevelGrowth(MakeTestLevelGrowth());
        PrimeLoggedInRuntime(runtime);
        REQUIRE(runtime.ProcessSessionBegin({ 0x200U, true }).Succeeded());
        MapSession* trust = runtime.Sessions().GetSession(0x200U);
        MapSession* human = runtime.Sessions().GetSession(0x100U);
        REQUIRE((human != nullptr && trust != nullptr));
        trust->isClientless              = true;
        trust->clientlessLeaderSessionId = leaderSessionId;
        trust->character->position       = human->character->position;
        static_cast<void>(runtime.ProcessDrainPendingSends(0x100U));

        auto& mob   = runtime.Mobs().GetOrCreate(kMobId);
        mob.actorId = kMobId;
        mob.classId = 2100509U;
        mob.level   = 17U;
        mob.hpMax = mob.hp = 50U;
        mob.position       = human->character->position;
        mob.zoneId         = human->zoneId;
        mob.isHostile      = false;
        mob.allegiance     = kEnemyTargetingAllegiance;
    }

    MobState& Mob()
    {
        return runtime.Mobs().GetOrCreate(kMobId);
    }
};

} // namespace

TEST_CASE("trust counts in the EXP share but earns, saves and wears nothing", "[map][trust][experience][database][trust-guard]")
{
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

    constexpr std::uint64_t                                   kHumanItem = 7100U;
    constexpr std::uint64_t                                   kTrustItem = 7101U;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(MakeGearedCharacter(0x100U, kHumanItem));
    dbInterface.db.AddCharacter(MakeGearedCharacter(0x200U, kTrustItem));
    auto              zones = MakeZoneRegistry();
    FakeMapLuaRuntime lua;
    lua.itemData = MakeGearCatalog();
    SeededMapRuntime runtime(zones, lua);
    runtime.SetLevelGrowth(MakeTestLevelGrowth());
    PrimeLoggedInRuntime(runtime);
    REQUIRE(runtime.ProcessSessionBegin({ 0x200U, true }).Succeeded());
    auto* human = runtime.Sessions().GetSession(0x100U);
    auto* trust = runtime.Sessions().GetSession(0x200U);
    REQUIRE((human != nullptr && trust != nullptr));
    trust->isClientless = true;
    const MapPartyState party{ 0x8000000100000001ULL, 0x100U, { 0x100U, 0x200U }, false, false };
    human->currentParty        = party;
    trust->currentParty        = party;
    trust->character->position = human->character->position;
    static_cast<void>(runtime.ProcessDrainPendingSends(0x100U));

    auto& mob   = runtime.Mobs().GetOrCreate(0x550U);
    mob.actorId = 0x550U;
    mob.classId = 2100509U;
    mob.level   = 17U;
    mob.hpMax = mob.hp = 50U;
    mob.position       = human->character->position;
    mob.zoneId         = human->zoneId;
    mob.isHostile      = false;
    mob.allegiance     = kEnemyTargetingAllegiance;

    const auto expWrites = dbInterface.db.callsMatching(kSaveCharacterClassExperienceSql).size();
    REQUIRE(runtime.DamageMob(0x550U, 0x100U, 50U).Succeeded());
    human = runtime.Sessions().GetSession(0x100U);
    trust = runtime.Sessions().GetSession(0x200U);
    REQUIRE((human != nullptr && trust != nullptr));

    // The divisor counts the trust, so the human's share is the two-member share.
    const auto shared = CalculateExperiencePoints({ 17U, 17U, 2U, 0U, 0U, {}, 0U, 0U }).total;
    const auto solo   = CalculateExperiencePoints({ 17U, 17U, 1U, 0U, 0U, {}, 0U, 0U }).total;
    REQUIRE(shared < solo);
    CHECK(human->character->classExperience.thm == shared);
    CHECK(trust->character->classExperience.thm == 0U);
    CHECK(dbInterface.db.callsMatching(kSaveCharacterClassExperienceSql).size() == expWrites + 1U);
    CHECK(SavedSpiritbind(0x100U, kHumanItem) > 0U);
    CHECK(SavedSpiritbind(0x200U, kTrustItem) == 0U);
}

TEST_CASE("trust recast stays in memory and writes no hotbar row", "[map][trust][database][trust-guard]")
{
    constexpr std::uint16_t kWhirlwindCommandId = 11001U;
    // One run per kind; the player run proves the hotbar write is reachable.
    const auto hotbarWrites = [&](const bool trust)
    {
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(MakeCharacter());
        auto                                                      zones = MakeZoneRegistry();
        SeededMapRuntime                                          runtime(zones);
        PrimeLoggedInRuntime(runtime);
        runtime.BattleCommands().Register(
            kWhirlwindCommandId,
            BattleCommandSpec{ BattleCommandType::WeaponSkill, "actions/weaponskills/whirlwind" });
        MapSession* caster = runtime.Sessions().GetSession(0x100U);
        REQUIRE(caster != nullptr);
        caster->isClientless              = trust;
        caster->character->hotbar.entries = { { 0U, kWhirlwindCommandId, 0U, 1U } };
        caster->character->actorState     = bahamut::protocol::map::kSetActorStateActive;
        caster->character->parameters.tp  = 1500U;
        MobState& target                  = runtime.Mobs().GetOrCreate(0x200U);
        target.actorId                    = 0x200U;
        target.classId                    = 2201407U;
        target.zoneId                     = caster->zoneId;
        target.isHostile                  = true;
        target.hpMax                      = 1000U;
        target.hp                         = 1000U;
        target.position                   = caster->character->position;
        REQUIRE(runtime.CastBattleCommand(0x100U, kWhirlwindCommandId, 0x200U, 0U).Succeeded());
        REQUIRE(runtime.TickBattleCommandsAt(0x100U, 1600U).Succeeded());
        CHECK(caster->character->hotbar.entries[0].recastTime > 0U);
        return dbInterface.db.callsMatching(kEquipCharacterHotbarSql).size();
    };
    CHECK(hotbarWrites(false) == 1U);
    CHECK(hotbarWrites(true) == 0U);
}

TEST_CASE("trust KO wears no gear and a Return leaves it KO in place", "[map][trust][database][trust-guard]")
{
    // One run per kind; the player run proves the KO wear write is reachable.
    const auto wearWrites = [&](const bool trust)
    {
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(MakeGearedCharacter(0x100U, 7100U));
        auto                                                      zones = MakeZoneRegistry();
        FakeMapLuaRuntime                                         lua;
        lua.itemData = MakeGearCatalog();
        SeededMapRuntime runtime(zones, lua);
        PrimeLoggedInRuntime(runtime);
        MapSession* session = runtime.Sessions().GetSession(0x100U);
        REQUIRE(session != nullptr);
        session->isClientless             = trust;
        session->character->parameters.hp = 1000U;
        REQUIRE(runtime.DamagePlayer(0x100U, 0x200U, 100000U, 1000U).Succeeded());
        REQUIRE(session->IsKO());
        if (trust)
        {
            REQUIRE(runtime.RevivePlayer(0x100U).Succeeded());
            CHECK(session->IsKO());
            CHECK_FALSE(session->returnRevivePending);
        }
        return dbInterface.db.callsMatching(kUpdateItemDurabilitySql).size();
    };
    CHECK(wearWrites(false) > 0U);
    CHECK(wearWrites(true) == 0U);
}

TEST_CASE("trust hit claims the mob for its leader", "[map][trust][claim][trust-guard]")
{
    TrustClaimFixture fixture;
    REQUIRE(fixture.runtime.DamageMob(TrustClaimFixture::kMobId, 0x200U, 1U).Succeeded());
    REQUIRE(fixture.Mob().claim.has_value());
    CHECK(fixture.Mob().claim->holderActorId == 0x100U);
}

TEST_CASE("trust hit with no leader on this Map claims nothing", "[map][trust][claim][trust-guard]")
{
    TrustClaimFixture fixture(0x999U);
    REQUIRE(fixture.runtime.DamageMob(TrustClaimFixture::kMobId, 0x200U, 1U).Succeeded());
    CHECK_FALSE(fixture.Mob().claim.has_value());
}

TEST_CASE("trust kill credits the leader once even before World lists the trust", "[map][trust][claim][experience][trust-guard]")
{
    TrustClaimFixture fixture;
    auto*             human = fixture.runtime.Sessions().GetSession(0x100U);
    REQUIRE(human != nullptr);
    human->currentParty = MapPartyState{ 0x8000000100000001ULL, 0x100U, { 0x100U }, false, false };
    REQUIRE(fixture.runtime.DamageMob(TrustClaimFixture::kMobId, 0x200U, 50U).Succeeded());
    human       = fixture.runtime.Sessions().GetSession(0x100U);
    auto* trust = fixture.runtime.Sessions().GetSession(0x200U);
    REQUIRE((human != nullptr && trust != nullptr));
    const auto solo = CalculateExperiencePoints({ 17U, 17U, 1U, 0U, 0U, {}, 0U, 0U }).total;
    CHECK(human->character->classExperience.thm == solo);
    CHECK(trust->character->classExperience.thm == 0U);
}

TEST_CASE("Lua actions aimed at a trust are refused and write nothing", "[map][trust][database][trust-guard]")
{
    TrustClaimFixture fixture;
    auto&             db = fixture.dbInterface.db;
    db.onUpdate(std::string(kSaveGmBadgeSql), 1);
    const auto run = [&](const MapLuaRuntimeActionKind kind, const std::uint32_t targetId)
    {
        MapLuaRuntimeAction action;
        action.kind                     = kind;
        action.actorId                  = targetId;
        action.grandCompanyId           = 2U;
        action.grandCompanyRank         = 11U;
        fixture.lua.eventRuntimeActions = { action };
        const auto packet               = BuildEventStartPacket(0x100, 0x100, kEventOwnerActorId, 0x400, 0x500, 2, "moderate", { 0x0F });
        REQUIRE(packet.has_value());
        return ProcessClientPacket(fixture.runtime, *packet);
    };
    const MapSession* trust = fixture.runtime.Sessions().GetSession(0x200U);
    REQUIRE(trust != nullptr);

    // The same action on the real player is reachable and writes, so the refusals below mean something.
    REQUIRE(run(MapLuaRuntimeActionKind::WorldManagerToggleGmBadge, 0x100U).Succeeded());
    CHECK(db.callsMatching(kSaveGmBadgeSql).size() == 1U);

    const std::size_t badgeWrites = db.callsMatching(kSaveGmBadgeSql).size();
    CHECK_FALSE(run(MapLuaRuntimeActionKind::WorldManagerToggleGmBadge, 0x200U).Succeeded());
    CHECK(db.callsMatching(kSaveGmBadgeSql).size() == badgeWrites);
    CHECK_FALSE(trust->character->gmBadge);

    CHECK_FALSE(run(MapLuaRuntimeActionKind::WorldManagerJailPlayer, 0x200U).Succeeded());
    CHECK(db.callsMatching(kSaveCharacterJailSql).empty());
    CHECK_FALSE(trust->character->jailOrigin.has_value());

    CHECK_FALSE(run(MapLuaRuntimeActionKind::WorldManagerPardonPlayer, 0x200U).Succeeded());
    CHECK(db.callsMatching(kDeleteCharacterJailSql).empty());

    // The grand company writes persist for the session the action names, so a trust target is refused.
    CHECK_FALSE(run(MapLuaRuntimeActionKind::PlayerSetGrandCompany, 0x200U).Succeeded());
    CHECK_FALSE(run(MapLuaRuntimeActionKind::PlayerInductGrandCompanyRecruit, 0x200U).Succeeded());
    CHECK(db.callsMatching(kSaveGrandCompanySql).empty());
    CHECK(trust->character->gcCurrent == 0U);
}
