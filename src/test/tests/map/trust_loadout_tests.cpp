// Trust loadout (class, job, level, gear, appearance), template lookup by name,
// the Lua appliers and the two hooks that drive them. Nothing here may write the database.

#include "actor/character_persistence.h"
#include "harness/character_interface_database.h"
#include "harness/require.h"
#include "harness/starter_actions.h"
#include "map_runtime_tests_common.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace
{

using namespace bahamut;
using namespace bahamut::map;

constexpr std::uint32_t kLeaderId      = 0x100;
constexpr std::uint32_t kPeerId        = 0x200;
constexpr std::uint32_t kTemplateId    = 0x300;
constexpr std::uint64_t kStartMillis   = 100000;
constexpr std::uint64_t kAppearDelay   = 5000;
constexpr const char*   kTemplateName  = "Template Trust";
constexpr const char*   kTemplateOwner = "trust_personas";

constexpr std::uint32_t kBow     = 4070001U;
constexpr std::uint32_t kArrow   = 3920004U;
constexpr std::uint32_t kHelm    = 3100100U;
constexpr std::uint32_t kStaff   = 4080001U;
constexpr std::uint32_t kMissing = 9999999U;

MapLuaItemEntry MakeItem(
    const std::uint32_t itemId,
    const std::int32_t  equipPoint,
    const std::int32_t  mainSkill,
    const std::uint32_t durability,
    const std::uint32_t graphicWeaponId,
    const std::uint32_t graphicEquipmentId)
{
    MapLuaItemEntry item;
    item.itemId             = itemId;
    item.isEquipment        = true;
    item.equipPoint         = equipPoint;
    item.mainSkill          = mainSkill;
    item.durability         = durability;
    item.graphicWeaponId    = graphicWeaponId;
    item.graphicEquipmentId = graphicEquipmentId;
    item.compatibility      = 1;
    item.maxStack           = 1;
    return item;
}

TrustLoadout MakeLoadout(const ClassId classId, const ClassId jobId, const std::uint8_t level, std::vector<std::uint32_t> gear = {})
{
    TrustLoadout loadout;
    loadout.classId     = ClassIdValue<std::uint8_t>(classId);
    loadout.jobId       = ClassIdValue<std::uint8_t>(jobId);
    loadout.level       = level;
    loadout.gearItemIds = std::move(gear);
    return loadout;
}

TrustLoadout MakeBardLoadout(const std::uint8_t level = 30)
{
    // The staff is for another class and the last id is not in the catalog; both are skipped.
    return MakeLoadout(ClassId::Arc, ClassId::Brd, level, { kBow, kArrow, kHelm, kStaff, kMissing });
}

std::size_t WriteCount(const bahamut::tests::harness::CharacterInterfaceDatabase& db)
{
    return static_cast<std::size_t>(std::count_if(
        db.calls().begin(),
        db.calls().end(),
        [](const auto& call)
        {
            const std::string& query = call.query;
            return query.rfind("INSERT", 0) == 0 || query.rfind("UPDATE", 0) == 0 || query.rfind("DELETE", 0) == 0 ||
                   query.rfind("REPLACE", 0) == 0;
        }));
}

// A leader and a bystander, both through ZoneInComplete, plus an unlogged template row, with a
// small item catalog behind the Lua runtime. The visibility clock is driven by the test.
struct LoadoutWorld
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface{ MakeCharacter() };
    ZoneRegistry                                              zones = MakeZoneRegistry();
    FakeMapLuaRuntime                                         lua;
    SeededMapRuntime                                          runtime;
    std::uint64_t                                             clock = kStartMillis;

    LoadoutWorld()
    : runtime(zones, lua)
    {
        CharacterCore row = dbInterface.db.character();
        row.id            = kTemplateId;
        row.name          = kTemplateName;
        dbInterface.db.AddCharacter(std::move(row));

        lua.itemDataEntries = {
            MakeItem(kBow, 37, 7, 3000U, 9U, 0U),
            MakeItem(kArrow, 6, 7, 0U, 221U, 0U),
            MakeItem(kHelm, 9, 0, 1500U, 0U, 5U),
            MakeItem(kStaff, 37, 22, 3000U, 8U, 0U),
        };
        runtime.SetSeamlessPeerRetentionClock([this]()
                                              {
                                                  return clock;
                                              });
    }

    void Establish()
    {
        PrimeLoggedInRuntime(runtime);
        PrimeSecondSession(dbInterface.db, runtime, kPeerId);
        REQUIRE(EstablishPeerVisibilityPair(runtime, kLeaderId, kPeerId));
    }

    std::uint32_t Spawn(const TrustLoadout* loadout = nullptr, const std::uint32_t leaderId = kLeaderId)
    {
        const std::optional<std::uint32_t> trustId = runtime.SpawnTrust(leaderId, kTemplateId, clock, loadout);
        REQUIRE(trustId.has_value());
        return *trustId;
    }

    void TickAt(const std::uint64_t elapsedMillis)
    {
        clock = kStartMillis + elapsedMillis;
        runtime.TickTrusts(clock);
    }

    [[nodiscard]] bool Knows(const std::uint32_t viewerId, const std::uint32_t actorId) const
    {
        const MapSession* viewer = runtime.Sessions().GetSession(viewerId);
        return viewer != nullptr &&
               std::find(viewer->knownPlayerActorIds.begin(), viewer->knownPlayerActorIds.end(), actorId) !=
                   viewer->knownPlayerActorIds.end();
    }

    [[nodiscard]] std::vector<bahamut::protocol::SubPacket> Drain(const std::uint32_t sessionId)
    {
        return runtime.ProcessDrainPendingSends(sessionId).clientSends;
    }

    [[nodiscard]] const MapSession& Trust(const std::uint32_t trustId) const
    {
        const MapSession* trust = runtime.Sessions().GetSession(trustId);
        REQUIRE(trust != nullptr);
        return *trust;
    }

    // Runs the actions as the leader's class-level hook: the first poll records, the second
    // sees the level change and applies them.
    void FireActionsAsLeader(std::vector<MapLuaRuntimeAction> actions, const std::uint64_t elapsedMillis)
    {
        TickAt(elapsedMillis);
        lua.runtimeActionHook = MapLuaHookKind::OnClassLevelChanged;
        lua.runtimeActions    = std::move(actions);
        MapSession* leader    = runtime.Sessions().GetSession(kLeaderId);
        REQUIRE(leader != nullptr);
        ++leader->character->parameters.mainSkillLevel;
        TickAt(elapsedMillis + 1U);
    }

    [[nodiscard]] std::size_t HookCalls(const MapLuaHookKind hook, const std::uint32_t sessionId) const
    {
        return static_cast<std::size_t>(std::count_if(
            lua.calls.begin(),
            lua.calls.end(),
            [&](const LuaHookCall& call)
            {
                return call.hook == hook && call.sessionId == sessionId;
            }));
    }
};

MapLuaRuntimeAction MakeLoadoutAction(const MapLuaRuntimeActionKind kind, const TrustLoadout& loadout)
{
    MapLuaRuntimeAction action;
    action.kind             = kind;
    action.actorId          = kLeaderId;
    action.trustClassId     = loadout.classId;
    action.trustJobId       = loadout.jobId;
    action.trustLevel       = loadout.level;
    action.trustGearItemIds = loadout.gearItemIds;
    return action;
}

} // namespace

TEST_CASE("Trust spawn applies its loadout before any viewer can see the trust", "[map][trust][trust-loadout]")
{
    LoadoutWorld world;
    world.Establish();
    world.runtime.Commands().availabilityIndex.Add(ClassId::Brd, 20, 27227);
    world.runtime.Commands().availabilityIndex.Add(ClassId::Brd, 45, 27237);

    // The leader zoned in long ago, so the first visibility refresh inside the spawn already shows the trust.
    world.clock                    = kStartMillis + kAppearDelay;
    const TrustLoadout   loadout   = MakeBardLoadout();
    const std::uint32_t  trustId   = world.Spawn(&loadout);
    const CharacterCore& character = *world.Trust(trustId).character;

    CHECK(character.parameters.mainSkill == ClassId::Arc);
    CHECK(character.parameters.mainSkillLevel == 30U);
    CHECK(character.currentJob == ClassId::Brd);
    CHECK(character.classLevels.arc == 30U);
    CHECK(character.classLevels.thm == 0U);
    CHECK(character.attributeAllocation.strength == 0U);
    CHECK(character.parameters.hpMax > 0U);
    CHECK(character.parameters.hp == character.parameters.hpMax);

    // The job actions available at the level, and none above it.
    CHECK(std::ranges::find(character.acquiredCommands, 27227U) != character.acquiredCommands.end());
    CHECK(std::ranges::find(character.acquiredCommands, 27237U) == character.acquiredCommands.end());

    // Bow, arrow and helm are worn; the staff (other class) and the unknown id are skipped.
    REQUIRE(character.activeEquipment.entries.size() == 3U);
    CHECK(character.activeEquipment.classId == ClassId::Arc);
    std::set<std::uint64_t> serverItemIds;
    for (const CharacterEquipmentEntry& entry : character.activeEquipment.entries)
    {
        CHECK(entry.serverItemId != 0U);
        CHECK(entry.itemId != 0U);
        serverItemIds.insert(entry.serverItemId);
    }
    CHECK(serverItemIds.size() == 3U);
    const std::vector<std::uint16_t> slots = { character.activeEquipment.entries[0].equipSlot,
                                               character.activeEquipment.entries[1].equipSlot,
                                               character.activeEquipment.entries[2].equipSlot };
    CHECK(slots == std::vector<std::uint16_t>{ 0U, 5U, 8U });
    const CharacterItemPackage* normal = FindCharacterItemPackage(character, kCharacterItemPackageNormal);
    REQUIRE(normal != nullptr);
    REQUIRE(normal->items.size() == 3U);
    for (const CharacterInventoryItem& item : normal->items)
    {
        REQUIRE(item.modifiers.has_value());
        CHECK(item.quantity == 1U);
        CHECK(item.quality == 1U);
        const auto catalog = world.lua.FindItemData(item.itemId);
        REQUIRE(catalog.has_value());
        CHECK(item.modifiers->durability == catalog->durability);
    }

    CHECK(character.appearance.GetId(CharacterAppearanceSlot::MainHand) != 0U);
    CHECK(character.appearance.GetId(CharacterAppearanceSlot::Pack) != 0U);
    CHECK(character.appearance.GetId(CharacterAppearanceSlot::HeadGear) != 0U);

    // The first spawn packet already carries the job.
    CHECK(world.Knows(kLeaderId, trustId));
    CHECK(ContainsOpcodeFromSource(world.Drain(kLeaderId), bahamut::protocol::MapServerOpcode::SetCurrentJob, trustId));
}

TEST_CASE("Trust spawn with an unusable loadout leaves no trust behind", "[map][trust][trust-loadout]")
{
    LoadoutWorld world;
    world.Establish();

    const TrustLoadout tooHigh = MakeLoadout(ClassId::Arc, kNoClassId, 51);
    CHECK_FALSE(world.runtime.SpawnTrust(kLeaderId, kTemplateId, world.clock, &tooHigh).has_value());
    const TrustLoadout wrongJob = MakeLoadout(ClassId::Arc, ClassId::Pld, 30);
    CHECK_FALSE(world.runtime.SpawnTrust(kLeaderId, kTemplateId, world.clock, &wrongJob).has_value());
    const TrustLoadout noClass = MakeLoadout(static_cast<ClassId>(0), kNoClassId, 10);
    CHECK_FALSE(world.runtime.SpawnTrust(kLeaderId, kTemplateId, world.clock, &noClass).has_value());
    CHECK(world.runtime.TrustsOf(kLeaderId).empty());
}

TEST_CASE("Setting the loadout of a visible trust tells the viewers and writes nothing", "[map][trust][trust-loadout]")
{
    LoadoutWorld world;
    world.Establish();
    const std::uint32_t trustId = world.Spawn();
    world.TickAt(kAppearDelay);
    REQUIRE(world.Knows(kLeaderId, trustId));
    REQUIRE(world.Knows(kPeerId, trustId));
    static_cast<void>(world.Drain(kLeaderId));
    static_cast<void>(world.Drain(kPeerId));

    const std::size_t  writes  = WriteCount(world.dbInterface.db);
    const TrustLoadout loadout = MakeLoadout(ClassId::Arc, ClassId::Brd, 30, { kBow, kArrow, kHelm });
    REQUIRE(world.runtime.SetTrustLoadout(trustId, loadout, world.clock));

    const CharacterCore& character = *world.Trust(trustId).character;
    CHECK(character.parameters.mainSkill == ClassId::Arc);
    CHECK(character.currentJob == ClassId::Brd);
    CHECK(character.parameters.mainSkillLevel == 30U);
    CHECK(character.parameters.hp == character.parameters.hpMax);

    for (const std::uint32_t viewerId : { kLeaderId, kPeerId })
    {
        const auto sends = world.Drain(viewerId);
        CHECK(ContainsOpcodeFromSource(sends, bahamut::protocol::MapServerOpcode::SetCurrentJob, trustId));
        CHECK(ContainsOpcodeFromSource(sends, bahamut::protocol::MapServerOpcode::SetActorAppearance, trustId));
        CHECK(ContainsOpcodeFromSource(sends, bahamut::protocol::MapServerOpcode::SetActorProperty, trustId));
        CHECK(FindSetActorAppearanceSlotFromSource(sends, trustId, static_cast<std::size_t>(CharacterAppearanceSlot::MainHand)).value_or(0U) != 0U);
    }
    // A trust has no client, so nothing queues for it.
    CHECK_FALSE(world.runtime.HasPendingSessionSends(trustId));
    CHECK(WriteCount(world.dbInterface.db) == writes);

    // Clearing the job falls back to the class.
    REQUIRE(world.runtime.SetTrustLoadout(trustId, MakeLoadout(ClassId::Arc, kNoClassId, 20), world.clock));
    CHECK(world.Trust(trustId).character->currentJob == kNoClassId);
    CHECK(world.Trust(trustId).character->activeEquipment.entries.empty());
    CHECK(WriteCount(world.dbInterface.db) == writes);
}

TEST_CASE("Setting the loadout of a trust nobody sees yet sends nothing", "[map][trust][trust-loadout]")
{
    LoadoutWorld world;
    world.Establish();
    const std::uint32_t trustId = world.Spawn();
    REQUIRE_FALSE(world.Knows(kLeaderId, trustId));
    static_cast<void>(world.Drain(kLeaderId));
    static_cast<void>(world.Drain(kPeerId));

    REQUIRE(world.runtime.SetTrustLoadout(trustId, MakeBardLoadout(), world.clock));
    for (const std::uint32_t viewerId : { kLeaderId, kPeerId })
    {
        const auto sends = world.Drain(viewerId);
        CHECK_FALSE(ContainsOpcodeFromSource(sends, bahamut::protocol::MapServerOpcode::SetCurrentJob, trustId));
        CHECK_FALSE(ContainsOpcodeFromSource(sends, bahamut::protocol::MapServerOpcode::SetActorAppearance, trustId));
    }
}

TEST_CASE("Trust HP refills on a class change and keeps its fraction on a level change", "[map][trust][trust-loadout]")
{
    LoadoutWorld world;
    world.Establish();
    const TrustLoadout  archer  = MakeLoadout(ClassId::Arc, kNoClassId, 20);
    const std::uint32_t trustId = world.Spawn(&archer);
    MapSession*         trust   = world.runtime.Sessions().GetSession(trustId);
    REQUIRE(trust != nullptr);

    trust->character->parameters.hp = static_cast<std::uint16_t>(trust->character->parameters.hpMax / 2U);
    const std::uint16_t lowHp       = trust->character->parameters.hp;
    REQUIRE(lowHp > 0U);
    REQUIRE(world.runtime.SetTrustLoadout(trustId, MakeLoadout(ClassId::Arc, kNoClassId, 40), world.clock));
    CHECK(trust->character->parameters.hpMax > lowHp);
    CHECK(trust->character->parameters.hp > 0U);
    CHECK(trust->character->parameters.hp < trust->character->parameters.hpMax);

    REQUIRE(world.runtime.SetTrustLoadout(trustId, MakeLoadout(ClassId::Cnj, kNoClassId, 40), world.clock));
    CHECK(trust->character->parameters.hp == trust->character->parameters.hpMax);
    CHECK(trust->character->parameters.mp == trust->character->parameters.mpMax);
}

TEST_CASE("Trust HP keeps its fraction when a level change only adds the job and refills on a job change alone", "[map][trust][trust-loadout]")
{
    LoadoutWorld world;
    world.Establish();
    const TrustLoadout  archer  = MakeLoadout(ClassId::Arc, kNoClassId, 29);
    const std::uint32_t trustId = world.Spawn(&archer);
    MapSession*         trust   = world.runtime.Sessions().GetSession(trustId);
    REQUIRE(trust != nullptr);

    trust->character->parameters.hp = static_cast<std::uint16_t>(trust->character->parameters.hpMax / 2U);
    REQUIRE(trust->character->parameters.hp > 0U);
    // Level 30 makes the job appear; the class and the trust's condition stay as they were.
    REQUIRE(world.runtime.SetTrustLoadout(trustId, MakeLoadout(ClassId::Arc, ClassId::Brd, 30), world.clock));
    CHECK(trust->character->parameters.hp > 0U);
    CHECK(trust->character->parameters.hp < trust->character->parameters.hpMax);

    // The same level without the job is an explicit job change.
    REQUIRE(world.runtime.SetTrustLoadout(trustId, MakeLoadout(ClassId::Arc, kNoClassId, 30), world.clock));
    CHECK(trust->character->parameters.hp == trust->character->parameters.hpMax);
}

TEST_CASE("Trust loadout is refused for a real player or an unusable loadout and changes nothing", "[map][trust][trust-loadout]")
{
    LoadoutWorld world;
    world.Establish();
    const TrustLoadout  archer  = MakeLoadout(ClassId::Arc, kNoClassId, 20, { kBow });
    const std::uint32_t trustId = world.Spawn(&archer);

    CHECK_FALSE(world.runtime.SetTrustLoadout(kLeaderId, archer, world.clock));
    CHECK_FALSE(world.runtime.SetTrustLoadout(0x7777U, archer, world.clock));
    CHECK_FALSE(world.runtime.SetTrustLoadout(trustId, MakeLoadout(ClassId::Arc, kNoClassId, 51), world.clock));
    CHECK_FALSE(world.runtime.SetTrustLoadout(trustId, MakeLoadout(ClassId::Arc, kNoClassId, 0), world.clock));
    CHECK_FALSE(world.runtime.SetTrustLoadout(trustId, MakeLoadout(ClassId::Arc, ClassId::Pld, 20), world.clock));
    TrustLoadout crowded = archer;
    crowded.gearItemIds.assign(25U, kBow);
    CHECK_FALSE(world.runtime.SetTrustLoadout(trustId, crowded, world.clock));

    const CharacterCore& character = *world.Trust(trustId).character;
    CHECK(character.parameters.mainSkillLevel == 20U);
    CHECK(character.activeEquipment.entries.size() == 1U);
}

TEST_CASE("Trust template is found by account and character name", "[map][trust][trust-loadout]")
{
    LoadoutWorld world;
    world.dbInterface.db.onSelect(
        std::string(kFindCharacterIdByAccountAndNameSql),
        { "id" },
        { bahamut::db::testing::Row{ static_cast<std::int64_t>(kTemplateId) } });

    CHECK(world.runtime.FindTrustTemplate(kTemplateOwner, kTemplateName) == kTemplateId);
    CHECK(world.runtime.FindTrustTemplate(kTemplateOwner, kTemplateName) == kTemplateId);
    CHECK_FALSE(world.runtime.FindTrustTemplate("", kTemplateName).has_value());
    CHECK_FALSE(world.runtime.FindTrustTemplate(kTemplateOwner, "").has_value());
}

TEST_CASE("Trust template lookup finds nothing for an unknown account", "[map][trust][trust-loadout]")
{
    LoadoutWorld world;
    CHECK_FALSE(world.runtime.FindTrustTemplate("no_such_account_for_trusts", "Nobody").has_value());
}

TEST_CASE("Lua spawn, loadout and despawn actions act on the leader's own trusts only", "[map][trust][trust-loadout]")
{
    LoadoutWorld world;
    world.Establish();
    world.dbInterface.db.onSelect(
        std::string(kFindCharacterIdByAccountAndNameSql),
        { "id" },
        { bahamut::db::testing::Row{ static_cast<std::int64_t>(kTemplateId) } });
    const TrustLoadout archer = MakeLoadout(ClassId::Arc, kNoClassId, 20, { kBow, kArrow });
    world.TickAt(0U);

    // A trust of the other player, which the leader may not touch.
    const std::uint32_t foreignTrust = world.Spawn(&archer, kPeerId);

    MapLuaRuntimeAction spawn  = MakeLoadoutAction(MapLuaRuntimeActionKind::PlayerSpawnTrust, archer);
    spawn.trustTemplateAccount = kTemplateOwner;
    spawn.trustTemplateName    = kTemplateName;
    world.FireActionsAsLeader({ spawn }, 10U);
    const std::vector<std::uint32_t> trusts = world.runtime.TrustsOf(kLeaderId);
    REQUIRE(trusts.size() == 1U);
    const CharacterCore& character = *world.Trust(trusts.front()).character;
    CHECK(character.name == kTemplateName);
    CHECK(character.parameters.mainSkill == ClassId::Arc);
    CHECK(character.parameters.mainSkillLevel == 20U);
    CHECK(character.activeEquipment.entries.size() == 2U);

    // An unknown persona spawns nothing.
    MapLuaRuntimeAction unknown  = spawn;
    unknown.trustTemplateAccount = "";
    world.FireActionsAsLeader({ unknown }, 20U);
    CHECK(world.runtime.TrustsOf(kLeaderId).size() == 1U);

    const TrustLoadout healer = MakeLoadout(ClassId::Cnj, ClassId::Whm, 30);
    world.FireActionsAsLeader({ MakeLoadoutAction(MapLuaRuntimeActionKind::PlayerSetTrustLoadout, healer) }, 30U);
    CHECK(world.Trust(trusts.front()).character->parameters.mainSkill == ClassId::Arc);

    MapLuaRuntimeAction own = MakeLoadoutAction(MapLuaRuntimeActionKind::PlayerSetTrustLoadout, healer);
    own.trustActorId        = trusts.front();
    world.FireActionsAsLeader({ own }, 40U);
    CHECK(world.Trust(trusts.front()).character->parameters.mainSkill == ClassId::Cnj);
    CHECK(world.Trust(trusts.front()).character->currentJob == ClassId::Whm);

    MapLuaRuntimeAction other = MakeLoadoutAction(MapLuaRuntimeActionKind::PlayerSetTrustLoadout, healer);
    other.trustActorId        = foreignTrust;
    world.FireActionsAsLeader({ other }, 50U);
    CHECK(world.Trust(foreignTrust).character->parameters.mainSkill == ClassId::Arc);

    MapLuaRuntimeAction despawnForeign;
    despawnForeign.kind         = MapLuaRuntimeActionKind::PlayerDespawnTrust;
    despawnForeign.actorId      = kLeaderId;
    despawnForeign.trustActorId = foreignTrust;
    world.FireActionsAsLeader({ despawnForeign }, 60U);
    CHECK(world.runtime.Sessions().GetSession(foreignTrust) != nullptr);

    MapLuaRuntimeAction despawnOwn = despawnForeign;
    despawnOwn.trustActorId        = trusts.front();
    world.FireActionsAsLeader({ despawnOwn }, 70U);
    CHECK(world.runtime.Sessions().GetSession(trusts.front()) == nullptr);
    CHECK(world.runtime.TrustsOf(kLeaderId).empty());
    CHECK(world.runtime.Sessions().GetSession(foreignTrust) != nullptr);
}

TEST_CASE("The zone-in complete hook fires once per arrival", "[map][trust][trust-loadout][hook]")
{
    LoadoutWorld world;
    world.Establish();
    CHECK(world.HookCalls(MapLuaHookKind::OnZoneInComplete, kLeaderId) == 1U);
    CHECK(world.HookCalls(MapLuaHookKind::OnZoneInComplete, kPeerId) == 1U);

    // The client answering the same arrival again re-runs nothing.
    const auto ack = BuildZoneInCompletePacket(kLeaderId, 2, 0);
    REQUIRE(ack.has_value());
    const auto bytes = MakeStream({ *ack });
    REQUIRE(bytes.has_value());
    REQUIRE(world.runtime.ProcessClientPacketStream(*bytes).Succeeded());
    CHECK(world.HookCalls(MapLuaHookKind::OnZoneInComplete, kLeaderId) == 1U);
}

TEST_CASE("The class-level hook fires once per change and never for a trust", "[map][trust][trust-loadout][hook]")
{
    LoadoutWorld world;
    world.Establish();
    const TrustLoadout  archer  = MakeLoadout(ClassId::Arc, kNoClassId, 20);
    const std::uint32_t trustId = world.Spawn(&archer);

    // The first poll after the zone-in only records.
    world.TickAt(10U);
    CHECK(world.HookCalls(MapLuaHookKind::OnClassLevelChanged, kLeaderId) == 0U);

    MapSession* leader = world.runtime.Sessions().GetSession(kLeaderId);
    REQUIRE(leader != nullptr);
    ++leader->character->parameters.mainSkillLevel;
    world.TickAt(20U);
    CHECK(world.HookCalls(MapLuaHookKind::OnClassLevelChanged, kLeaderId) == 1U);
    world.TickAt(30U);
    CHECK(world.HookCalls(MapLuaHookKind::OnClassLevelChanged, kLeaderId) == 1U);

    leader->character->currentJob = ClassId::Blm;
    world.TickAt(40U);
    CHECK(world.HookCalls(MapLuaHookKind::OnClassLevelChanged, kLeaderId) == 2U);

    REQUIRE(world.runtime.SetTrustLoadout(trustId, MakeLoadout(ClassId::Cnj, kNoClassId, 30), world.clock));
    world.TickAt(50U);
    CHECK(world.HookCalls(MapLuaHookKind::OnClassLevelChanged, trustId) == 0U);
}
